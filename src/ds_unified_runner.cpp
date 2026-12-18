#include "ds_unified_runner.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>

#include "AREngine.h"
#include "Args.h"
#include "GPU.h"
#include "GPU2D_Soft.h"
#include "GPU3D_Soft.h"
#include "GPU3D_Wide.h"
#include "NDS.h"
#include "NDSCart.h"
#include "RTC.h"
#include "SPU.h"
#include "Savestate.h"

#include "companion_battle.h"
#include "companion_types.h"
#include "gamecode.h"
#include "host.h"
#include "layout.h"
#include "sm_buttons_art.h"
#include "trade_evolutions.h"

#include "pokedaisy/pk_nds_call.h"

namespace Host {
bool StopRequested = false;
int LogLevel = 2;

namespace {
std::mutex g_saveMutex;
denpocket::DsUnifiedRunner* g_activeRunner = nullptr;
} // namespace

void SaveDirty(const uint8_t* data, uint32_t len) {
    std::lock_guard<std::mutex> lk(g_saveMutex);
    if (g_activeRunner) {
        g_activeRunner->OnSaveDirty(data, len);
    }
}
} // namespace Host

namespace denpocket {

namespace {

constexpr double kDsAudioRate = 48000.0;
constexpr double kDsFps = 59.8261;

void SyncRtcLocal(melonDS::NDS& nds) {
    const std::time_t now = std::time(nullptr);
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &now);
#else
    localtime_r(&now, &tmBuf);
#endif
    nds.RTC.SetDateTime(
        tmBuf.tm_year + 1900,
        tmBuf.tm_mon + 1,
        tmBuf.tm_mday,
        tmBuf.tm_hour,
        tmBuf.tm_min,
        tmBuf.tm_sec);
}

void BlitDsScreen(const uint32_t* src, uint32_t* dst, int dstW, int dstH,
                  int rx, int ry, int rw, int rh) {
    if (!src || !dst || rw <= 0 || rh <= 0) return;
    for (int y = 0; y < rh; ++y) {
        const int dy = ry + y;
        if (dy < 0 || dy >= dstH) continue;
        const int sy = y * 192 / rh;
        const uint32_t* srow = src + sy * 256;
        uint32_t* drow = dst + static_cast<size_t>(dy) * dstW;
        for (int x = 0; x < rw; ++x) {
            const int dx = rx + x;
            if (dx < 0 || dx >= dstW) continue;
            drow[dx] = srow[x * 256 / rw] | 0xFF000000u;
        }
    }
}

bool DetectRomHack(const std::vector<uint8_t>& rom, const std::string& path, const std::string& code) {
    if (rom.size() < 0x200) return false;
    std::string low = path;
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const char* tag : { "redux", "blaze", "volt", "renegade", "sacred", "storm", "drayano", "kaizo", "hack", "random" }) {
        if (low.find(tag) != std::string::npos) return true;
    }
    // Check Gen 4/5 header title / known altered header sizes when disguised under retail codes
    if (code == "IREO" || code == "IRDO" || code == "IRBO" || code == "IRAO") {
        // Retail BW/BW2 ARM9 binary offsets at 0x2C are well below 2.5 MB; expanded ARM9 or weird CRC implies hack
        uint32_t arm9Size = 0;
        std::memcpy(&arm9Size, &rom[0x2C], 4);
        if (arm9Size > 0x280000u) return true;
    }
    return false;
}

} // namespace

void DsUnifiedRunner::OnSaveDirty(const uint8_t* data, uint32_t len) {
    if (!data || !len) return;
    if (sram_.size() < len) sram_.resize(len, 0xFF);
    std::memcpy(sram_.data(), data, len);
    sramSeeded_ = true;
}

DsUnifiedRunner::OptionsSnapshot DsUnifiedRunner::ReadOptions() const {
    OptionsSnapshot o;
    o.screenMode = GetOption("denpocket_nds_screen_mode", "auto");
    o.scale3d = std::clamp(GetOptionInt("denpocket_nds_3d_scale",
#ifdef __ANDROID__
                                        2
#else
                                        3
#endif
                                        ), 1, 4);
    o.jit = GetOptionBool("denpocket_nds_jit", true);
    o.widescreen = GetOptionBool("denpocket_nds_widescreen", true);
    o.sunMoonButtons = (GetOption("denpocket_nds_battle_buttons", "classic") == "sun_moon");
    o.repelPrompt = GetOptionBool("denpocket_nds_repel_prompt", false);
    o.touchCursor = GetOptionBool("denpocket_nds_touch_cursor", true);
    o.zoom = (GetOption("denpocket_nds_zoom", "100") != "100");
    o.dualHost = HostHasDualDisplays();
    o.themeKey = GetOption("denpocket_host_theme", "blue");
    return o;
}

DsUnifiedRunner::DsLayoutMode DsUnifiedRunner::ResolveLayoutMode(const OptionsSnapshot& opt) const {
    if (opt.screenMode == "single_wide") {
        return DsLayoutMode::MergedFulldex;
    }
    if (opt.screenMode == "dual_side_by_side") {
        return DsLayoutMode::SideBySide;
    }
    if (opt.screenMode == "dual_top_bottom") {
        return opt.dualHost ? DsLayoutMode::DualViews : DsLayoutMode::StackedStandard;
    }
    // Auto mode: 2-screen hardware uses VIDEO_VIEWS dual layout; 1-screen uses FullDex merge for
    // supported Pokemon DS titles and standard stacked top/bottom for other DS games so both screens remain usable.
    if (opt.dualHost) {
        return DsLayoutMode::DualViews;
    }
    return merge_.IsFulldexSupported() ? DsLayoutMode::MergedFulldex : DsLayoutMode::StackedStandard;
}

void DsUnifiedRunner::ComputeDimensions(const OptionsSnapshot& opt, DsLayoutMode mode,
                                        int& outW, int& outH, float& outAspect) const {
    const int baseSingleH = std::clamp(opt.scale3d * 192, 192, 768);
    if (mode == DsLayoutMode::DualViews) {
        const float topAspect = opt.widescreen ? (16.0f / 9.0f) : (4.0f / 3.0f);
        outW = (static_cast<int>(std::lround(baseSingleH * topAspect)) + 1) & ~1;
        outH = baseSingleH * 2;
        outAspect = static_cast<float>(outW) / static_cast<float>(outH);
        return;
    }
    if (mode == DsLayoutMode::StackedStandard) {
        const int s = std::clamp(opt.scale3d, 1, 4);
        outW = 256 * s;
        outH = 384 * s;
        outAspect = 256.0f / 384.0f;
        return;
    }
    if (mode == DsLayoutMode::SideBySide) {
        outW = (baseSingleH * 512 / 192 + 1) & ~1;
        outH = baseSingleH;
        outAspect = static_cast<float>(outW) / static_cast<float>(outH);
        return;
    }
    outH = std::clamp(opt.scale3d * 240, 240, 1080);
    outAspect = opt.widescreen ? (16.0f / 9.0f) : (4.0f / 3.0f);
    outW = (static_cast<int>(std::lround(outH * outAspect)) + 1) & ~1;
}

bool DsUnifiedRunner::Load(const struct retro_game_info* info) {
    Unload();
    if (!info || !info->path) return false;
    romPath_ = info->path;

    if (info->data && info->size >= 0x200) {
        const auto* bytes = static_cast<const uint8_t*>(info->data);
        rom_.assign(bytes, bytes + info->size);
    } else {
        FILE* f = std::fopen(info->path, "rb");
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        const long sz = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (sz < 0x200) {
            std::fclose(f);
            return false;
        }
        rom_.resize(static_cast<size_t>(sz));
        if (std::fread(rom_.data(), 1, rom_.size(), f) != rom_.size()) {
            std::fclose(f);
            rom_.clear();
            return false;
        }
        std::fclose(f);
    }

    gameCode_.assign(reinterpret_cast<const char*>(rom_.data() + 0x0C), 4);
    romRev_ = rom_[0x1E];
    opt_ = ReadOptions();
    romHack_ = DetectRomHack(rom_, romPath_, gameCode_);

    // LargeMainRAM (8 MB) only for verified unmodified BW1/BW2 retail ROMs.
    const bool largeRam = !romHack_ && opt_.widescreen && Bw2Map::WantsLargeRAM(rom_);
    melonDS::NDSCart::NDSCartArgs cartArgs;
    auto cart = melonDS::NDSCart::ParseROM(rom_.data(), static_cast<melonDS::u32>(rom_.size()),
                                           nullptr, std::move(cartArgs));
    if (!cart) {
        rom_.clear();
        return false;
    }

    melonDS::NDSArgs ndsArgs;
    ndsArgs.OutputSampleRate = kDsAudioRate;
    ndsArgs.Interpolation = melonDS::AudioInterpolation::Cosine;
#ifdef JIT_ENABLED
    if (opt_.jit) {
        melonDS::JITArgs jit;
        ndsArgs.JIT = jit;
    } else {
        ndsArgs.JIT = std::nullopt;
    }
#else
    ndsArgs.JIT = std::nullopt;
#endif

    nds_ = std::make_unique<melonDS::NDS>(std::move(ndsArgs));
    nds_->SetNDSCart(std::move(cart));
    nds_->LargeMainRAM = largeRam;
    nds_->Reset();
    nds_->SetupDirectBoot("game.nds");
    SyncRtcLocal(*nds_);
    nds_->Start();

    if (auto* soft = dynamic_cast<melonDS::SoftRenderer*>(&nds_->GPU.GetRenderer3D())) {
        soft->SetThreaded(true, nds_->GPU);
    }

    {
        std::lock_guard<std::mutex> lk(Host::g_saveMutex);
        const melonDS::u32 slen = nds_->GetNDSSaveLength();
        if (slen > 0) {
            sram_.resize(slen, 0xFF);
            if (const melonDS::u8* cur = nds_->GetNDSSave()) {
                std::memcpy(sram_.data(), cur, slen);
            }
            sramInitialSnapshot_ = sram_;
        }
        sramSeeded_ = false;
        Host::g_activeRunner = this;
    }

    mergeCfg_.jit = opt_.jit;
    mergeCfg_.wide3d = opt_.widescreen;
    mergeCfg_.wideMap = opt_.widescreen && !romHack_;
    mergeCfg_.battleWide = opt_.widescreen;
    mergeCfg_.battleButtonsSunMoon = opt_.sunMoonButtons;
    mergeCfg_.touchCursor = opt_.touchCursor;
    mergeCfg_.zoom = opt_.zoom;
    merge_.Init(*nds_, rom_, gameCode_, romPath_, romHack_, mergeCfg_);

    gameMusic_.Attach(*nds_);
    hmAnywhere_.Init(romHack_ ? std::string() : gameCode_);

    profile_ = Companion::ProfileFor(gameCode_, romRev_);
    if (profile_.supported) {
        meta_.Load(rom_, gameCode_, profile_);
        if (meta_.engine.on) {
            Companion::UseHgEngineSave(profile_, static_cast<int>(meta_.species.size()));
        }
        dsGuides_ = meta_.Guide(BaseGameCode(gameCode_));
    }

    actions_ = std::make_unique<PokeDsActions>(nds_.get(), gameCode_, romRev_);

    if (g_env_cb) {
        retro_memory_descriptor desc{};
        desc.flags = RETRO_MEMDESC_SYSTEM_RAM;
        desc.ptr = nds_->MainRAM;
        desc.start = 0x02000000;
        desc.len = nds_->MainRAMMask + 1;
        desc.addrspace = "MAIN";
        retro_memory_map map{};
        map.descriptors = &desc;
        map.num_descriptors = 1;
        g_env_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map);

        enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_XRGB8888;
        g_env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt);
    }

    ApplyOptions();
    frame_ = 0;
    prevPadBits_ = 0;
    prevPointerDown_ = false;
    touchCursorX_ = 128.0f;
    touchCursorY_ = 96.0f;
    cursorShownUntil_ = 0;
    inBattlePrev_ = false;
    wasRepelActive_ = false;
    dualShowCompanion_ = false;
    viewsSent_ = false;
    lastReportedW_ = 0;
    lastReportedH_ = 0;
    lastReportedAspect_ = 0.0f;
    nav_ = FdNav::State{};
    companionView_.open = false;
    loaded_ = true;
    return true;
}

void DsUnifiedRunner::Unload() {
    if (!nds_ && !loaded_) return;
    melonDS::WideWait();
    melonDS::WideShutdown();
    if (nds_ && melonDS::Wide.Owner == &nds_->GPU.GPU3D) {
        melonDS::Wide.Owner = nullptr;
    }
    merge_.Reset();
    pk_nds_call_reset();
    {
        std::lock_guard<std::mutex> lk(Host::g_saveMutex);
        if (Host::g_activeRunner == this) Host::g_activeRunner = nullptr;
    }
    if (viewsSent_) {
        struct retro_video_views empty{ nullptr, 0, 0 };
        SetVideoViews(&empty);
        viewsSent_ = false;
    }
    viewsSent_ = false;
    lastReportedW_ = 0;
    lastReportedH_ = 0;
    lastReportedAspect_ = 0.0f;
    actions_.reset();
    nds_.reset();
    rom_.clear();
    sram_.clear();
    sramInitialSnapshot_.clear();
    outPixels_.clear();
    topBuf_.clear();
    overlayCanvas_ = Canvas{};
    dsGuides_.clear();
    hudParty_.clear();
    loaded_ = false;
}

void DsUnifiedRunner::Reset() {
    if (!nds_) return;
    melonDS::WideWait();
    nds_->Reset();
    nds_->SetupDirectBoot("game.nds");
    SyncRtcLocal(*nds_);
    nds_->Start();
    rc_reset();
    pk_nds_call_reset();
    zoom_.Reset();
    SyncCheatsToCore();
    frame_ = 0;
    toast_.Show("Game reset", 90);
}

void DsUnifiedRunner::ApplyOptions() {
    opt_ = ReadOptions();
    if (!nds_) return;
    nds_->GPU.GPU3D.InterpolationEnabled = true;
    mergeCfg_.wide3d = opt_.widescreen;
    mergeCfg_.wideMap = opt_.widescreen && !romHack_;
    mergeCfg_.battleWide = opt_.widescreen;
    mergeCfg_.battleButtonsSunMoon = opt_.sunMoonButtons;
    mergeCfg_.touchCursor = opt_.touchCursor;
    mergeCfg_.zoom = opt_.zoom;
}

void DsUnifiedRunner::GetAvInfo(struct retro_system_av_info* info) {
    if (!info) return;
    opt_ = ReadOptions();
    const DsLayoutMode layoutMode = ResolveLayoutMode(opt_);
    int w = 0, h = 0;
    float aspect = 16.0f / 9.0f;
    ComputeDimensions(opt_, layoutMode, w, h, aspect);

    lastReportedW_ = w;
    lastReportedH_ = h;
    lastReportedAspect_ = aspect;

    std::memset(info, 0, sizeof(*info));
    info->geometry.base_width = static_cast<unsigned>(w);
    info->geometry.base_height = static_cast<unsigned>(h);
    info->geometry.max_width = 2560;
    info->geometry.max_height = 2160;
    info->geometry.aspect_ratio = aspect;
    info->timing.fps = kDsFps;
    info->timing.sample_rate = kDsAudioRate;
}

void DsUnifiedRunner::ActivateNavApp(int sel, const OptionsSnapshot& opt, bool dualActive) {
    auto openCompanionTab = [&](EmuDenUi::CompanionView::Tab tab) {
        nav_.open = false;
        companionView_.OpenTab(tab);
        if (dualActive) {
            dualShowCompanion_ = true;
        } else {
            companionView_.open = true;
        }
    };
    switch (sel) {
    case FdNav::PARTY: openCompanionTab(EmuDenUi::CompanionView::TAB_PARTY); break;
    case FdNav::BAG:   openCompanionTab(EmuDenUi::CompanionView::TAB_BAG); break;
    case FdNav::DEX:   openCompanionTab(EmuDenUi::CompanionView::TAB_DEX); break;
    case FdNav::MAP:   openCompanionTab(EmuDenUi::CompanionView::TAB_MAP); break;
    case FdNav::PC:
        if (actions_ && actions_->Supported()) {
            const int rc = actions_->OpenPc();
            toast_.Show(rc == 0 ? "Opening PC Storage..." : "Stand idle in the overworld to open PC", 120);
        } else {
            toast_.Show("Quick PC not available for this ROM revision", 120);
        }
        break;
    case FdNav::FLY:
        openCompanionTab(EmuDenUi::CompanionView::TAB_MAP);
        toast_.Show("Open Town Map / Fly from your party or Map tab", 120);
        break;
    case FdNav::REPEL:
        openCompanionTab(EmuDenUi::CompanionView::TAB_BAG);
        break;
    case FdNav::COUNT:
        nav_.counterShown = !nav_.counterShown;
        toast_.Show(nav_.counterShown ? "Encounter counter shown" : "Encounter counter hidden", 100);
        break;
    case FdNav::RESET:
        if (nav_.resetAsk && frame_ - nav_.resetAsk < 180) {
            nav_.resetAsk = 0;
            Reset();
        } else {
            nav_.resetAsk = frame_;
            toast_.Show("Select Reset again within 3s to soft-reset", 150);
        }
        break;
    default:
        break;
    }
    (void)opt;
}

void DsUnifiedRunner::RefreshCompanion(const OptionsSnapshot& opt) {
    const Companion::Reader reader = [this](uint32_t addr, void* dst, size_t n) -> bool {
        if (!nds_ || !dst || n == 0 || addr < 0x02000000u) return false;
        const uint32_t off = addr - 0x02000000u;
        const uint32_t ramSize = nds_->MainRAMMask + 1u;
        if (off >= ramSize || n > ramSize - off) return false;
        std::memcpy(dst, nds_->MainRAM + off, n);
        return true;
    };

    const Companion::Snapshot snap = Companion::Read(profile_, reader);
    const bool inBattle = snap.battlers.size() >= 2 && snap.battlers[1].species > 0;
    if (inBattle && !inBattlePrev_) {
        ++nav_.count;
    }
    inBattlePrev_ = inBattle;
    companionView_.SyncBattle(inBattle);

    if (opt.repelPrompt) {
        if (wasRepelActive_ && snap.repel == 0 && snap.ready && !inBattle) {
            toast_.Show("Repel wore off!", 150);
        }
        wasRepelActive_ = snap.repel > 0;
    }

    hudParty_.clear();
    for (const auto& m : snap.party) {
        EmuDenUi::HudMon hm;
        hm.name = !m.nickname.empty() ? m.nickname : meta_.Species(m.species);
        hm.level = m.level;
        hm.hp = m.hp;
        hm.maxHp = m.maxHp;
        hm.egg = m.egg;
        const char* st = Companion::Status(m.status);
        if (st && std::strcmp(st, "OK") != 0) hm.status = st;
        hudParty_.push_back(std::move(hm));
    }

    EmuDenUi::CompanionData d;
    d.ready = snap.ready;
    d.statusMessage = snap.message;
    d.gameTitle = "DenPocket DS  \xC2\xB7  " + gameCode_;
    d.placeName = meta_.PlaceName(snap.map);
    d.playerX = snap.x;
    d.playerY = snap.y;
    d.repelSteps = snap.repel;
    d.inBattle = inBattle;

    for (const auto& m : snap.party) {
        const std::string spName = meta_.Species(m.species);
        EmuDenUi::CompanionItem item;
        item.title = m.egg ? std::string("Egg") : (!m.nickname.empty() ? m.nickname : spName);
        item.subtitle = m.egg ? "" : ("Lv." + std::to_string(m.level) + "  " + std::to_string(m.hp) + "/" + std::to_string(m.maxHp));
        item.hp = m.hp;
        item.maxHp = m.maxHp;
        d.party.push_back(std::move(item));

        std::vector<std::string> det;
        det.push_back(item.title + " (" + spName + ")  Lv." + std::to_string(m.level));
        det.push_back("HP: " + std::to_string(m.hp) + " / " + std::to_string(m.maxHp) + "   Status: " + Companion::Status(m.status));
        det.push_back("Ability: " + Companion::Metadata::Name(meta_.abilities, m.ability, "Ability") +
                      "   Item: " + meta_.ItemName(m.item));
        char stBuf[128];
        std::snprintf(stBuf, sizeof(stBuf), "Stats: HP %d  Atk %d  Def %d  SpA %d  SpD %d  Spe %d",
                      m.stats[0], m.stats[1], m.stats[2], m.stats[4], m.stats[5], m.stats[3]);
        det.emplace_back(stBuf);
        for (int mv = 0; mv < 4; ++mv) {
            if (m.moves[mv] > 0) {
                det.push_back("Move " + std::to_string(mv + 1) + ": " + meta_.Move(m.moves[mv]));
            }
        }
        d.partyDetails.push_back(std::move(det));
    }

    for (size_t p = 0; p < profile_.pockets.size(); ++p)
        d.pocketNames.push_back(Companion::PocketName(profile_, static_cast<int>(p)));
    for (const auto& it : snap.items) {
        if (companionView_.pocket >= 0 && it.pocket != companionView_.pocket) continue;
        EmuDenUi::CompanionItem ci;
        ci.id = it.id;
        ci.title = meta_.ItemName(it.id);
        ci.badge = "x" + std::to_string(it.quantity);
        d.bagItems.push_back(std::move(ci));

        std::vector<std::string> det;
        det.push_back(meta_.ItemName(it.id) + "  x" + std::to_string(it.quantity));
        det.push_back("Pocket: " + std::string(Companion::PocketName(profile_, it.pocket)));
        if (it.id > 0 && it.id < static_cast<int>(meta_.itemDescriptions.size()) && !meta_.itemDescriptions[it.id].empty()) {
            det.push_back(meta_.itemDescriptions[it.id]);
        }
        d.bagDetails.push_back(std::move(det));
    }

    d.dexMaxSpecies = std::max(1, profile_.maxSpecies);
    companionView_.dexSpecies = std::clamp(companionView_.dexSpecies, 1, d.dexMaxSpecies);
    const int sp = companionView_.dexSpecies;
    d.dexSpecies = sp;
    d.dexTitle = "#" + std::to_string(sp) + "  " + meta_.Species(sp);
    if (snap.dexReady && sp < static_cast<int>(snap.caught.size())) {
        d.dexStatus = snap.caught[sp] ? "Caught" : (snap.seen[sp] ? "Seen" : "Not seen");
    }
    const int t1 = meta_.Type(sp, 0), t2 = meta_.Type(sp, 1);
    if (CompanionTypes::Valid(t1)) {
        d.dexTypes = CompanionTypes::Name(t1);
        if (CompanionTypes::Valid(t2) && t2 != t1) d.dexTypes += std::string(" / ") + CompanionTypes::Name(t2);
    }
    const auto stats = meta_.Stats(sp);
    if (stats.ok) {
        d.dexStats[0] = stats.base[0];
        d.dexStats[1] = stats.base[1];
        d.dexStats[2] = stats.base[2];
        d.dexStats[3] = stats.base[5];
        d.dexStats[4] = stats.base[3];
        d.dexStats[5] = stats.base[4];
    }
    for (const auto& evo : meta_.EvolutionFamily(sp)) d.dexLines.push_back(evo);
    if (sp < static_cast<int>(meta_.descriptions.size()) && !meta_.descriptions[sp].empty()) {
        d.dexLines.push_back(meta_.descriptions[sp]);
    }
    if (!meta_.regionMap.pixels.empty() && meta_.regionMap.width > 0 && meta_.regionMap.height > 0) {
        d.mapPixels = meta_.regionMap.pixels.data();
        d.mapW = meta_.regionMap.width;
        d.mapH = meta_.regionMap.height;
    }
    if (inBattle) {
        const auto& foe = snap.battlers[1];
        d.battleFoeTitle = meta_.Species(foe.species) + "  Lv." + std::to_string(foe.level) +
                           "  (" + std::to_string(foe.hp) + "/" + std::to_string(foe.maxHp) + " HP)";
        d.battleFoeHp = foe.hp;
        d.battleFoeMaxHp = foe.maxHp;
        for (const auto& line : CompanionBattle::Lines(snap, meta_)) d.battleLines.push_back(line);
        for (const auto& line : CompanionBattle::PartyCoverage(snap, meta_)) d.battleLines.push_back(line);
    }
    for (const auto& g : dsGuides_) {
        d.guides.push_back({ g.title ? g.title : "", g.hint ? g.hint : "", g.answer ? g.answer : "" });
    }
    companionData_ = std::move(d);
}

void DsUnifiedRunner::RunFrame() {
    if (!nds_) return;

    if (!sramSeeded_ && !sram_.empty() && sram_ != sramInitialSnapshot_) {
        nds_->SetNDSSave(sram_.data(), static_cast<melonDS::u32>(sram_.size()));
        sramSeeded_ = true;
    }

    ++frame_;
    if (g_input_poll_cb) g_input_poll_cb();

    const unsigned viewsStatus = GetVideoViewsStatus();
    const bool viewsPresents = (viewsStatus & RETRO_VIDEO_VIEWS_STATUS_PRESENTS) != 0;
    opt_.dualHost = HostHasDualDisplays();
    const DsLayoutMode layoutMode = ResolveLayoutMode(opt_);
    const bool dualMode = (layoutMode == DsLayoutMode::DualViews);
    const bool sbsMode = (layoutMode == DsLayoutMode::SideBySide);
    const bool stackedMode = (layoutMode == DsLayoutMode::StackedStandard);
    const bool mergedMode = (layoutMode == DsLayoutMode::MergedFulldex);
    const EmuDenUi::Theme theme = EmuDenUi::ThemeNamed(opt_.themeKey);

    uint32_t curMask = 0;
    float leftStickX = 0.0f, leftStickY = 0.0f, rightStickX = 0.0f, rightStickY = 0.0f;
    bool pointerPressed = false;
    int16_t pointerRawX = 0, pointerRawY = 0;
    if (g_input_state_cb) {
        for (unsigned id = 0; id < 16; ++id) {
            if (g_input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, id)) curMask |= (1u << id);
        }
        leftStickX = g_input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X) / 32767.0f;
        leftStickY = g_input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y) / 32767.0f;
        rightStickX = g_input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X) / 32767.0f;
        rightStickY = g_input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y) / 32767.0f;
        pointerPressed = g_input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) != 0;
        pointerRawX = g_input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X);
        pointerRawY = g_input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y);
    }

    const uint32_t pressed = curMask & ~prevPadBits_;
    prevPadBits_ = curMask;
    auto edge = [&](unsigned id) { return (pressed & (1u << id)) != 0; };
    auto held = [&](unsigned id) { return (curMask & (1u << id)) != 0; };

    const bool pointerEdge = pointerPressed && !prevPointerDown_;
    prevPointerDown_ = pointerPressed;

    int outW = 0, outH = 0;
    float outAspect = 16.0f / 9.0f;
    ComputeDimensions(opt_, layoutMode, outW, outH, outAspect);
    if (g_env_cb &&
        (outW != lastReportedW_ || outH != lastReportedH_ ||
         std::fabs(outAspect - lastReportedAspect_) > 0.005f)) {
        lastReportedW_ = outW;
        lastReportedH_ = outH;
        lastReportedAspect_ = outAspect;
        struct retro_game_geometry geom{};
        geom.base_width = static_cast<unsigned>(outW);
        geom.base_height = static_cast<unsigned>(outH);
        geom.max_width = 2560;
        geom.max_height = 2160;
        geom.aspect_ratio = outAspect;
        g_env_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &geom);
    }
    const int topH = (dualMode || stackedMode) ? (outH / 2) : outH;
    const int botH = (dualMode || stackedMode) ? (outH - topH) : 0;
    const float viewAspect = dualMode ? (static_cast<float>(outW) / static_cast<float>(topH)) : outAspect;
    const float viewWidth = 192.0f * viewAspect;

    int ptrX = -1, ptrY = -1;
    if (pointerPressed) {
        ptrX = std::clamp(static_cast<int>((static_cast<int32_t>(pointerRawX) + 0x7FFF) * outW / 0xFFFE), 0, outW - 1);
        ptrY = std::clamp(static_cast<int>((static_cast<int32_t>(pointerRawY) + 0x7FFF) * outH / 0xFFFE), 0, outH - 1);
    }

    if (edge(RETRO_DEVICE_ID_JOYPAD_L3)) {
        if (companionView_.open && !dualMode) {
            companionView_.open = false;
        } else {
            nav_.open = !nav_.open;
            nav_.repelAsk = false;
        }
    }
    if (edge(RETRO_DEVICE_ID_JOYPAD_R3)) {
        if (dualMode && held(RETRO_DEVICE_ID_JOYPAD_L)) {
            dualShowCompanion_ = !dualShowCompanion_;
            toast_.Show(dualShowCompanion_ ? "Bottom screen: EmuDEN Companion" : "Bottom screen: Nintendo DS Touch", 100);
        } else if (opt_.zoom) {
            const int lvl = zoom_.Cycle();
            char zbuf[48];
            std::snprintf(zbuf, sizeof(zbuf), "Camera zoom: %.1fx", zoom_.Factor(lvl));
            toast_.Show(zbuf, 90);
        }
    }

    bool swallowGamePad = false;
    bool pointerConsumedByUi = false;

    if (nav_.open) {
        swallowGamePad = true;
        if (edge(RETRO_DEVICE_ID_JOYPAD_UP))    nav_.sel = (nav_.sel + FdNav::APPS - 3) % FdNav::APPS;
        if (edge(RETRO_DEVICE_ID_JOYPAD_DOWN))  nav_.sel = (nav_.sel + 3) % FdNav::APPS;
        if (edge(RETRO_DEVICE_ID_JOYPAD_LEFT))  nav_.sel = (nav_.sel + FdNav::APPS - 1) % FdNav::APPS;
        if (edge(RETRO_DEVICE_ID_JOYPAD_RIGHT)) nav_.sel = (nav_.sel + 1) % FdNav::APPS;
        if (edge(RETRO_DEVICE_ID_JOYPAD_B))     nav_.open = false;
        if (edge(RETRO_DEVICE_ID_JOYPAD_A))     ActivateNavApp(nav_.sel, opt_, dualMode);

        if (pointerEdge && ptrX >= 0 && ptrY >= 0) {
            const int navH = dualMode ? topH : outH;
            const EmuDenUi::NavGeo g = EmuDenUi::LayoutNav(outW, navH, 0);
            const int hit = EmuDenUi::HitNav(g, ptrX, ptrY);
            if (hit >= 0) {
                nav_.sel = hit;
                ActivateNavApp(hit, opt_, dualMode);
            } else if (hit == -1) {
                nav_.open = false;
            }
            pointerConsumedByUi = true;
        }
    } else if (companionView_.open && !dualMode) {
        swallowGamePad = true;
        companionView_.OnPad(
            edge(RETRO_DEVICE_ID_JOYPAD_UP),
            edge(RETRO_DEVICE_ID_JOYPAD_DOWN),
            edge(RETRO_DEVICE_ID_JOYPAD_LEFT),
            edge(RETRO_DEVICE_ID_JOYPAD_RIGHT),
            edge(RETRO_DEVICE_ID_JOYPAD_L),
            edge(RETRO_DEVICE_ID_JOYPAD_R),
            edge(RETRO_DEVICE_ID_JOYPAD_A),
            edge(RETRO_DEVICE_ID_JOYPAD_B),
            companionData_);
        if (pointerEdge && ptrX >= 0 && ptrY >= 0) {
            if (!companionView_.OnTouch(ptrX, ptrY, companionData_)) companionView_.open = false;
            pointerConsumedByUi = true;
        }
    } else if (dualMode && dualShowCompanion_ && pointerEdge && ptrY >= topH) {
        companionView_.OnTouch(ptrX, ptrY - topH, companionData_);
        pointerConsumedByUi = true;
    }

    uint32_t dsKeys = 0;
    if (!swallowGamePad) {
        if (held(RETRO_DEVICE_ID_JOYPAD_A))      dsKeys |= (1u << 0);
        if (held(RETRO_DEVICE_ID_JOYPAD_B))      dsKeys |= (1u << 1);
        if (held(RETRO_DEVICE_ID_JOYPAD_SELECT)) dsKeys |= (1u << 2);
        if (held(RETRO_DEVICE_ID_JOYPAD_START))  dsKeys |= (1u << 3);
        if (held(RETRO_DEVICE_ID_JOYPAD_RIGHT) || leftStickX > 0.4f)  dsKeys |= (1u << 4);
        if (held(RETRO_DEVICE_ID_JOYPAD_LEFT)  || leftStickX < -0.4f) dsKeys |= (1u << 5);
        if (held(RETRO_DEVICE_ID_JOYPAD_UP)    || leftStickY < -0.4f) dsKeys |= (1u << 6);
        if (held(RETRO_DEVICE_ID_JOYPAD_DOWN)  || leftStickY > 0.4f)  dsKeys |= (1u << 7);
        if (held(RETRO_DEVICE_ID_JOYPAD_R))      dsKeys |= (1u << 8);
        if (held(RETRO_DEVICE_ID_JOYPAD_L))      dsKeys |= (1u << 9);
        if (held(RETRO_DEVICE_ID_JOYPAD_X))      dsKeys |= (1u << 10);
        if (held(RETRO_DEVICE_ID_JOYPAD_Y))      dsKeys |= (1u << 11);
    }

    FulldexMic::blow = FulldexMic::open && ((dsKeys & ((1u << 8) | (1u << 9))) == ((1u << 8) | (1u << 9)));

    bool dsTouching = false;
    int dsTouchX = 0, dsTouchY = 0;
    const int dsBotDrawW = std::min(outW, botH * 4 / 3);
    const int dsBotDrawX = (outW - dsBotDrawW) / 2;
    if (pointerPressed && !pointerConsumedByUi && ptrX >= 0 && ptrY >= 0) {
        if (dualMode) {
            if (!dualShowCompanion_ && ptrY >= topH && ptrX >= dsBotDrawX && ptrX < dsBotDrawX + dsBotDrawW) {
                dsTouchX = std::clamp((ptrX - dsBotDrawX) * 256 / std::max(1, dsBotDrawW), 0, 255);
                dsTouchY = std::clamp((ptrY - topH) * 192 / std::max(1, botH), 0, 191);
                dsTouching = true;
            }
        } else if (stackedMode) {
            if (ptrY >= topH) {
                dsTouchX = std::clamp(ptrX * 256 / std::max(1, outW), 0, 255);
                dsTouchY = std::clamp((ptrY - topH) * 192 / std::max(1, botH), 0, 191);
                dsTouching = true;
            }
        } else if (sbsMode) {
            const int halfW = outW / 2;
            if (ptrX >= halfW) {
                dsTouchX = std::clamp((ptrX - halfW) * 256 / std::max(1, halfW), 0, 255);
                dsTouchY = std::clamp(ptrY * 192 / std::max(1, outH), 0, 191);
                dsTouching = true;
            }
        } else {
            const MergedView mv = MergedMakeView(outW, outH);
            const float bx = (static_cast<float>(ptrX) - mv.originX) / mv.unit;
            const float by = (static_cast<float>(ptrY) - mv.originY) / mv.unit;
            int tx = 0, ty = 0;
            if (MergedTouch(merge_.LastScene(), bx, by, tx, ty)) {
                dsTouchX = std::clamp(tx, 0, 255);
                dsTouchY = std::clamp(ty, 0, 191);
                dsTouching = true;
            }
        }
    }

    if (mergedMode && !swallowGamePad) {
        merge_.PreFrameInput(frame_, *nds_, mergeCfg_, true, dsKeys, dsTouching, dsTouchX, dsTouchY);
    }

    nds_->SetKeyMask(~dsKeys & 0xFFFu);
    if (dsTouching) {
        nds_->TouchScreen(static_cast<melonDS::u16>(dsTouchX), static_cast<melonDS::u16>(dsTouchY));
    } else {
        nds_->ReleaseScreen();
    }

    // Configure widescreen 3D before stepping melonDS
    const bool wantWide3d = opt_.widescreen && viewWidth > 256.5f && (dualMode || mergedMode) &&
                            (merge_.FuncWatchOn() || merge_.PortableWatchOn());
    if (wantWide3d) {
        const bool walking = (dsKeys & ((1u << 4) | (1u << 5) | (1u << 6) | (1u << 7))) != 0;
        const bool closeCam = !opt_.zoom || inBattlePrev_;
        zoom_.Update(closeCam, rightStickX, rightStickY, walking, 1.0f / 60.0f);

        melonDS::Wide.Owner = &nds_->GPU.GPU3D;
        melonDS::Wide.Width = outW;
        melonDS::Wide.Height = topH;
        melonDS::Wide.ViewWidth = viewWidth;
        melonDS::Wide.Zoom = opt_.zoom ? zoom_.zoom : 1.0f;
        melonDS::Wide.LookX = opt_.zoom ? zoom_.lookX : 0.0f;
        melonDS::Wide.LookY = opt_.zoom ? zoom_.lookY : 0.0f;
        melonDS::Wide.ExtendEdges = merge_.FuncWatchOn() && !merge_.IsPt();
    } else {
        melonDS::Wide.Owner = nullptr;
    }

    nds_->GPU.GPU3D.InterpolationEnabled = true;

    rc_frame = frame_;
    merge_.AdvanceFrame();
    nds_->RunFrame();

    hmAnywhere_.DoFrame(*nds_);
    gameMusic_.Apply();
    if (actions_) actions_->Frame();

    // Audio
    int16_t audioBuf[2048 * 2];
    int numSamples = 0;
    while ((numSamples = nds_->SPU.ReadOutput(audioBuf, 2048)) > 0) {
        if (g_audio_batch_cb) {
            g_audio_batch_cb(audioBuf, static_cast<size_t>(numSamples));
        }
    }

    // Companion only refreshed at <= 12 Hz when needed (never on every idle 60 Hz frame)
    const bool wantCompanionNow = (frame_ % 5 == 0) &&
                                  (companionView_.open ||
                                   (dualMode && dualShowCompanion_) ||
                                   opt_.repelPrompt ||
                                   nav_.counterShown);
    if (profile_.supported && wantCompanionNow) {
        RefreshCompanion(opt_);
    }

    // Framebuffer extraction
    const bool swappedScreens = (nds_->PowerControl9 & (1u << 15)) == 0;
    const int topUnit = swappedScreens ? 1 : 0;
    const uint32_t* topPx = nds_->GPU.Framebuffer[nds_->GPU.FrontBuffer][0].get();
    const uint32_t* botPx = nds_->GPU.Framebuffer[nds_->GPU.FrontBuffer][1].get();
    auto& renderer2d = static_cast<melonDS::GPU2D::SoftRenderer&>(nds_->GPU.GetRenderer2D());
    SmButtonsArt::Ensure(0);

    ScreenImage screenImages[7] = {
        { topPx, renderer2d.LayerFlags[topUnit], renderer2d.EdgeColour[topUnit], renderer2d.EdgeBlend[topUnit], renderer2d.EdgeFlat[topUnit] },
        { botPx, renderer2d.LayerFlags[1 - topUnit], renderer2d.EdgeColour[1 - topUnit], renderer2d.EdgeBlend[1 - topUnit], renderer2d.EdgeFlat[1 - topUnit] },
        { nullptr, nullptr, nullptr, nullptr, nullptr },
        { nullptr, nullptr, nullptr, nullptr, nullptr },
        { nullptr, nullptr, nullptr, nullptr, nullptr },
        { nullptr, nullptr, nullptr, nullptr, nullptr },
        { SmButtonsArt::Pixels(), nullptr, nullptr, nullptr, nullptr },
    };

    outPixels_.resize(static_cast<size_t>(outW) * static_cast<size_t>(outH));

    if (dualMode) {
        // Display 0 (top half): Widescreen/HD DS top screen via FullDex Merge compositor ("top" / "battle")
        topBuf_.resize(static_cast<size_t>(outW) * static_cast<size_t>(topH));
        merge_.ComposeDualTop(frame_, *nds_, mergeCfg_, screenImages, topUnit, outW, topH, viewWidth, topBuf_);
        std::memcpy(outPixels_.data(), topBuf_.data(), topBuf_.size() * sizeof(uint32_t));

        uint32_t* botDst = outPixels_.data() + static_cast<size_t>(topH) * static_cast<size_t>(outW);
        if (dualShowCompanion_) {
            Canvas botCanvas;
            botCanvas.Resize(outW, botH);
            botCanvas.Clear();
            companionView_.Draw(botCanvas, companionData_, theme, true, static_cast<float>(frame_) / 60.0f);
            std::memcpy(botDst, botCanvas.px.data(), static_cast<size_t>(outW) * botH * sizeof(uint32_t));
        } else {
            std::fill(botDst, botDst + static_cast<size_t>(outW) * botH, theme.page | 0xFF000000u);
            BlitDsScreen(botPx, botDst, outW, botH, dsBotDrawX, 0, dsBotDrawW, botH);
        }
    } else if (stackedMode) {
        BlitDsScreen(topPx, outPixels_.data(), outW, outH, 0, 0, outW, topH);
        BlitDsScreen(botPx, outPixels_.data(), outW, outH, 0, topH, outW, botH);
    } else if (sbsMode) {
        std::fill(outPixels_.begin(), outPixels_.end(), 0xFF000000u);
        const int halfW = outW / 2;
        BlitDsScreen(topPx, outPixels_.data(), outW, outH, 0, 0, halfW, outH);
        BlitDsScreen(botPx, outPixels_.data(), outW, outH, halfW, 0, halfW, outH);
    } else {
        merge_.ComposeMerged(frame_, *nds_, mergeCfg_, screenImages, topUnit, outW, outH, viewWidth, outPixels_);
    }

    // Dirty-guarded HUD overlay compositing (skips 3.68 MB memset/blend on every idle frame)
    toast_.Tick();
    const bool needUi = nav_.open || (!dualMode && companionView_.open) ||
                        (toast_.framesLeft > 0) || nav_.counterShown;
    if (needUi) {
        const int uiH = dualMode ? topH : outH;
        overlayCanvas_.Resize(outW, uiH);
        overlayCanvas_.Clear();
        if (nav_.counterShown) {
            EmuDenUi::DrawEncounterPill(overlayCanvas_, nav_.count, theme);
        }
        if (!dualMode && companionView_.open) {
            companionView_.Draw(overlayCanvas_, companionData_, theme, false, static_cast<float>(frame_) / 60.0f);
        }
        if (nav_.open) {
            const auto geo = EmuDenUi::LayoutNav(outW, uiH, 0);
            bool dim[FdNav::APPS] = {};
            std::string labels[FdNav::APPS];
            if (nav_.resetAsk && frame_ - nav_.resetAsk < 180) labels[FdNav::RESET] = "Confirm?";
            EmuDenUi::DrawNav(overlayCanvas_, geo, nav_, dim, labels,
                              "A Select  \xC2\xB7  B Close  \xC2\xB7  L3 Toggle", 0, theme, static_cast<float>(frame_) / 60.0f);
        }
        toast_.Draw(overlayCanvas_, theme);
        EmuDenUi::CompositeCanvas(outPixels_.data(), outW, uiH, outW, overlayCanvas_);
    }

    // Update SET_VIDEO_VIEWS when dualMode + host presents
    if (dualMode && viewsPresents) {
        struct retro_video_view view_list[2]{};
        view_list[0].x = 0;
        view_list[0].y = 0;
        view_list[0].width = static_cast<unsigned>(outW);
        view_list[0].height = static_cast<unsigned>(topH);
        view_list[0].screen = 0;
        view_list[0].eye = RETRO_VIDEO_VIEW_EYE_NONE;
        view_list[0].aspect_ratio = viewAspect;

        if (dualShowCompanion_) {
            view_list[1].x = 0;
            view_list[1].y = static_cast<unsigned>(topH);
            view_list[1].width = static_cast<unsigned>(outW);
            view_list[1].height = static_cast<unsigned>(botH);
            view_list[1].aspect_ratio = static_cast<float>(outW) / static_cast<float>(botH);
        } else {
            view_list[1].x = static_cast<unsigned>(dsBotDrawX);
            view_list[1].y = static_cast<unsigned>(topH);
            view_list[1].width = static_cast<unsigned>(dsBotDrawW);
            view_list[1].height = static_cast<unsigned>(botH);
            view_list[1].aspect_ratio = 4.0f / 3.0f;
        }
        view_list[1].screen = 1;
        view_list[1].eye = RETRO_VIDEO_VIEW_EYE_NONE;

        struct retro_video_views views{ view_list, 2, 0 };
        SetVideoViews(&views);
        viewsSent_ = true;
    } else if (viewsSent_) {
        struct retro_video_views empty{ nullptr, 0, 0 };
        SetVideoViews(&empty);
        viewsSent_ = false;
    }

    if (g_video_cb) {
        g_video_cb(outPixels_.data(), static_cast<unsigned>(outW), static_cast<unsigned>(outH),
                   static_cast<size_t>(outW) * sizeof(uint32_t));
    }
}

size_t DsUnifiedRunner::SerializeSize() {
    return melonDS::Savestate::DEFAULT_SIZE;
}

bool DsUnifiedRunner::Serialize(void* data, size_t size) {
    if (!nds_ || !data || size < 1024) return false;
    melonDS::WideWait();
    melonDS::Savestate state(data, static_cast<melonDS::u32>(size), true);
    if (state.Error || !nds_->DoSavestate(&state) || state.Error) return false;
    state.Finish();
    if (state.Error) return false;
    const size_t used = state.Length();
    if (used < size) {
        std::memset(static_cast<uint8_t*>(data) + used, 0, size - used);
    }
    return true;
}

bool DsUnifiedRunner::Unserialize(const void* data, size_t size) {
    if (!nds_ || !data || size < 16) return false;
    melonDS::WideWait();
    melonDS::u32 storedLen = 0;
    std::memcpy(&storedLen, static_cast<const uint8_t*>(data) + 8, sizeof(storedLen));
    const melonDS::u32 passLen = (storedLen >= 16 && storedLen <= size) ? storedLen : static_cast<melonDS::u32>(size);
    melonDS::Savestate state(const_cast<void*>(data), passLen, false);
    if (state.Error || !nds_->DoSavestate(&state) || state.Error) return false;
    rc_reset();
    pk_nds_call_reset();
    SyncRtcLocal(*nds_);
    SyncCheatsToCore();
    return true;
}

void DsUnifiedRunner::SyncCheatsToCore() {
    if (!nds_) return;
    nds_->AREngine.Cheats.clear();
    for (const auto& c : cheats_) {
        if (!c.enabled || c.words.size() < 2 || (c.words.size() & 1u)) continue;
        melonDS::ARCode ar;
        ar.Enabled = true;
        ar.Code = c.words;
        nds_->AREngine.Cheats.push_back(std::move(ar));
    }
}

void DsUnifiedRunner::CheatReset() {
    cheats_.clear();
    SyncCheatsToCore();
}

void DsUnifiedRunner::CheatSet(unsigned index, bool enabled, const char* code) {
    if (index >= cheats_.size()) {
        cheats_.resize(index + 1);
    }
    cheats_[index].enabled = enabled;
    cheats_[index].words.clear();
    if (code) {
        std::string hex;
        for (const char* p = code; *p; ++p) {
            const unsigned char ch = static_cast<unsigned char>(*p);
            if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F')) {
                hex.push_back(static_cast<char>(ch));
                if (hex.size() == 8) {
                    cheats_[index].words.push_back(static_cast<uint32_t>(std::strtoul(hex.c_str(), nullptr, 16)));
                    hex.clear();
                }
            }
        }
    }
    SyncCheatsToCore();
}

void* DsUnifiedRunner::GetMemoryData(unsigned id) {
    if (id == RETRO_MEMORY_SAVE_RAM && !sram_.empty()) return sram_.data();
    if (id == RETRO_MEMORY_SYSTEM_RAM && nds_) return nds_->MainRAM;
    return nullptr;
}

size_t DsUnifiedRunner::GetMemorySize(unsigned id) {
    if (id == RETRO_MEMORY_SAVE_RAM) return sram_.size();
    if (id == RETRO_MEMORY_SYSTEM_RAM && nds_) return nds_->MainRAMMask + 1;
    return 0;
}

unsigned DsUnifiedRunner::GetRegion() {
    return RETRO_REGION_NTSC;
}

} // namespace denpocket
