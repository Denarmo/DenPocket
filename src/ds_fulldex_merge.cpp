#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "ds_fulldex_merge.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

#include "embedded_funcs.h"
#include "portable_images.h"

extern unsigned rc_hide_layers[2];

namespace denpocket {

namespace {

static const int kKeyA = 0;
static const int kKeyB = 1;
static const int kKeySelect = 2;
static const int kKeyStart = 3;
static const int kKeyRight = 4;
static const int kKeyLeft = 5;
static const int kKeyUp = 6;
static const int kKeyDown = 7;
static const int kKeyR = 8;
static const int kKeyL = 9;
static const int kKeyX = 10;
static const int kKeyY = 11;

void BuildWideImageFromGpu(WideImage& wideImg, const melonDS::NDS& nds, int topUnit, uint32_t wideFrames) {
    wideImg = {};
    if (topUnit != 0 || wideFrames <= 3) return;
    if (melonDS::Wide.Owner != &nds.GPU.GPU3D || !melonDS::Wide.Front ||
        melonDS::Wide.FrontW <= 0 || melonDS::Wide.FrontH <= 0) {
        return;
    }
    const uint32_t dispA = nds.GPU.GPU2D_A.DispCnt;
    const bool show3D = (((dispA >> 16) & 3) == 1) && ((dispA & (1u << 8)) != 0) && ((dispA & (1u << 3)) != 0);
    const auto& wideUnit = nds.GPU.GPU2D_A;
    const int wideBright = (wideUnit.MasterBrightness >> 14) & 3;
    const bool fullFade = (wideBright == 1 || wideBright == 2) && (wideUnit.MasterBrightness & 0x1F) >= 16;
    if (!show3D && !fullFade) return;

    wideImg.pixels = melonDS::Wide.Front;
    wideImg.w = melonDS::Wide.FrontW;
    wideImg.h = melonDS::Wide.FrontH;
    wideImg.serial = melonDS::Wide.FrontSerial;

    int mode = (wideUnit.MasterBrightness >> 14) & 3;
    int f = std::min(16, wideUnit.MasterBrightness & 0x1F);
    if ((mode != 1 && mode != 2) || !f) {
        const int effect = (wideUnit.BlendCnt >> 6) & 3;
        if ((wideUnit.BlendCnt & 1) && effect >= 2) {
            mode = (effect == 2) ? 1 : 2;
            f = std::min(16, static_cast<int>(wideUnit.EVY));
        } else {
            mode = 0;
            f = 0;
        }
    }
    wideImg.fadeMode = mode;
    wideImg.fade = f;
}

// Used only for non-field 3D scenes so genuine 3D cutscenes render in true 16:9 3D while
// 2D title/logo overlays over 3D do not bleed raw 3D or striped edges into the wings.
bool HasClean3DAtEdges(const ScreenImage& top) {
    if (!top.flags) return false;
    int layer3dCount = 0;
    int layer3dTotal = 0;
    for (int y = 0; y < 192; y += 4) {
        const uint8_t* frow = top.flags + y * 256;
        for (int x = 0; x < 256; x += 8) {
            ++layer3dTotal;
            if (LayerClass(frow[x]) == LAYER_3D) {
                ++layer3dCount;
            }
        }
    }
    if (layer3dTotal == 0 || layer3dCount * 10 < layer3dTotal * 3) {
        return false;
    }

    int edge2dNonFlat[2] = { 0, 0 };
    int edge3d[2] = { 0, 0 };
    for (int side = 0; side < 2; ++side) {
        const int x = side ? 255 : 0;
        for (int y = 0; y < 192; ++y) {
            const uint8_t cls = LayerClass(top.flags[y * 256 + x]);
            if (cls == LAYER_3D) {
                ++edge3d[side];
            } else if (cls != LAYER_BACKDROP) {
                const bool nonFlat = !top.edgeFlat || !(top.edgeFlat[y * 2 + side] & 1) ||
                                     (top.edgeBlend && (top.edgeBlend[y * 2 + side] >> 8) != 0);
                if (nonFlat) ++edge2dNonFlat[side];
            }
        }
    }
    return edge2dNonFlat[0] < 48 && edge2dNonFlat[1] < 48 && (edge3d[0] + edge3d[1]) >= 48;
}

void Bw2DexSides(Scene& sc, float viewWidth) {
    if (sc.items.size() < 2) return;
    const Element& top = sc.items[0];
    const float k = top.scale;
    const float x0 = top.dx;
    const float x1 = x0 + 256.0f * k;
    const float L = 128.0f - viewWidth * 0.5f;
    const float R = 128.0f + viewWidth * 0.5f;
    const float topY = top.dy;
    const float botY = sc.items[1].dy;
    const bool crisp = top.crisp;

    struct Band { int screen, y, h, gridY; };
    static const Band bands[] = {
        { 0, 0, 49, -1 }, { 0, 49, 127, 49 }, { 0, 176, 16, 176 },
        { 1, 0, 16, 176 }, { 1, 16, 80, -1 }, { 1, 96, 72, 56 }, { 1, 168, 24, -1 },
    };
    auto put = [&](Element e, float x, float y, float stretch) {
        e.dx = x;
        e.dy = y;
        e.scale = k;
        e.stretchX = stretch;
        e.crisp = crisp;
        sc.items.push_back(e);
    };
    for (const Band& b : bands) {
        const float y = (b.screen ? botY : topY) + b.y * k;
        if (b.gridY < 0) {
            put(Crop(b.screen, 0, b.y, 1, b.h), L - 1.0f, y, (x0 - L + 1.0f) / k);
            put(Crop(b.screen, 255, b.y, 1, b.h), x1, y, (R + 1.0f - x1) / k);
            continue;
        }
        const float tw = 32.0f * k;
        for (float x = x0 - tw; x > L - tw; x -= tw) {
            put(Crop(0, 0, b.gridY, 32, b.h), x, y, 1.0f);
        }
        for (float x = x1; x < R; x += tw) {
            put(Crop(0, 0, b.gridY, 32, b.h), x, y, 1.0f);
        }
    }
}

void Bw2DexCover(Scene& sc, float viewWidth, const ScreenImage* screens) {
    sc.name = "pokedex-open";
    const float L = 128.0f - viewWidth * 0.5f;
    const float k = viewWidth > 256.0f ? viewWidth / 256.0f : 1.0f;
    Element ball = FullScreen(1);
    ball.dx = L;
    ball.dy = 96.0f - 192.0f * k * 0.5f;
    ball.scale = k;
    sc.items = { ball };
    if (viewWidth <= 256.0f || !screens || !screens[1].pixels) return;
    const uint32_t c = screens[1].pixels[1 * 256 + 1] & 0xFFFFFFu;
    const int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
    static uint32_t side = 0x495151;
    if (r <= 90 && g <= 100 && b <= 100) side = c;
    sc.items.insert(sc.items.begin(), FillRect(L - 1.0f, -1.0f, static_cast<int>(std::ceil(viewWidth)) + 3, 194, side));
}

bool NearColor(uint32_t p, uint32_t c, int tol = 14) {
    return std::abs(static_cast<int>((p >> 16) & 255) - static_cast<int>((c >> 16) & 255)) < tol &&
           std::abs(static_cast<int>((p >> 8) & 255) - static_cast<int>((c >> 8) & 255)) < tol &&
           std::abs(static_cast<int>(p & 255) - static_cast<int>(c & 255)) < tol;
}

} // namespace

// -----------------------------------------------------------------------------
// AutoFocusState (ported from fulldex/frontend/main.cpp)
// -----------------------------------------------------------------------------

void DsFulldexMerge::AutoFocusState::Init() {
    mode = 0;
    wantBottom = false;
    manualFlip = false;
    pending = 0;
    bottomApps.clear();
    athlonApps.clear();
    touchOnlyApps.clear();

    static const char* const names[] = {
        "Bag", "PartyMenu", "NamingScreen", "Pokegear", "GearConfigure", "GearMap", "GearPhone", "GearRadio",
        "TownMap", "PCBox", "EasyChat", "VoltorbFlip", "Pokedex", "ScratchOffCards", "AlphPuzzle",
        "TrainerCard", "TrainerCardSignature", "BugContestSwapMon", "WirelessTradeSelectMon", "OptionsMenu",
        "MainMenu", "CheckSave", "DeleteSave", "ApricornBox", "PalPad", "BerryPots",
    };
    for (unsigned i = 0; i < rc_num_apps; i++) {
        for (const char* n : names) {
            if (std::strcmp(rc_apps[i].name, n) == 0) {
                bottomApps.push_back(&rc_apps[i]);
            }
        }
        if (std::strcmp(rc_apps[i].name, "PokeathlonCourse") == 0 ||
            std::strcmp(rc_apps[i].name, "PokeathlonUnkApp") == 0) {
            athlonApps.push_back(&rc_apps[i]);
        }
        if (std::strcmp(rc_apps[i].name, "AlphPuzzle") == 0 ||
            std::strcmp(rc_apps[i].name, "TrainerCardSignature") == 0) {
            touchOnlyApps.push_back(&rc_apps[i]);
        }
    }
}

bool DsFulldexMerge::AutoFocusState::TopTextBox(const uint32_t* top) {
    if (!top) return false;
    auto light = [](uint32_t c) { return ((c >> 16) & 0xFF) >= 0xD8 && ((c >> 8) & 0xFF) >= 0xD8 && (c & 0xFF) >= 0xD8; };
    auto dark = [](uint32_t c) { return ((c >> 16) & 0xFF) < 0x70 && ((c >> 8) & 0xFF) < 0x70 && (c & 0xFF) < 0x70; };
    int n = 0;
    for (int y : { 160, 168, 176 }) {
        for (int x = 16; x < 228; x++) {
            n += light(top[y * 256 + x]) ? 1 : 0;
        }
    }
    return n >= 3 * 212 * 6 / 10 && dark(top[168 * 256 + 244]) && dark(top[168 * 256 + 248]);
}

bool DsFulldexMerge::AutoFocusState::AthlonBottom(bool active, const uint32_t* top, const uint32_t* bot) const {
    return active && top && bot && !Blank(bot) && !TopTextBox(top);
}

bool DsFulldexMerge::AutoFocusState::Blank(const uint32_t* fb) {
    if (!fb) return true;
    const uint32_t c = fb[0] & 0xFFFFFFu;
    for (int i = 1; i < 256 * 192; i++) {
        if ((fb[i] & 0xFFFFFFu) != c) return false;
    }
    return true;
}

void DsFulldexMerge::AutoFocusState::Update(const uint32_t* top, const uint32_t* bot, bool fieldNow, bool appBottom) {
    const bool topBlank = Blank(top), botBlank = Blank(bot);
    bool want = wantBottom;
    int hold = 12;
    if (topBlank && botBlank) {
        // fade or load: keep current
    } else if (appBottom && !fieldNow) {
        want = true;
        hold = 1;
    } else if (fieldNow && !topBlank) {
        want = false;
        hold = 1;
    } else if (topBlank) {
        want = !fieldNow;
        hold = fieldNow ? 1 : 45;
    } else if (botBlank) {
        want = false;
    } else {
        want = false;
        for (const RcApp* app : bottomApps) {
            if (rc_ran_recently(app->section, app->execAddr, 6)) {
                want = true;
                break;
            }
        }
    }
    if (want == wantBottom) {
        pending = 0;
        return;
    }
    if (++pending >= hold) {
        wantBottom = want;
        manualFlip = false;
        pending = 0;
    }
}

bool DsFulldexMerge::AutoFocusState::Swapped() const {
    const bool base = (mode == 0) ? wantBottom : (mode == 2);
    return base != manualFlip;
}

// -----------------------------------------------------------------------------
// Lifecycle & Watch/Probe Initialization
// -----------------------------------------------------------------------------

void DsFulldexMerge::Reset() {
    rc_unload();
    rc_hide_layers[0] = 0;
    rc_hide_layers[1] = 0;

    funcWatch_ = FuncWatch{};
    bw2_ = Bw2Funcs{};
    bw1_ = Bw1Layouts{};
    pt_ = PtFuncs{};
    bw2map_ = Bw2Map{};
    std::destroy_at(&exclusives_);
    std::construct_at(&exclusives_);
    std::destroy_at(&battleWide_);
    std::construct_at(&battleWide_);

    gameCode_.clear();
    romHack_ = false;
    funcWatchOn_ = false;
    portableWatchOn_ = false;

    probeStartMenu_ = -1;
    probeStartMenuWait_ = -1;
    probeBattleInput_ = -1;
    for (int& p : probeSave_) p = -1;
    probeChoice_ = -1;
    probeMart_ = -1;
    for (int& p : probeTouch_) p = -1;
    probeFieldMap_ = -1;
    probeEvolution_ = -1;
    probeLeaves_ = -1;
    probeSaveWrite_[0] = probeSaveWrite_[1] = -1;

    appProbes_.clear();
    appMainProbes_.clear();
    appOwnSection_.clear();
    sectionStreak_.clear();
    bottomAppIdx_.clear();
    touchOnlyAppIdx_.clear();
    athlonAppIdx_.clear();
    touchOnlyFuncs_.clear();
    touchLargeFuncs_.clear();
    contestDressFunc_ = -1;
    musicalDressFunc_ = -1;

    fieldHeldBySave_ = false;
    fieldHeldByFade_ = false;
    battleSubmenuLast_ = 0;
    menuReturn_ = 0;
    lastMenuishFrame_ = 0;
    battleUnknown_ = 0;
    battleStripUntil_ = 0;
    battleSel_ = 0;
    battleFightOnly_ = false;
    battleMega_ = false;

    scene_ = Scene{};
    lastKnownBw2_ = Scene{};
    lastKnownBw2Frame_ = 0;
    lastApp_ = Scene{};
    lastAppFrame_ = 0;
    shownName_.clear();
    pendingName_.clear();
    pendingCount_ = 0;
    pictureFrame_ = 0;

    bw2BoxesTop_ = Element{};
    bw2Boxes_.clear();
    bw2BoxesFrame_ = 0;
    bw2ChoiceMissing_ = 0;

    std::memset(dexCover_, 0, sizeof(dexCover_));
    dexCoverKept_ = false;
    std::memset(dexPages_, 0, sizeof(dexPages_));
    dexPagesKept_ = false;

    shoesPix_.assign(kShoesW * kShoesH, 0);
    shoesRowBuf_.assign(256 * kShoesH, 0);
    shoesSeen_ = false;
    shoesOn_ = false;
    shoesStep_ = 0;
    shoesStepAt_ = 0;
    std::memset(shoesRect_, 0, sizeof(shoesRect_));

    prevSmKeys_ = 0;
    smWasShown_ = false;
    smTouch_ = smX_ = smY_ = 0;

    stripKind_.clear();
    prevStripKeys_ = 0;
    stripTouch_ = stripTouchX_ = stripTouchY_ = 0;
    lastMove_ = 0;
    lastStripFrame_ = 0;
    megaRow_ = 0;
    prevShoesKeys_ = 0;
    lastWideSerial_ = 0;
    wideFrames_ = 0;
}

void DsFulldexMerge::AdvanceFrame() {
    if (funcWatchOn_) funcWatch_.NextFrame();
}

void DsFulldexMerge::Init(melonDS::NDS& nds, const std::vector<uint8_t>& rom,
                          const std::string& gameCode, const std::string& romPath,
                          bool romHack, const DsMergeConfig& cfg) {
    Reset();
    gameCode_ = gameCode;
    romHack_ = romHack;

    // 1. Embedded function tables: BW2, BW1, Platinum, Diamond, Pearl, regional variants
    size_t tableSize = 0;
    const char* tableText = EmbeddedFuncs::Find(gameCode_.c_str(), &tableSize);
    if (tableText && tableSize > 0) {
        if (funcWatch_.LoadFromMemory(tableText, tableSize, rom.data(), rom.size(), gameCode_.c_str())) {
            std::vector<std::string> bw2Names;
            auto bw2Find = [&](const char* name) {
                bw2Names.emplace_back(name);
                return funcWatch_.Find(name);
            };

            bw2_.field = bw2Find("FieldmapProc_Update");
            bw2_.fieldMenu = bw2Find("EventFieldMenu_Callback");
            bw2_.bag = bw2Find("ItemMenuProc_Main");
            bw2_.battle = bw2Find("BtlMain_ProcMain");
            bw2_.battleCommand = bw2Find("BtlvCore_WaitCommandSelect");
            bw2_.battleMove = bw2Find("BtlvCore_WaitMoveSelect");
            bw2_.party = bw2Find("PokeListProc_Main");
            bw2_.trainerCard = bw2Find("TrainerCard_Main");
            bw2_.townMap = bw2Find("TownMap_ProcMain");
            bw2_.options = bw2Find("ConfigPanel_Main");
            bw2_.summary = bw2Find("PStatus_ProcMain");
            bw2_.dexList = bw2Find("ZknListSeq_Main");
            bw2_.dexEntry = bw2Find("ZukanDetail_Main");
            bw2_.dexOpen = bw2Find("ZukanOpen_Main");
            bw2_.dexApp = bw2Find("ZUKAN_Update");
            bw2_.box = bw2Find("Box2Proc_Main");
            bw2_.startContinue = bw2Find("StartMenu_Continue");
            bw2_.startMain = bw2Find("StartMenu_Main");
            bw2_.intro = bw2Find("IntroProc_Main");
            bw2_.nameEntry = bw2Find("NameEntry_ProcMain");
            bw2_.confirmDialog = bw2Find("ConfirmDialog_Update");
            bw2_.battleList = bw2Find("BPlistMain_Task");
            bw2_.battleBag = bw2Find("BBagMain_Task");
            bw2_.battleChoice = bw2Find("BChoiceMain_Task");
            bw2_.battleYesNo = bw2Find("BtlvInput_YesNoTask");
            bw2_.battleYesNoPoll = bw2Find("BtlvCore_PollYesNo");
            bw2_.setupSingle = bw2Find("BtlMain_SetupAloneSingle");
            bw2_.setupDouble = bw2Find("BtlMain_SetupAloneDouble");
            bw2_.setupTriple = bw2Find("BtlMain_SetupAloneTriple");
            bw2_.setupRotation = bw2Find("BtlMain_SetupAloneRotation");
            for (const char* f : { "BtlMain_SetupAloneMulti", "BtlMain_SetupCommSingle", "BtlMain_SetupCommDouble",
                                   "BtlMain_SetupCommTriple", "BtlMain_SetupCommRotation" }) {
                bw2_.setupOther.push_back(bw2Find(f));
            }
            bw2_.save = bw2Find("EventSave_Callback");
            bw2_.saveWrite = bw2Find("CARD_WaitBackupAsync");
            bw2_.battleTarget = bw2Find("BtlvCore_WaitTargetSelect");
            bw2_.evolution = bw2Find("ShinkaDemo_Main");
            bw2_.ballBarCreate = bw2Find("BtlvBGauge_Create");
            bw2_.ballBarTask = bw2Find("BtlvBGauge_SlideTask");
            bw2_.ballBarDelete = bw2Find("BtlvBGauge_Delete");
            for (const char* f : { "BtlvCore_WaitLevelUpWin", "BtlvCore_WaitLevelUpStats", "BtlvCore_WaitCloseLevelUpWin" }) {
                bw2_.levelUpWin.push_back(bw2Find(f));
            }
            for (const char* w : { "Flake", "Blizzard", "Flutter", "Speck", "Rain", "Thunder", "GustyRain", "Sandstorm" }) {
                for (const char* phase : { "_Main", "_FadeIn", "_FadeOut" }) {
                    bw2_.weatherObj.push_back(bw2Find((std::string(w) + phase).c_str()));
                }
            }

            bw1_.InitCode(gameCode_, funcWatch_, bw2Names);
            bw1_.battleButtons = cfg.battleButtonsSunMoon ? 2 : 1;
            pt_.InitCode(gameCode_, funcWatch_, bw2Names);

            for (const char* n : { "PoffinBerrySelection_RunPoffinCookingApp", "Mining_GameTask", "VisualCompetition_Main",
                                   "CapsuleMenu_Main", "SignatureApp_Main", "MUSICAL_DRESSUP_SYS_Main",
                                   "TRCARD_SYS_StateWaitEditProc", "TrainerCard_Main" }) {
                const int f = funcWatch_.Find(n);
                if (f >= 0) touchOnlyFuncs_.push_back(f);
                bw2Names.emplace_back(n);
            }
            for (const char* n : { "PoffinBerrySelection_RunPoffinCookingApp", "MUSICAL_DRESSUP_SYS_Main" }) {
                const int f = funcWatch_.Find(n);
                if (f >= 0) touchLargeFuncs_.push_back(f);
            }
            contestDressFunc_ = funcWatch_.Find("VisualCompetition_Main");
            musicalDressFunc_ = funcWatch_.Find("MUSICAL_DRESSUP_SYS_Main");

            if (pt_.on) {
                // Platinum has functions with Black 2 names (StartMenu_Main, CARD_WaitBackupAsync).
                bw2_ = Bw2Funcs{};
            }

            bw2map_.tall = cfg.zoom;
            if (!romHack_) {
                bw2map_.Init(gameCode_.c_str(), funcWatch_, bw2Names, nds, cfg.wide3d && cfg.wideMap);
                exclusives_.Init(gameCode_, funcWatch_, bw2Names, nds);
            }

            funcWatch_.Attach(nds, bw2Names);
            funcWatchOn_ = true;
            return;
        }
    }

    // 2. Otherwise check portable SoulSilver/HeartGold overlay watch tables (read from in-memory ROM)
    if (rc_num_chunks && rc_portable_knows(gameCode_.c_str())) {
        struct MemOverlays {
            NdsOverlays ovs;
            std::map<int, std::vector<unsigned char>> imgs;
            const unsigned char* Read(int id, unsigned* size, unsigned* ram) {
                const auto* ov = ovs.Get(static_cast<uint32_t>(id));
                if (!ov) return nullptr;
                const unsigned base = PortableOverlayBase(id);
                *ram = base ? base : ov->ram;
                if (!base || ov->ram < base) {
                    *ram = ov->ram;
                    *size = static_cast<unsigned>(ov->data.size());
                    return ov->data.data();
                }
                if (ov->ram - base > 0x400000) return nullptr;
                auto& img = imgs[id];
                img.assign(std::max<size_t>(PortableOverlaySize(id), ov->ram - base + ov->data.size()), 0);
                std::copy(ov->data.begin(), ov->data.end(), img.begin() + (ov->ram - base));
                *size = static_cast<unsigned>(img.size());
                return img.data();
            }
        } memOv;

        if (memOv.ovs.OpenMemory(rom.data(), rom.size())) {
            if (rc_portable_load(gameCode_.c_str(),
                    [](void* u, int id, unsigned* sz, unsigned* ram) -> const unsigned char* {
                        return static_cast<MemOverlays*>(u)->Read(id, sz, ram);
                    }, &memOv)) {
                rc_watch_attach(nds);
                portableWatchOn_ = true;

                // Register EVERY HG/SS probe from rc_focus_syms + rc_apps (previously omitted in libretro!)
                auto focusProbe = [](const char* name) {
                    for (unsigned i = 0; i < rc_num_focus_syms; i++) {
                        if (std::strcmp(rc_focus_syms[i].name, name) == 0) {
                            return rc_add_probe(rc_focus_syms[i].section, rc_focus_syms[i].execAddr);
                        }
                    }
                    return -1;
                };
                probeStartMenu_ = focusProbe("Task_StartMenu");
                probeStartMenuWait_ = focusProbe("Task_StartMenu_WaitApp");
                probeBattleInput_ = focusProbe("BattleInput_CheckTouch");
                static const char* const kSaveNames[6] = {
                    "sub_0203D264", "sub_0203D288", "sub_0203D2CC",
                    "sub_0203D2EC", "sub_0203D304", "TouchSaveApp_HandleSaveConfirmation"
                };
                for (int i = 0; i < 6; i++) probeSave_[i] = focusProbe(kSaveNames[i]);
                probeChoice_ = focusProbe("ov27_0225C434");
                probeMart_ = focusProbe("ov31_0225D7A0");
                static const char* const kTouchNames[6] = {
                    "TouchscreenHitbox_FindRectAtTouchHeld", "TouchscreenHitbox_FindRectAtTouchNew",
                    "TouchscreenHitbox_FindHitboxAtTouchNew", "TouchscreenHitbox_FindHitboxAtTouchHeld",
                    "TouchscreenHitbox_TouchHeldIsIn", "TouchscreenHitbox_TouchNewIsIn"
                };
                for (int i = 0; i < 6; i++) probeTouch_[i] = focusProbe(kTouchNames[i]);
                probeFieldMap_ = focusProbe("FieldMap_Main");
                probeEvolution_ = focusProbe("EvolutionScene_Task");
                probeLeaves_ = focusProbe("Task_LeavesEffect");
                probeSaveWrite_[0] = focusProbe("HandleWriteSaveAsync_NormalData");
                probeSaveWrite_[1] = focusProbe("HandleWriteSaveAsync_PCBoxes");

                appOwnSection_.assign(rc_num_apps, -1);
                sectionStreak_.assign(rc_num_sections, 0);
                for (unsigned i = 0; i < rc_num_apps; i++) {
                    if (std::strcmp(rc_apps[i].section, "main") != 0 &&
                        std::strcmp(rc_apps[i].section, "field") != 0) {
                        unsigned sharing = 0;
                        for (unsigned j = 0; j < rc_num_apps; j++) {
                            if (std::strcmp(rc_apps[j].section, rc_apps[i].section) == 0) sharing++;
                        }
                        if (sharing == 1) {
                            for (melonDS::u32 sec = 0; sec < rc_num_sections; sec++) {
                                if (std::strcmp(rc_sections[sec].name, rc_apps[i].section) == 0) {
                                    appOwnSection_[i] = static_cast<int>(sec);
                                    break;
                                }
                            }
                        }
                    }
                    appProbes_.push_back({ rc_apps[i].name, rc_add_probe(rc_apps[i].section, rc_apps[i].execAddr) });
                    appMainProbes_.push_back(appProbes_.back());
                    if (rc_apps[i].initAddr) {
                        appProbes_.push_back({ rc_apps[i].name, rc_add_probe(rc_apps[i].initSection, rc_apps[i].initAddr) });
                    }
                    if (rc_apps[i].exitAddr) {
                        appProbes_.push_back({ rc_apps[i].name, rc_add_probe(rc_apps[i].exitSection, rc_apps[i].exitAddr) });
                    }
                }
                focus_.Init();
                if (!romPath.empty() && !romHack_) {
                    exclusives_.Init(romPath, gameCode_, nds);
                }
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Probe & Section Helpers
// -----------------------------------------------------------------------------

bool DsFulldexMerge::ProbeActive(int probe, unsigned maxFrames) const {
    const unsigned last = rc_probe_last_frame(probe);
    return last != 0 && last + maxFrames >= rc_current_frame();
}

bool DsFulldexMerge::SaveWriting() const {
    for (int probe : probeSaveWrite_) {
        const unsigned last = rc_probe_last_frame(probe);
        if (last != 0 && last + 8 >= rc_current_frame()) return true;
    }
    return false;
}

bool DsFulldexMerge::AppRunning(const char* name) const {
    for (const auto& ap : appMainProbes_) {
        if (std::strcmp(ap.name, name) == 0 && ProbeActive(ap.probe, 6)) return true;
    }
    return false;
}

bool DsFulldexMerge::AppActive(const char* name) const {
    for (const auto& ap : appProbes_) {
        if (std::strcmp(ap.name, name) == 0 && ProbeActive(ap.probe, 6)) return true;
    }
    const unsigned waitLast = rc_probe_last_frame(probeStartMenuWait_);
    if (waitLast != 0 && waitLast + 3 >= rc_current_frame()) {
        for (unsigned i = 0; i < rc_num_apps; i++) {
            if (std::strcmp(rc_apps[i].name, name) == 0 &&
                appOwnSection_[i] >= 0 &&
                sectionStreak_[appOwnSection_[i]] >= 8) {
                return true;
            }
        }
    }
    return false;
}

bool DsFulldexMerge::SectionWithin(const char* name, unsigned frames) const {
    for (melonDS::u32 i = 0; i < rc_num_sections; i++) {
        if (std::strcmp(rc_sections[i].name, name) == 0) {
            return rc_section_last_frame[i] != 0 &&
                   rc_section_last_frame[i] + frames >= rc_current_frame();
        }
    }
    return false;
}

int DsFulldexMerge::TopUnitOf(const melonDS::NDS& nds) const {
    return (nds.PowerControl9 & (1u << 15)) ? 0 : 1;
}

bool DsFulldexMerge::TopScreenFaded(const melonDS::NDS& nds, int topUnit) const {
    const auto& topGpu = (topUnit == 0) ? nds.GPU.GPU2D_A : nds.GPU.GPU2D_B;
    const int brightMode = (topGpu.MasterBrightness >> 14) & 3;
    return ((brightMode == 1 || brightMode == 2) && (topGpu.MasterBrightness & 0x1F) != 0) ||
           ((topGpu.BlendCnt & 1) && ((topGpu.BlendCnt >> 6) & 3) >= 2 && topGpu.EVY != 0);
}

bool DsFulldexMerge::WeatherParticles() const {
    for (int f : bw2_.weatherObj) {
        if (funcWatch_.Ran(f, 4)) return true;
    }
    return false;
}

bool DsFulldexMerge::FieldActive() const {
    if (funcWatchOn_) {
        if (pt_.on) return funcWatch_.Ran(pt_.field, 12);
        return funcWatch_.Ran(bw2_.field, 12);
    }
    const unsigned last = rc_probe_last_frame(probeFieldMap_);
    return (last != 0 && last + 16 >= rc_current_frame()) || fieldHeldBySave_ || fieldHeldByFade_;
}

bool DsFulldexMerge::DetectBattle() const {
    if (funcWatchOn_) {
        if (pt_.on && funcWatch_.Ran(pt_.battle, 4)) return true;
        if (bw2_.battle >= 0 && funcWatch_.Ran(bw2_.battle, 4)) return true;
    }
    if (portableWatchOn_) {
        return SectionWithin("OVY_12", 4);
    }
    return false;
}

// -----------------------------------------------------------------------------
// Controller -> Touch Synthesizers (Pre-Frame)
// -----------------------------------------------------------------------------

void DsFulldexMerge::PreFrameInput(uint32_t frame, melonDS::NDS& nds, const DsMergeConfig& cfg,
                                   bool mergedActive, uint32_t& dsKeys, bool& touching,
                                   int& touchX, int& touchY) {
    // 1. Sun & Moon battle command overlay navigation + tap
    {
        SmButtons::State& sm = SmButtons::S();
        if (mergedActive && SmButtons::Shown()) {
            if (!smWasShown_) {
                prevSmKeys_ = dsKeys;
                sm.sel = SmButtons::FIGHT;
                smWasShown_ = true;
            }
            const uint32_t edge = dsKeys & ~prevSmKeys_;
            prevSmKeys_ = dsKeys;
            const int keyOf[4] = { kKeyLeft, kKeyRight, kKeyUp, kKeyDown };
            for (int k = 0; k < 4; k++) {
                if (edge & (1u << keyOf[k])) sm.sel = SmButtons::Move(sm.sel, k);
            }
            if (edge & (1u << kKeyA)) {
                smTouch_ = 4;
                smX_ = sm.touch[sm.sel][0];
                smY_ = sm.touch[sm.sel][1];
            }
            dsKeys &= ~((1u << kKeyLeft) | (1u << kKeyRight) | (1u << kKeyUp) | (1u << kKeyDown) | (1u << kKeyA));
        } else if (!SmButtons::Shown()) {
            smWasShown_ = false;
        }
        if (smTouch_ > 0) {
            touching = true;
            touchX = smX_;
            touchY = smY_;
            smTouch_--;
        }
    }

    // 2. Classic Gen 4 merged battle command / move strip navigation + tap
    {
        const bool cmd = mergedActive && std::strcmp(scene_.name, "battle-cmd") == 0 && !SmButtons::Shown();
        const bool moves = mergedActive && std::strcmp(scene_.name, "battle-moves") == 0;
        if (cmd || moves) {
            if (frame - lastStripFrame_ > 1800) lastMove_ = 0;
            lastStripFrame_ = frame;
            bool checkSel = false;
            if (stripKind_ != scene_.name) {
                stripKind_ = scene_.name;
                battleSel_ = moves ? lastMove_ : 0;
                checkSel = moves;
                prevStripKeys_ = dsKeys;
            }
            const uint32_t edge = dsKeys & ~prevStripKeys_;
            prevStripKeys_ = dsKeys;
            static const int cmdX[4] = { 128, 39, 216, 128 }, cmdY[4] = { 84, 168, 168, 172 };
            static const int movX[4] = { 64, 192, 64, 192 }, movY[4] = { 52, 52, 116, 116 };
            const melonDS::u32* screenImagesPrev = nds.GPU.Framebuffer[nds.GPU.FrontBuffer][1].get();
            auto usable = [&](int i) {
                if (cmd) return !battleFightOnly_ || i == 0;
                if (i == 4) return battleMega_;
                if (!screenImagesPrev) return true;
                for (int y = movY[i] - 16; y <= movY[i] - 12; y++) {
                    for (int x = movX[i] - 28; x <= movX[i] + 28; x++) {
                        const uint32_t c = screenImagesPrev[y * 256 + x];
                        if (((c >> 16) & 0xFF) > 200 && ((c >> 8) & 0xFF) > 200 && (c & 0xFF) > (pt_.on ? 140u : 200u)) {
                            return true;
                        }
                    }
                }
                return false;
            };
            if (checkSel && !usable(battleSel_)) battleSel_ = 0;

            static const int8_t cmdTo[4][4] = {
                { 1, 2, 0, 3 }, { 1, 3, 0, 1 }, { 3, 2, 0, 2 }, { 1, 2, 0, 3 }
            };
            static const int8_t movTo[4][4] = {
                { 0, 1, 0, 2 }, { 0, 1, 1, 3 }, { 2, 3, 0, 2 }, { 2, 3, 1, 3 }
            };
            const int keyOf[4] = { kKeyLeft, kKeyRight, kKeyUp, kKeyDown };
            for (int k = 0; k < 4; k++) {
                if (edge & (1u << keyOf[k])) {
                    if (moves && battleSel_ == 4) {
                        if (keyOf[k] != kKeyLeft) continue;
                        for (int to : { 2 * megaRow_ + 1, 2 * megaRow_, 3 - 2 * megaRow_, 2 - 2 * megaRow_ }) {
                            if (usable(to)) { battleSel_ = to; break; }
                        }
                        continue;
                    }
                    const int to = (cmd ? cmdTo : movTo)[battleSel_][k];
                    if (moves && keyOf[k] == kKeyRight && usable(4) && ((battleSel_ & 1) || !usable(to))) {
                        megaRow_ = battleSel_ >> 1;
                        battleSel_ = 4;
                    } else if (usable(to)) {
                        battleSel_ = to;
                    }
                }
            }
            if (edge & (1u << kKeyA)) {
                if (moves && battleSel_ == 4) {
                    if (usable(4)) {
                        stripTouch_ = 4;
                        stripTouchX_ = 212;
                        stripTouchY_ = 172;
                    }
                } else {
                    stripTouch_ = 4;
                    if (moves) lastMove_ = battleSel_;
                    stripTouchX_ = cmd ? cmdX[battleSel_] : movX[battleSel_];
                    stripTouchY_ = cmd ? cmdY[battleSel_] : movY[battleSel_];
                }
            }
            if (moves && (edge & (1u << kKeyB))) {
                stripTouch_ = 4;
                stripTouchX_ = 128;
                stripTouchY_ = 172;
            }
            dsKeys &= ~((1u << kKeyLeft) | (1u << kKeyRight) | (1u << kKeyUp) | (1u << kKeyDown) | (1u << kKeyA) | (1u << kKeyB));
        } else {
            stripKind_.clear();
        }
        if (stripTouch_ > 0) {
            touching = true;
            touchX = stripTouchX_;
            touchY = stripTouchY_;
            stripTouch_--;
        }
    }

    // 3. HG/SS Running Shoes button capture while overworld is visible & Y toggle in X-menu
    if (portableWatchOn_ && probeStartMenu_ >= 0 && mergedActive) {
        const melonDS::u32* tb = nds.GPU.Framebuffer[nds.GPU.FrontBuffer][1].get();
        const bool menuOpenNow = ProbeActive(probeStartMenu_);
        if (tb && FieldActive() && !menuOpenNow &&
            NearColor(tb[100 * 256 + 186], 0xBA6910) &&
            NearColor(tb[120 * 256 + 186], 0xBA6910) &&
            NearColor(tb[93 * 256 + 230], 0xEBAA59)) {
            for (int y = 0; y < kShoesH; y++) {
                for (int x = 0; x < kShoesW; x++) {
                    shoesPix_[y * kShoesW + x] = tb[(kShoesY + y) * 256 + kShoesX + x] | 0xFF000000u;
                }
            }
            // Close right edge cleanly by mirroring left outline/rim
            for (int y = 0; y < kShoesH; y++) {
                for (int k = 0; k < 3; k++) {
                    shoesPix_[y * kShoesW + kShoesW - 1 - k] = shoesPix_[y * kShoesW + 2 + k];
                }
            }
            // Re-center shoe glyph inside button face
            {
                const std::vector<uint32_t> src = shoesPix_;
                int x0 = kShoesW, x1 = -1;
                for (int y = 2; y < kShoesH - 2; y++) {
                    for (int x = 8; x < kShoesW - 5; x++) {
                        if (src[y * kShoesW + x] != src[y * kShoesW + 8]) {
                            x0 = std::min(x0, x);
                            x1 = std::max(x1, x);
                        }
                    }
                }
                const int dx = (x1 >= x0) ? static_cast<int>(std::lround(37.5 - (x0 + x1) * 0.5)) : 0;
                if (dx != 0) {
                    for (int y = 2; y < kShoesH - 2; y++) {
                        const uint32_t face = src[y * kShoesW + 8];
                        for (int x = x0; x <= x1; x++) shoesPix_[y * kShoesW + x] = face;
                        for (int x = x0; x <= x1; x++) {
                            if (src[y * kShoesW + x] != face && x + dx >= 5 && x + dx <= 70) {
                                shoesPix_[y * kShoesW + x + dx] = src[y * kShoesW + x];
                            }
                        }
                    }
                }
            }
            shoesSeen_ = true;
            shoesOn_ = NearColor(tb[120 * 256 + 200], 0xBA6910);
        }

        const uint32_t edge = dsKeys & ~prevShoesKeys_;
        prevShoesKeys_ = dsKeys;
        if (shoesRect_[2] > 0.0f && std::strcmp(scene_.name, "start-menu") == 0) {
            if ((edge & (1u << kKeyY)) && shoesStep_ == 0) {
                shoesStep_ = 1;
                shoesStepAt_ = frame;
            }
            dsKeys &= ~(1u << kKeyY);
        }
        const uint32_t since = frame - shoesStepAt_;
        if (shoesStep_ == 1) {
            dsKeys |= (1u << kKeyB);
            if (since >= 3) { shoesStep_ = 2; shoesStepAt_ = frame; }
        } else if (shoesStep_ == 2) {
            if (!menuOpenNow && FieldActive() && since >= 8) { shoesStep_ = 3; shoesStepAt_ = frame; }
            else if (since > 120) shoesStep_ = 0;
        } else if (shoesStep_ == 3) {
            touching = true;
            touchX = kShoesX + kShoesW / 2;
            touchY = kShoesY + kShoesH / 2;
            if (since >= 4) { shoesStep_ = 4; shoesStepAt_ = frame; }
        } else if (shoesStep_ == 4) {
            dsKeys |= (1u << kKeyX);
            if (since >= 3) shoesStep_ = 0;
        }
    }

    (void)cfg;
}

// -----------------------------------------------------------------------------
// Scene Selection: Gen 4 Battle Input Panel
// -----------------------------------------------------------------------------

Scene DsFulldexMerge::Gen4BattleInput(uint32_t frame, const DsMergeConfig& cfg,
                                          float viewWidth, const ScreenImage* screens) {
    Scene sc;
    sc.name = "battle";
    sc.items = { FullScreen(0) };
    sc.edgeFill = false;
    const uint32_t* b = screens[1].pixels;
    if (!b) return sc;

    auto rgb = [&](int x, int y, int& r, int& g, int& bl) {
        const uint32_t c = b[y * 256 + x];
        r = (c >> 16) & 0xFF;
        g = (c >> 8) & 0xFF;
        bl = c & 0xFF;
    };
    auto blue = [&](int x, int y) { int r, g, bl; rgb(x, y, r, g, bl); return bl > 150 && r < 110 && g > 90 && g < 200 && bl > r + 60; };
    auto red = [&](int x, int y) { int r, g, bl; rgb(x, y, r, g, bl); return r > 180 && g < 120 && bl < 120; };
    auto orange = [&](int x, int y) { int r, g, bl; rgb(x, y, r, g, bl); return r > 180 && g > 110 && g < 200 && bl < 110; };
    auto edge = [&](int x, int y) { int r, g, bl; rgb(x, y, r, g, bl); return std::max({ r, g, bl }) - std::min({ r, g, bl }) < 16 && r < 200; };
    auto lit = [&](int x, int y) { int r, g, bl; rgb(x, y, r, g, bl); return r > 160 && g > 160 && bl > 160; };

    const int ptPanel = pt_.on ? pt_.BattlePanel(funcWatch_) : 0;
    const bool dpShown = pt_.dp && !AutoFocusState::Blank(screens[1].pixels);
    battleFightOnly_ = pt_.dp ? (dpShown && ptPanel == 2)
                              : (pt_.on && (ptPanel == 0 || ptPanel == 2) &&
                                 red(128, 60) && !orange(40, 160) && !blue(128, 166) && !blue(40, 166));
    const bool cmd = pt_.dp ? ((dpShown && ptPanel == 1) || battleFightOnly_)
                            : ((red(128, 60) && orange(40, 160) && blue(128, 166) && ptPanel != 4) || battleFightOnly_);

    auto megaFace = [&](int x, int y) {
        int r, g, bl;
        rgb(x, y, r, g, bl);
        return blue(x, y) || (bl > 230 && g > 190 && r > 100);
    };
    const bool megaButton = !pt_.on && blue(40, 166) && blue(128, 166) && edge(174, 166) && edge(177, 166) &&
                            megaFace(186, 166) && megaFace(238, 166);
    const bool moves = pt_.dp ? (dpShown && ptPanel == 3)
                              : (!cmd && ptPanel != 4 && blue(40, 166) && blue(128, 166) && (blue(216, 166) || megaButton));
    battleMega_ = moves && megaButton;

    const bool yes = red(128, 50) || red(128, 64);
    const bool no = blue(128, 124) || blue(128, 136);
    const bool yesNo = !pt_.dp && !blue(128, 166) && !orange(40, 160) &&
                       ((yes && no) || (yes && lit(128, 124) && edge(128, 112)) || (no && lit(128, 50) && edge(128, 40)));
    const bool idle = AutoFocusState::Blank(screens[1].pixels) || (!blue(128, 166) && !red(128, 60));

    battleUnknown_ = (cmd || moves || idle || yesNo) ? 0 : (battleUnknown_ + 1);
    if (ptPanel == 4 && !cmd && !moves && !AutoFocusState::Blank(screens[1].pixels)) {
        battleUnknown_ = std::max(battleUnknown_, 20);
    }

    if (cmd) battleStripUntil_ = frame + 20;
    else if (moves || idle) battleStripUntil_ = 0;

    const float L = 128.0f - viewWidth * 0.5f;
    auto put = [&](int sx, int sy, int sw, int sh, float x, float y, float scale) {
        sc.items.push_back({ 1, sx, sy, sw, sh, x, y, scale, 0, 255, false });
    };

    if (cmd || moves || frame < battleStripUntil_) {
        sc.name = cmd ? "battle-cmd" : moves ? "battle-moves" : "battle-strip";
        const float bandY = 144.0f, bandH = 48.0f;
        const float viewL = L, viewR = 128.0f + viewWidth * 0.5f;
        const bool translated = BaseGameCode(gameCode_) != gameCode_;
        const bool sunMoon = cmd && SmButtons::S().on;
        const float smWant = (bandH - 6.0f) * 1025.0f / 375.0f;
        const int smRest = std::max(150, static_cast<int>(viewWidth - smWant - 18.0f));
        const bool narrow = sunMoon ? (viewWidth - smRest - 18.0f < 80.0f) : (viewWidth < 300.0f);
        const int edgeW = narrow ? 0 : 10;
        const int half = static_cast<int>(viewWidth * 0.5f) - edgeW;
        const int boxW = narrow ? 0 : sunMoon ? std::min(246, smRest)
            : std::min(246, translated ? std::max(half, std::min(240, static_cast<int>(viewWidth * 0.6f) - edgeW)) : half);

        if (!narrow) {
            sc.items.push_back({ 0, 0, 144, boxW, 48, viewL, bandY, 1.0f, 0, 255, false });
            Element boxEdge = { 0, 0, 144, edgeW, 48, viewL + boxW, bandY, 1.0f, 0, 255, false };
            boxEdge.flipX = true;
            sc.items.push_back(boxEdge);
        }

        const float panelX = viewL + boxW + edgeW;
        const float panelY = bandY;
        const float panelW = viewR - panelX;
        const float panelH = bandH;
        const float pad = 3.0f, gap = 4.0f;
        sc.items.push_back(FillRect(panelX, panelY, static_cast<int>(std::ceil(panelW)) + 1, static_cast<int>(panelH), 0x202020));

        std::vector<size_t> outlined;
        const float innerX = panelX + pad;
        const float innerW = panelW - pad - 16.0f / 8.0f;
        const float rowH = (panelH - 2.0f * pad - gap) * 0.5f;
        const float rowY = panelY + pad;
        const float row2Y = rowY + rowH + gap;

        struct Cut { int sx, sy, sw, sh, lx0, lx1, tileX, tileW; };
        bool narrowToFit = false;
        bool centreLabel = false;

        auto button = [&](const Cut& c, float dx, float dy, float dw, uint8_t drop) {
            const float scl = rowH / c.sh;
            Element backing = FillRect(dx, dy, 1000, static_cast<int>(std::lround(1000 * rowH / dw)), 0x101218);
            backing.scale = dw / 1000.0f;
            outlined.push_back(sc.items.size());
            sc.items.push_back(backing);
            auto piece = [&](int sx, int sw, float x) {
                put(sx, c.sy, sw, c.sh, x, dy, scl);
                sc.items.back().drop = drop;
            };
            const bool tight = dw < c.sw * scl - 0.5f;
            if (!centreLabel && dw <= c.sw * scl + 0.5f && (!tight || narrowToFit)) {
                piece(c.sx, c.sw, dx + (dw - c.sw * scl) * 0.5f);
                if (narrowToFit && dw < c.sw * scl) {
                    sc.items.back().dx = dx;
                    sc.items.back().stretchX = dw / (c.sw * scl);
                }
                return;
            }
            auto rowColour = [&](int y) {
                uint32_t flat = 0;
                int bestN = 0;
                for (int x = c.tileX; x < c.tileX + c.tileW; x++) {
                    const uint32_t col = b[y * 256 + x] & 0xFFFFFFu;
                    int n = 0;
                    for (int x2 = c.tileX; x2 < c.tileX + c.tileW; x2++) {
                        if ((b[y * 256 + x2] & 0xFFFFFFu) == col) n++;
                    }
                    if (n > bestN) { bestN = n; flat = col; }
                }
                return flat;
            };
            int lx0 = c.lx0, lx1 = c.lx1;
            {
                uint32_t flatRow[64];
                const int rows = std::min(c.sh, 64);
                for (int y = 0; y < rows; y++) flatRow[y] = rowColour(c.sy + y);
                auto plain = [&](int x) {
                    for (int y = 0; y < rows; y++) {
                        if ((b[(c.sy + y) * 256 + x] & 0xFFFFFFu) != flatRow[y]) return false;
                    }
                    return true;
                };
                const int end = c.sx + c.sw;
                int a = c.tileX + c.tileW;
                while (a < end && plain(a)) a++;
                int r = end - 1;
                while (r > a && !plain(r)) r--;
                int e = r;
                while (e > a && plain(e)) e--;
                if (a < end && r > a && e >= a && e < r) {
                    lx0 = std::min(lx0, a);
                    lx1 = std::max(lx1, e + 1);
                }
            }
            for (int y0 = c.sy; y0 < c.sy + c.sh;) {
                const uint32_t col = rowColour(y0);
                int y1 = y0 + 1;
                while (y1 < c.sy + c.sh && rowColour(y1) == col) y1++;
                const float top = (y0 - c.sy) * scl;
                const float bottom = (y1 < c.sy + c.sh) ? ((y1 - c.sy) * scl + 0.5f) : rowH;
                Element body = FillRect(dx, dy + top, 1000, static_cast<int>(std::lround(1000 * (bottom - top) / dw)), col);
                body.scale = dw / 1000.0f;
                sc.items.push_back(body);
                y0 = y1;
            }
            if (!centreLabel && !tight) {
                piece(c.sx, lx0 - c.sx, dx);
                piece(lx1, c.sx + c.sw - lx1, dx + dw - (c.sx + c.sw - lx1) * scl);
            }
            piece(lx0, lx1 - lx0, dx + (dw - (lx1 - lx0) * scl) * 0.5f);
            if (tight && (lx1 - lx0) * scl > dw) {
                sc.items.back().dx = dx;
                sc.items.back().stretchX = dw / ((lx1 - lx0) * scl);
            }
        };

        if (cmd && SmButtons::S().on) {
            static const int hgTouch[SmButtons::COUNT][4] = {
                { 30, 40, 196, 90 }, { 182, 151, 68, 34 }, { 6, 152, 66, 34 }, { 94, 158, 68, 34 }
            };
            static const int ptTouch[SmButtons::COUNT][4] = {
                { 39, 40, 178, 90 }, { 188, 154, 56, 33 }, { 12, 154, 56, 33 }, { 100, 162, 56, 30 }
            };
            const float bandRoom = 2.0f * rowH + gap;
            const float smWide = std::min(innerW, bandRoom * 1025.0f / 375.0f);
            const float smH = smWide * 375.0f / 1025.0f;
            SmButtons::Draw(sc, innerX + innerW - smWide, rowY + (bandRoom - smH) * 0.5f,
                            smWide, smH, pt_.on ? ptTouch : hgTouch, battleFightOnly_);
        } else if (cmd) {
            static const Cut cuts[4] = {
                { 30, 60, 196, 34, 80, 147, 33, 4 }, { 6, 152, 66, 34, 30, 51, 9, 4 },
                { 182, 151, 68, 34, 192, 241, 185, 4 }, { 94, 158, 68, 34, 118, 139, 97, 4 }
            };
            static const Cut ptCuts[4] = {
                { 39, 64, 178, 34, 54, 202, 50, 4 }, { 12, 154, 56, 33, 18, 62, 14, 4 },
                { 188, 154, 56, 33, 192, 240, 188, 4 }, { 100, 162, 56, 30, 106, 150, 102, 4 }
            };
            const Cut* cut = pt_.on ? ptCuts : cuts;
            const float cellW = (innerW - 2.0f * gap) / 3.0f;
            Cut fight = cut[0];
            if (!pt_.on) {
                int x0 = 256, x1 = -1, y0 = 192, y1 = -1;
                for (int y = 48; y < 121; y++) {
                    const uint32_t face = b[y * 256 + 40] & 0xFFFFFFu;
                    for (int x = 41; x < 216; x++) {
                        if ((b[y * 256 + x] & 0xFFFFFFu) != face) {
                            x0 = std::min(x0, x); x1 = std::max(x1, x);
                            y0 = std::min(y0, y); y1 = std::max(y1, y);
                        }
                    }
                }
                if (x1 >= x0 && x1 - x0 < 140 && y1 - y0 < fight.sh - 2) {
                    fight.lx0 = x0 - 2;
                    fight.lx1 = x1 + 3;
                    fight.sy = std::clamp((y0 + y1 + 1) / 2 - fight.sh / 2, 45, 124 - fight.sh);
                }
                centreLabel = true;
            }
            button(fight, innerX, rowY, 2.0f * cellW + gap, 0);
            centreLabel = false;
            if (!battleFightOnly_) {
                button(cut[1], innerX, row2Y, cellW, 0);
                button(cut[2], innerX + 2.0f * (cellW + gap), row2Y, innerW - 2.0f * (cellW + gap), 0);
                button(cut[3], innerX + cellW + gap, row2Y, cellW, 0);
            }
            const float partyX = innerX + 2.0f * (cellW + gap);
            const float partyW = innerW - 2.0f * (cellW + gap);
            const uint8_t drop = LAYER_BG0 | LAYER_BG1 | LAYER_BG2 | LAYER_BG3 | LAYER_BACKDROP;
            const float ball = 17.0f, ballGapX = 4.0f, ballGapY = 4.0f;
            const float ps = std::min(partyW / (3.0f * ball + 2.0f * ballGapX), (rowH - 1.0f) / (2.0f * ball + ballGapY));
            const float px = partyX + (partyW - (3.0f * ball + 2.0f * ballGapX) * ps) * 0.5f;
            const float py = rowY + (rowH - (2.0f * ball + ballGapY) * ps) * 0.5f;
            for (int i = 0; i < 6; i++) {
                put(4 + 19 * i, 5, static_cast<int>(ball), static_cast<int>(ball),
                    px + (i % 3) * (ball + ballGapX) * ps,
                    py + (i / 3) * (ball + ballGapY) * ps, ps);
                sc.items.back().drop = drop;
                sc.items.back().keys[0] = 0x383030;
                sc.items.back().keys[1] = 0x414141;
            }
        } else if (moves) {
            const float natural = 126.0f * rowH / 38.0f;
            const float megaW = battleMega_ ? std::clamp(innerW - 2.0f * natural - 3.0f * gap, 26.0f, 40.0f) : 0.0f;
            const float movesW = battleMega_ ? (innerW - megaW - gap) : innerW;
            const float cellW = (movesW - gap) * 0.5f;
            static const int slotX[4] = { 1, 129, 1, 129 }, slotY[4] = { 25, 25, 89, 89 };
            narrowToFit = battleMega_;
            for (int i = 0; i < 4; i++) {
                const Cut c = pt_.on
                    ? Cut{ slotX[i] + 2, slotY[i] + 10, 122, 40, slotX[i] + 14, slotX[i] + 112, slotX[i] + 5, 4 }
                    : Cut{ slotX[i], slotY[i] + 9, 126, 38, slotX[i] + 15, slotX[i] + 109, slotX[i] + 12, 3 };
                button(c, innerX + (i & 1) * (cellW + gap), (i >> 1) ? row2Y : rowY,
                       (i & 1) ? (movesW - cellW - gap) : cellW, LAYER_BG2);
            }
            narrowToFit = false;
            if (battleMega_) {
                const float mx = innerX + movesW + gap;
                const float mh = 2.0f * rowH + gap;
                Element backing = FillRect(mx, rowY, 1000, static_cast<int>(std::lround(1000 * mh / megaW)), 0x101218);
                backing.scale = megaW / 1000.0f;
                outlined.push_back(sc.items.size());
                sc.items.push_back(backing);
                for (int y0 = 157; y0 < 192;) {
                    const uint32_t col = b[y0 * 256 + 185] & 0xFFFFFFu;
                    int y1 = y0 + 1;
                    while (y1 < 192 && (b[y1 * 256 + 185] & 0xFFFFFFu) == col) y1++;
                    const float top = (y0 - 157) * mh / 35.0f;
                    const float bottom = (y1 - 157) * mh / 35.0f;
                    Element body = FillRect(mx, rowY + top, 1000,
                                            std::max(1, static_cast<int>(std::lround(1000 * (bottom - top) / megaW))), col);
                    body.scale = megaW / 1000.0f;
                    sc.items.push_back(body);
                    y0 = y1;
                }
                const float symW = std::min(megaW - 4.0f, (mh - 4.0f) * 32.0f / 26.0f);
                const float symS = symW / 32.0f;
                Element sym = Crop(1, 196, 159, 32, 26);
                sym.dx = mx + (megaW - 32.0f * symS) * 0.5f;
                sym.dy = rowY + (mh - 26.0f * symS) * 0.5f;
                sym.scale = symS;
                sym.drop = LAYER_BG0 | LAYER_BG1 | LAYER_BG2 | LAYER_BG3 | LAYER_BACKDROP;
                sc.items.push_back(sym);
            }
        }

        if ((cmd || moves) && !SmButtons::S().on &&
            static_cast<unsigned>(battleSel_) < outlined.size()) {
            Element& chosen = sc.items[outlined[battleSel_]];
            chosen.border = true;
            chosen.borderColor = 0xFFFFFF;
            chosen.borderWidth = 10;
        }
    } else if (yesNo) {
        sc.name = "battle-yesno";
        const float viewR = 128.0f + viewWidth * 0.5f;
        const float panelW = 148.0f, panelH = 84.0f;
        const float px = viewR - panelW - 10.0f, py = 100.0f;
        sc.items.push_back(FillRect(px, py, static_cast<int>(panelW), static_cast<int>(panelH), 0x181A22));
        sc.items.back().border = true;
        sc.items.back().borderRadius = 6.0f;
        put(24, 30, 208, 44, px + 8.0f, py + 8.0f, (panelW - 16.0f) / 208.0f);
        put(24, 108, 208, 44, px + 8.0f, py + 44.0f, (panelW - 16.0f) / 208.0f);
    } else if (battleUnknown_ >= 8) {
        sc.name = "battle-menu";
        const float scale = std::min((126.0f - L) / 256.0f, 98.0f / 192.0f);
        const float mw = 256.0f * scale, mh = 192.0f * scale;
        const float mx = 128.0f + viewWidth * 0.5f - mw - 6.0f;
        const float my = 192.0f - mh - 6.0f;
        Element menuEl = FullScreen(1);
        menuEl.dx = mx;
        menuEl.dy = my;
        menuEl.scale = scale;
        menuEl.border = true;
        menuEl.borderRadius = 4.0f;
        sc.items.push_back(menuEl);
    }

    return sc;
}

// -----------------------------------------------------------------------------
// Scene Selection: BW2 / BW1 / DPPt (FuncWatch)
// -----------------------------------------------------------------------------

Scene DsFulldexMerge::PickSceneBw2(uint32_t frame, const melonDS::NDS& nds, const DsMergeConfig& cfg,
                                       float viewWidth, const ScreenImage* screens) {
    Scene sc;
    sc.smartEdges = true;
    auto only = [&](const char* name, int screen) {
        sc.name = name;
        sc.items = { FullScreen(screen) };
        sc.softBars = cfg.wide3d && viewWidth > 256.5f;
        return sc;
    };
    const float viewLeft = 128.0f - viewWidth * 0.5f;
    const float viewRight = 128.0f + viewWidth * 0.5f;
    const bool wideView = viewWidth >= 300.0f;

    // 1. Platinum & Diamond/Pearl layouts when PtFuncs is active
    if (pt_.on) {
        if (funcWatch_.Ran(pt_.battle, 6)) {
            if (funcWatch_.Ran(pt_.battleParty, 4) || funcWatch_.Ran(pt_.battleBag, 4)) {
                return only("battle", 1);
            }
            sc = Gen4BattleInput(frame, cfg, viewWidth, screens);
            sc.wide = viewWidth > 256.5f && !TopScreenFaded(nds, TopUnitOf(nds));
            return sc;
        }
        if (funcWatch_.Ran(pt_.bag, 4)) return only("bag", 1);
        if (funcWatch_.Ran(pt_.party, 4)) return only("bottom", 1);
        if (funcWatch_.Ran(pt_.summary, 4)) return only("summary", 0);
        if (funcWatch_.Ran(pt_.box, 4)) return only("pc-box", 1);
        if (funcWatch_.Ran(pt_.dex, 4)) return only("pokedex", 1);
        if (funcWatch_.Ran(pt_.townMap, 4)) return only("map", 1);
        if (funcWatch_.Ran(pt_.trainerCard, 4)) return only("trainer-card", 1);
        if (funcWatch_.Ran(pt_.options, 4)) return only("options", 1);
        if (funcWatch_.Ran(pt_.naming, 4)) return only("naming", 1);
        if (funcWatch_.Ran(pt_.startMenu, 4)) {
            sc.name = "start-menu";
            Element top = FullScreen(0);
            top.wideOnly = false;
            sc.items = { top };
            sc.wide = viewWidth > 256.5f;
            if (wideView) {
                Element panel = Crop(1, 0, 0, 256, 192);
                const float scale = std::min((viewWidth - 266.0f) / 256.0f, 0.72f);
                if (scale > 0.25f) {
                    panel.dx = viewRight - 256.0f * scale - 6.0f;
                    panel.dy = 96.0f - 192.0f * scale * 0.5f;
                    panel.scale = scale;
                    panel.border = true;
                    panel.borderRadius = 4.0f;
                    sc.items.push_back(panel);
                }
            }
            return sc;
        }
        if (funcWatch_.Ran(pt_.field, 8) || funcWatch_.Ran(pt_.intro, 4)) {
            sc.name = funcWatch_.Ran(pt_.field, 8) ? "overworld" : "top";
            sc.items = { FullScreen(0) };
            sc.wide = (viewWidth > 256.5f) && funcWatch_.Ran(pt_.field, 8);
            sc.softBars = cfg.wide3d && (viewWidth > 256.5f) && !sc.wide;
            if (pt_.Weather(funcWatch_, 4)) sc.weatherObj = true;
            return sc;
        }
        // Fallback between scenes on DPPt
        if (screens[1].pixels && !AutoFocusState::Blank(screens[1].pixels) && AutoFocusState::Blank(screens[0].pixels)) {
            return only("bottom", 1);
        }
        sc.name = "top";
        sc.items = { FullScreen(0) };
        sc.wide = false;
        sc.softBars = cfg.wide3d && (viewWidth > 256.5f);
        return sc;
    }

    // 2. Pokemon Black / White / Black 2 / White 2
    if (funcWatch_.Ran(bw2_.dexOpen, 4)) {
        Bw2DexCover(sc, viewWidth, screens);
        lastKnownBw2_ = sc;
        lastKnownBw2Frame_ = frame;
        return sc;
    }
    if (funcWatch_.Ran(bw2_.dexList, 4) || funcWatch_.Ran(bw2_.dexEntry, 4) || funcWatch_.Ran(bw2_.dexApp, 4)) {
        sc.name = "pokedex";
        const float k = 192.0f / 384.0f;
        Element top = FullScreen(0);
        top.dx = 128.0f - 128.0f * k;
        top.dy = 0.0f;
        top.scale = k;
        Element bot = FullScreen(1);
        bot.dx = 128.0f - 128.0f * k;
        bot.dy = 192.0f * k;
        bot.scale = k;
        sc.items = { top, bot };
        if (viewWidth > 256.0f && funcWatch_.Ran(bw2_.dexList, 4)) {
            Bw2DexSides(sc, viewWidth);
        } else {
            sc.softBars = false;
        }
        if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
        lastKnownBw2_ = sc;
        lastKnownBw2Frame_ = frame;
        return sc;
    }

    if (funcWatch_.Ran(bw2_.startContinue, 6) && !funcWatch_.Ran(bw2_.field, 2)) {
        sc.name = "continue";
        sc.items = { FillRect(viewLeft - 1.0f, 0.0f, static_cast<int>(viewWidth) + 3, 192, 0x000000) };
        Element top = FullScreen(0);
        sc.items.push_back(top);
        lastKnownBw2_ = sc;
        lastKnownBw2Frame_ = frame;
        return sc;
    }
    if (funcWatch_.Ran(bw2_.startMain, 4) || funcWatch_.Ran(bw2_.intro, 4)) {
        if (funcWatch_.Ran(bw2_.confirmDialog, 4)) {
            return only("intro-touch", 1);
        }
        sc = only("top", 0);
        if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
        return sc;
    }
    if (funcWatch_.Ran(bw2_.nameEntry, 4)) return only("naming", 1);
    if (funcWatch_.Ran(bw2_.bag, 4)) return only("bag", 1);
    if (funcWatch_.Ran(bw2_.party, 4)) return only("bottom", 1);
    if (funcWatch_.Ran(bw2_.summary, 4)) {
        sc = only("summary", 0);
        if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
        return sc;
    }
    if (funcWatch_.Ran(bw2_.box, 4)) return only("pc-box", 1);
    if (funcWatch_.Ran(bw2_.townMap, 4)) {
        sc = only("map", 1);
        if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
        return sc;
    }
    if (funcWatch_.Ran(bw2_.trainerCard, 4)) return only("trainer-card", 1);
    if (funcWatch_.Ran(bw2_.options, 4)) return only("options", 1);

    if (funcWatch_.Ran(bw2_.battle, 6) || funcWatch_.Ran(bw2_.evolution, 4)) {
        if (funcWatch_.Ran(bw2_.battleList, 4) || funcWatch_.Ran(bw2_.battleBag, 4)) {
            sc = only("battle-list", 1);
            if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
            return sc;
        }
        if (funcWatch_.Ran(bw2_.battleTarget, 4) || funcWatch_.Ran(bw2_.battleChoice, 4)) {
            sc = only("battle-choice", 1);
            if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
            return sc;
        }
        if (funcWatch_.Ran(bw2_.battleYesNo, 4) || funcWatch_.Ran(bw2_.battleYesNoPoll, 4)) {
            sc.name = "battle-yesno";
            sc.items = { FullScreen(0) };
            sc.wide = (viewWidth > 256.5f) && !TopScreenFaded(nds, TopUnitOf(nds));
            if (wideView && screens[1].pixels && !AutoFocusState::Blank(screens[1].pixels)) {
                Element yesno = Crop(1, 0, 24, 256, 136);
                const float scale = 0.55f;
                yesno.dx = viewRight - 256.0f * scale - 8.0f;
                yesno.dy = 192.0f - 136.0f * scale - 8.0f;
                yesno.scale = scale;
                yesno.border = true;
                yesno.borderRadius = 4.0f;
                sc.items.push_back(yesno);
            }
            if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
            return sc;
        }

        sc.name = "battle";
        sc.items = { FullScreen(0) };
        sc.wide = (viewWidth > 256.5f) && !TopScreenFaded(nds, TopUnitOf(nds)) && !funcWatch_.Ran(bw2_.evolution, 4);
        sc.edgeFill = false;
        if (bw1_.on) {
            bw1_.topFaded = TopScreenFaded(nds, TopUnitOf(nds));
            bw1_.Adjust(sc, viewWidth, screens);
        } else if (wideView && !funcWatch_.Ran(bw2_.evolution, 4)) {
            const bool hasCmd = funcWatch_.Ran(bw2_.battleCommand, 4);
            const bool hasMove = funcWatch_.Ran(bw2_.battleMove, 4);
            if ((hasCmd || hasMove) && screens[1].pixels) {
                Element panel = Crop(1, 0, 0, 256, 192);
                const float scale = std::min((viewWidth - 266.0f) / 256.0f, 0.44f);
                if (scale > 0.20f) {
                    panel.dx = viewRight - 256.0f * scale - 6.0f;
                    panel.dy = 192.0f - 192.0f * scale - 6.0f;
                    panel.scale = scale;
                    panel.border = true;
                    panel.borderRadius = 4.0f;
                    sc.items.push_back(panel);
                }
            }
        }
        lastKnownBw2_ = sc;
        lastKnownBw2Frame_ = frame;
        return sc;
    }

    if (funcWatch_.Ran(bw2_.save, 4) || funcWatch_.Ran(bw2_.saveWrite, 4)) {
        sc.name = "save";
        sc.items = { FullScreen(0) };
        sc.wide = (viewWidth > 256.5f);
        lastKnownBw2_ = sc;
        lastKnownBw2Frame_ = frame;
        return sc;
    }

    // Overworld / X-Menu
    const bool fieldMenu = funcWatch_.Ran(bw2_.fieldMenu, 4);
    const bool field = funcWatch_.Ran(bw2_.field, 8);
    if (fieldMenu) {
        sc.name = "start-menu";
        sc.items = { FullScreen(0) };
        sc.wide = (viewWidth > 256.5f);
        if (wideView && screens[1].pixels) {
            Element menuEl = Crop(1, 0, 0, 256, 192);
            const float scale = std::min((viewWidth - 266.0f) / 256.0f, 0.72f);
            if (scale > 0.25f) {
                menuEl.dx = viewRight - 256.0f * scale - 6.0f;
                menuEl.dy = 96.0f - 192.0f * scale * 0.5f;
                menuEl.scale = scale;
                menuEl.border = true;
                menuEl.borderRadius = 4.0f;
                sc.items.push_back(menuEl);
            }
        }
        if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
        lastKnownBw2_ = sc;
        lastKnownBw2Frame_ = frame;
        return sc;
    }
    if (field) {
        sc.name = "overworld";
        sc.items = { FullScreen(0) };
        sc.wide = (viewWidth > 256.5f);
        sc.weatherObj = WeatherParticles();
        if (bw1_.on) bw1_.Adjust(sc, viewWidth, screens);
        lastKnownBw2_ = sc;
        lastKnownBw2Frame_ = frame;
        return sc;
    }

    // Unknown frame: hold recent BW2 layout during transitions, else side-by-side or spread
    if (lastKnownBw2Frame_ != 0 && frame - lastKnownBw2Frame_ < 15 && !lastKnownBw2_.items.empty()) {
        return lastKnownBw2_;
    }
    sc.name = "spread";
    const float k = std::min((viewWidth - 4.0f) / 512.0f, 1.0f);
    Element topE = FullScreen(0);
    topE.dx = 128.0f - 256.0f * k - 2.0f;
    topE.dy = 96.0f - 96.0f * k;
    topE.scale = k;
    Element botE = FullScreen(1);
    botE.dx = 130.0f;
    botE.dy = 96.0f - 96.0f * k;
    botE.scale = k;
    sc.items = { topE, botE };
    sc.bgColor = 0x07071A;
    return sc;
}

// -----------------------------------------------------------------------------
// Scene Selection: HeartGold / SoulSilver (Portable Probes + AutoFocus)
// -----------------------------------------------------------------------------

Scene DsFulldexMerge::PickSceneHgss(uint32_t frame, const melonDS::NDS& nds, const DsMergeConfig& cfg,
                                        float viewWidth, const ScreenImage* screens) {
    Scene sc;
    sc.smartEdges = true;
    auto only = [&](const char* name, int screen) {
        sc.name = name;
        sc.items = { FullScreen(screen) };
        sc.softBars = cfg.wide3d && viewWidth > 256.5f;
        return sc;
    };

    const bool worldWide = viewWidth > 256.5f;
    const bool wideView = viewWidth >= 300.0f;
    const float viewR = 128.0f + viewWidth * 0.5f;

    // 1. Evolution scene
    if (ProbeActive(probeEvolution_, 6)) {
        sc = only("top", 0);
        sc.wide = worldWide;
        return sc;
    }

    // 2. Battle (overlay 12)
    if (SectionWithin("OVY_12", 4)) {
        // Battle Bag / Party submenu (overlay 8 without battle effects)
        if (battleSubmenuLast_ != 0 && rc_current_frame() - battleSubmenuLast_ <= 4) {
            return only("battle-list", 1);
        }
        sc = Gen4BattleInput(frame, cfg, viewWidth, screens);
        sc.wide = worldWide && !TopScreenFaded(nds, TopUnitOf(nds));
        return sc;
    }

    // 3. Specific HG/SS touch apps driven on bottom screen
    if (AppActive("Bag") || AppActive("ApricornBox") || AppActive("BerryPots")) return only("bag", 1);
    if (AppActive("PartyMenu") || AppActive("BugContestSwapMon") || AppActive("WirelessTradeSelectMon")) return only("bottom", 1);
    if (AppActive("NamingScreen")) return only("naming", 1);
    if (AppActive("TownMap") || AppActive("GearMap")) return only("map", 1);
    if (AppActive("PCBox")) return only("pc-box", 1);
    if (AppActive("OptionsMenu") || AppActive("MainMenu") || AppActive("CheckSave") || AppActive("DeleteSave")) return only("bottom", 1);
    if (AppActive("TrainerCard") || AppActive("TrainerCardSignature") || AppActive("EasyChat") ||
        AppActive("VoltorbFlip") || AppActive("ScratchOffCards") || AppActive("AlphPuzzle") ||
        AppActive("PalPad")) {
        return only("bottom", 1);
    }
    if (AppActive("Pokegear") || AppActive("GearConfigure") || AppActive("GearPhone") || AppActive("GearRadio")) {
        return only("phone", 1);
    }
    if (AppActive("Pokedex")) {
        if (wideView) {
            // Side-by-side Pokedex open layout in wide view
            sc.name = "pokedex-list";
            const float k = std::min((viewWidth - 8.0f) / 512.0f, 1.0f);
            Element t = FullScreen(0);
            t.dx = 128.0f - 256.0f * k - 2.0f;
            t.dy = 96.0f - 96.0f * k;
            t.scale = k;
            Element b = FullScreen(1);
            b.dx = 130.0f;
            b.dy = 96.0f - 96.0f * k;
            b.scale = k;
            sc.items = { t, b };
            sc.softBars = true;
            return sc;
        }
        return only("pokedex", 1);
    }
    if (ProbeActive(probeMart_, 4)) return only("mart", 1);

    // 4. Overworld X-menu open: widescreen overworld on top + transparent LAYER_BG1 floating menu + Running Shoes widget
    if (ProbeActive(probeStartMenu_, 4) || (menuReturn_ > 0 && !FieldActive())) {
        sc.name = "start-menu";
        sc.items = { FullScreen(0) };
        sc.wide = worldWide;
        if (wideView && screens[1].pixels) {
            const float mw = 132.0f, mh = 192.0f * mw / 140.0f;
            Element menuEl = Crop(1, 114, 0, 140, 192);
            menuEl.dx = viewR - mw - 6.0f;
            menuEl.dy = 8.0f;
            menuEl.scale = mw / 140.0f;
            menuEl.drop = LAYER_BACKDROP | LAYER_BG2 | LAYER_BG3;
            menuEl.border = true;
            menuEl.borderRadius = 5.0f;
            sc.items.push_back(menuEl);

            if (shoesSeen_ && !shoesPix_.empty()) {
                const float gap = 4.5f;
                const float sw = mw * kShoesW / 140.0f;
                const float sh = sw * kShoesH / kShoesW;
                const float sx = viewR - sw - 6.0f;
                const float sy = 8.0f + mh + gap;
                shoesRect_[0] = sx;
                shoesRect_[1] = sy;
                shoesRect_[2] = sw;
                shoesRect_[3] = sh;
                Element shoesEl = Crop(2, 0, 0, kShoesW, kShoesH);
                shoesEl.dx = sx;
                shoesEl.dy = sy;
                shoesEl.scale = sw / kShoesW;
                shoesEl.border = true;
                shoesEl.borderColor = shoesOn_ ? 0xD9822B : 0x484C56;
                shoesEl.borderRadius = 4.0f;
                sc.items.push_back(shoesEl);
            } else {
                std::memset(shoesRect_, 0, sizeof(shoesRect_));
            }
        }
        return sc;
    }

    // 5. Yes/No / Save choice on touch screen while overworld runs
    if ((ProbeActive(probeChoice_, 4) || [&]() {
            for (int p : probeSave_) if (ProbeActive(p, 4)) return true;
            return false;
        }()) && wideView && screens[1].pixels && !AutoFocusState::Blank(screens[1].pixels)) {
        sc.name = "overworld";
        sc.items = { FullScreen(0) };
        sc.wide = worldWide;
        Element panel = Crop(1, 0, 0, 256, 192);
        const float scale = 0.56f;
        panel.dx = viewR - 256.0f * scale - 8.0f;
        panel.dy = 192.0f - 192.0f * scale - 8.0f;
        panel.scale = scale;
        panel.border = true;
        panel.borderRadius = 5.0f;
        sc.items.push_back(panel);
        return sc;
    }

    // 6. AutoFocus bottom fallback (e.g. Pokeathlon / Summary / Vs Recorder / non-probed touchscreen menus)
    if (focus_.Swapped()) {
        return only("bottom", 1);
    }

    // 7. Default Overworld / Widescreen 3D
    sc.name = FieldActive() ? "overworld" : "top";
    sc.items = { FullScreen(0) };
    sc.wide = worldWide && FieldActive();
    sc.softBars = cfg.wide3d && worldWide && !sc.wide;
    if (ProbeActive(probeLeaves_, 4)) sc.weatherRepeat = LAYER_BG2;
    return sc;
}

// -----------------------------------------------------------------------------
// Per-Frame Merged Scene Resolution & Composition
// -----------------------------------------------------------------------------

void DsFulldexMerge::UpdateTracking(const melonDS::NDS& nds, const ScreenImage screenImages[7],
                                    bool& fieldNow, bool& appBottomNow) {
    const uint32_t* topPx = screenImages[0].pixels;
    const uint32_t* botPx = screenImages[1].pixels;

    for (melonDS::u32 sec = 0; sec < rc_num_sections && sec < sectionStreak_.size(); sec++) {
        const unsigned last = rc_section_last_frame[sec];
        if (!last || last + 3 < rc_current_frame()) sectionStreak_[sec] = 0;
        else if (last == rc_current_frame()) sectionStreak_[sec]++;
    }
    if (SectionWithin("OVY_8", 0) && !SectionWithin("OVY_6", 0) && !SectionWithin("OVY_7", 0)) {
        battleSubmenuLast_ = rc_current_frame();
    }

    appBottomNow = false;
    for (const RcApp* app : focus_.bottomApps) {
        if (AppActive(app->name)) { appBottomNow = true; break; }
    }
    if (SectionActive("OVY_40")) appBottomNow = true;
    {
        bool athlon = false;
        for (const RcApp* app : focus_.athlonApps) {
            if (AppActive(app->name)) { athlon = true; break; }
        }
        if (focus_.AthlonBottom(athlon, topPx, botPx)) appBottomNow = true;
    }

    {
        const unsigned last = rc_probe_last_frame(probeFieldMap_);
        const unsigned now = rc_current_frame();
        fieldHeldByFade_ = last != 0 && last + 90 >= now && topPx && AutoFocusState::Blank(topPx) && !appBottomNow;
    }
    fieldNow = ((rc_probe_last_frame(probeFieldMap_) + 1 >= rc_current_frame()) &&
                rc_probe_last_frame(probeFieldMap_) != 0) || fieldHeldByFade_;

    if (topPx && botPx) {
        focus_.Update(topPx, botPx, fieldNow, appBottomNow);
    }

    const bool writing = SaveWriting();
    fieldHeldBySave_ = writing && FieldActive();
}

void DsFulldexMerge::ComposeMerged(uint32_t frame, melonDS::NDS& nds, const DsMergeConfig& cfg,
                                   ScreenImage screenImages[7], int topUnit,
                                   int outW, int outH, float viewWidth,
                                   std::vector<uint32_t>& outPixels) {
    const uint32_t* topPx = screenImages[0].pixels;
    const uint32_t* botPx = screenImages[1].pixels;

    bool fieldNow = false;
    bool appBottomNow = false;
    UpdateTracking(nds, screenImages, fieldNow, appBottomNow);
    const bool writing = SaveWriting();

    SmButtons::S().on = cfg.battleButtonsSunMoon;

    Scene picked = funcWatchOn_
        ? PickSceneBw2(frame, nds, cfg, viewWidth, screenImages)
        : PickSceneHgss(frame, nds, cfg, viewWidth, screenImages);

    if (funcWatchOn_) {
        bw1_.topFaded = bw1_.on && TopScreenFaded(nds, topUnit);
        bw1_.Adjust(picked, viewWidth, screenImages);
    }

    // Hold uniform non-black fades to view width
    if (!funcWatchOn_ && picked.items.size() == 1 && !picked.wide && picked.bgScreen < 0) {
        const Element& el = picked.items[0];
        if (el.screen >= 0 && el.sx == 0 && el.sy == 0 && el.sw == 256 && el.sh == 192 && screenImages[el.screen].pixels) {
            const uint32_t* px = screenImages[el.screen].pixels;
            const uint32_t c0 = px[0] & 0xFFFFFFu;
            bool uniform = (c0 != 0);
            for (int y = 0; y < 192 && uniform; y++) {
                for (int x : { 0, 1, 2, 3, 252, 253, 254, 255 }) {
                    if ((px[y * 256 + x] & 0xFFFFFFu) != c0) { uniform = false; break; }
                }
            }
            if (uniform) {
                picked.bgScreen = el.screen;
                picked.bgX = 0;
                picked.bgY = 0;
            }
        }
    }

    // Keep an application's layout while it fades out
    {
        static const char* const kAppScenes[] = {
            "bag", "summary", "phone", "pc-box", "map", "pokedex",
            "pokedex-cover", "pokedex-list", "pokedex-page", "mart", "naming"
        };
        const bool isApp = std::any_of(std::begin(kAppScenes), std::end(kAppScenes),
            [&](const char* n) { return std::strcmp(picked.name, n) == 0; }) ||
            (pt_.on && PtFuncs::AppScene(picked.name));
        const bool generic = std::strcmp(picked.name, "top") == 0 ||
                             std::strcmp(picked.name, "bottom") == 0 ||
                             std::strcmp(picked.name, "spread") == 0;
        if (isApp) {
            lastApp_ = picked;
            lastAppFrame_ = frame;
        } else if (generic && lastAppFrame_ != 0 && frame - lastAppFrame_ < 90 &&
                   !fieldNow && !appBottomNow && !(pt_.on && funcWatch_.Ran(pt_.field, 2))) {
            picked = lastApp_;
        } else if (!generic) {
            lastAppFrame_ = 0;
        }
    }

    // Hide X-menu strip on top screen in HG/SS while menu is open
    if (!funcWatchOn_ && screenImages[0].flags) {
        const uint8_t* tf = screenImages[0].flags;
        auto is2D = [&](int x, int y) {
            const uint8_t c = LayerClass(tf[y * 256 + x]);
            return c != LAYER_3D && c != LAYER_BACKDROP;
        };
        const bool strip = SectionActive("field") && !SectionActive("OVY_12") &&
            is2D(0, 152) && is2D(255, 152) && is2D(0, 189) && is2D(255, 189) &&
            LayerClass(tf[170 * 256 + 128]) == LAYER_OBJ &&
            LayerClass(tf[60 * 256 + 128]) == LAYER_3D &&
            LayerClass(tf[100 * 256 + 20]) == LAYER_3D;
        if (ProbeActive(probeStartMenu_) || appBottomNow) lastMenuishFrame_ = frame;
        if (ProbeActive(probeStartMenu_) && FieldActive()) menuReturn_ = 0;
        else if (strip && lastMenuishFrame_ != 0 && frame - lastMenuishFrame_ < 180) menuReturn_ = 30;
        else if (menuReturn_ > 0) menuReturn_--;
        const bool menuOpen = (ProbeActive(probeStartMenu_) && FieldActive()) || menuReturn_ > 0;
        rc_hide_layers[topUnit] = menuOpen ? 0x18u : 0u;
        rc_hide_layers[1 - topUnit] = 0u;
    } else {
        rc_hide_layers[0] = 0u;
        rc_hide_layers[1] = 0u;
    }

    // Scene transition hysteresis
    {
        auto menuScene = [&](const char* n) {
            static const char* const kNames[] = {
                "start-menu", "bottom", "bag", "summary", "phone", "pc-box", "map",
                "pokedex", "pokedex-cover", "pokedex-list", "pokedex-page", "mart", "naming"
            };
            return std::any_of(std::begin(kNames), std::end(kNames), [&](const char* m) { return std::strcmp(n, m) == 0; }) ||
                   (pt_.on && PtFuncs::AppScene(n));
        };
        if (writing && !shownName_.empty()) {
            pendingCount_ = 0;
        } else if (shownName_.empty() || shownName_ == picked.name ||
                   (std::strcmp(picked.name, "start-menu") == 0 && menuScene(shownName_.c_str())) ||
                   (std::strcmp(picked.name, "pokedex-cover") == 0 && shownName_.compare(0, 7, "pokedex") == 0) ||
                   (AutoFocusState::Blank(topPx) && AutoFocusState::Blank(botPx) &&
                    !SectionActive("OVY_12") && !SectionActive("OVY_8") &&
                    (menuScene(picked.name) || menuScene(shownName_.c_str())))) {
            scene_ = picked;
            shownName_ = picked.name;
            pendingCount_ = 0;
        } else {
            if (pendingName_ != picked.name) pendingCount_ = 0;
            pendingName_ = picked.name;
            const int need = (shownName_ == "bottom" && fieldNow) ? 1 :
                             (shownName_ == "battle-yesno" && pendingName_ == "battle") ? 2 :
                             (shownName_ == "battle-menu" && (pendingName_ == "top" || pendingName_ == "battle")) ? 40 :
                             ((shownName_ == "starter" || shownName_ == "intro") && pendingName_ == "top") ? 16 : 4;
            if (++pendingCount_ >= need) {
                scene_ = picked;
                shownName_ = picked.name;
                pendingCount_ = 0;
            } else if (pendingName_.compare(0, 6, "battle") != 0) {
                for (Element& el : scene_.items) el.holeCount = 0;
                scene_.items.erase(std::remove_if(scene_.items.begin(), scene_.items.end(),
                    [](const Element& el) { return el.wideOnly; }), scene_.items.end());
            }
        }
    }

    MergedPrepareEdgeWindows(scene_, screenImages);

    if (shoesSeen_ && !shoesPix_.empty() && std::strcmp(scene_.name, "start-menu") == 0) {
        if (shoesRowBuf_.size() != static_cast<size_t>(256 * kShoesH)) {
            shoesRowBuf_.assign(256 * kShoesH, 0);
        }
        for (int y = 0; y < kShoesH; y++) {
            std::memcpy(&shoesRowBuf_[static_cast<size_t>(y) * 256],
                        &shoesPix_[static_cast<size_t>(y) * kShoesW],
                        kShoesW * sizeof(uint32_t));
        }
        screenImages[2].pixels = shoesRowBuf_.data();
        screenImages[2].flags = nullptr;
    }

    if ((funcWatchOn_ || portableWatchOn_) && scene_.wide && MergedEdgesArePicture(scene_, screenImages)) {
        pictureFrame_ = frame ? frame : 1;
    }

    if (funcWatchOn_) {
        for (int s = 0; s < 2; s++) {
            const int extra = std::max(scene_.extraRows[s], 0);
            const int skip = scene_.redrawSkip[s];
            if ((extra <= 0 && skip < 0) || !screenImages[s].pixels) continue;
            std::vector<uint32_t>& px = tallPx_[s][frame & 1u];
            std::vector<uint8_t>& fl = tallFlags_[s][frame & 1u];
            px.assign(static_cast<size_t>(256) * (192 + extra), 0);
            fl.assign(static_cast<size_t>(256) * (192 + extra), 0);
            std::memcpy(px.data(), screenImages[s].pixels, 256 * 192 * 4);
            if (screenImages[s].flags) std::memcpy(fl.data(), screenImages[s].flags, 256 * 192);
            const int unitNum = (s == 0) ? topUnit : (1 - topUnit);
            if (skip >= 0) {
                int unscroll = 0;
                if (scene_.redrawUnscroll[s] >= 0) {
                    auto& r2d = static_cast<melonDS::GPU2D::SoftRenderer&>(nds.GPU.GetRenderer2D());
                    unscroll = r2d.LineScroll[unitNum][0][scene_.redrawUnscroll[s] & 3][1] & 511;
                    if (unscroll >= 256) unscroll -= 512;
                }
                againPx_.resize(static_cast<size_t>(256) * (192 + extra));
                againFlags_.resize(static_cast<size_t>(256) * (192 + extra));
                std::fill(againPx_.begin(), againPx_.end(), 0);
                std::fill(againFlags_.begin(), againFlags_.end(), 0);
                if (RenderScreenRows(nds, unitNum, 0, 192 + extra, againPx_.data(), againFlags_.data(), skip, unscroll)) {
                    const size_t n = againPx_.size();
                    if (spriteSeen_[s].size() != n) {
                        spriteSeen_[s].assign(n, 0);
                        spriteSeenFlags_[s].assign(n, 0);
                    }
                    for (size_t i = 0; i < n; i++) {
                        const long src = static_cast<long>(i) - static_cast<long>(unscroll) * 256L;
                        if (src >= 0 && src < 256L * 192L) {
                            const bool sprite = LayerClass(fl[src]) == LAYER_OBJ;
                            spriteSeenFlags_[s][i] = sprite ? fl[src] : 0;
                            spriteSeen_[s][i] = px[src];
                            if (!sprite) continue;
                            againPx_[i] = px[src];
                            againFlags_[i] = fl[src];
                        } else if (spriteSeenFlags_[s][i]) {
                            againPx_[i] = spriteSeen_[s][i];
                            againFlags_[i] = spriteSeenFlags_[s][i];
                        }
                    }
                    std::memcpy(px.data(), againPx_.data(), n * sizeof(uint32_t));
                    std::memcpy(fl.data(), againFlags_.data(), n);
                }
            } else if (!RenderBelowScreen(nds, unitNum, extra, px.data() + 256 * 192, fl.data() + 256 * 192)) {
                for (int r = 0; r < extra; r++) {
                    std::memcpy(px.data() + 256 * (192 + r), screenImages[s].pixels + 256 * 191, 256 * 4);
                }
            }
            screenImages[s].pixels = px.data();
            screenImages[s].flags = fl.data();
            screenImages[s].edge = nullptr;
            screenImages[s].edgeBlend = nullptr;
            screenImages[s].edgeFlat = nullptr;
        }
    }

    wideFrames_ = (melonDS::Wide.Owner == &nds.GPU.GPU3D) ? (wideFrames_ + 1) : 0;

    if (scene_.wide && pictureFrame_ != 0 && frame - pictureFrame_ < 10) {
        scene_.narrow = true;
        scene_.softBars = false;
    }

    WideImage wideImg;
    BuildWideImageFromGpu(wideImg, nds, topUnit, wideFrames_);
    WideImage battleImg;
    const WideImage* useWide = wideImg.pixels ? &wideImg : nullptr;
    if (cfg.wide3d && cfg.battleWide && std::strcmp(scene_.name, "battle") == 0 && viewWidth > 256.5f) {
        const int extend = std::max(0, static_cast<int>(std::ceil((viewWidth - 256.0f) * 0.5f)));
        if (battleWide_.Build(nds, screenImages[0], extend, useWide, viewWidth, battleImg, topUnit)) {
            useWide = &battleImg;
            scene_.wide = true;
        } else {
            scene_.edgeFill = true;
            scene_.wide = false;
            int y0 = -1, y1 = -1;
            if (screenImages[0].pixels && WideBoxFind(screenImages[0], y0, y1)) {
                scene_.wideBox[0] = y0;
                scene_.wideBox[1] = y1;
            }
        }
    } else {
        battleWide_.Reset();
    }

    if (scene_.wide && !scene_.narrow &&
        (!useWide || (!useWide->placed && !FieldActive() && !HasClean3DAtEdges(screenImages[0])))) {
        scene_.wide = false;
        scene_.softBars = cfg.wide3d && viewWidth > 256.5f && !scene_.edgeFill;
    }

    MergedCompose(scene_, screenImages, outW, outH, outPixels, false, scene_.wide ? useWide : nullptr);
}

void DsFulldexMerge::ComposeDualTop(uint32_t frame, melonDS::NDS& nds, const DsMergeConfig& cfg,
                                    ScreenImage screenImages[7], int topUnit,
                                    int outW, int topH, float viewWidth,
                                    std::vector<uint32_t>& outPixels) {
    bool fieldNow = false;
    bool appBottomNow = false;
    UpdateTracking(nds, screenImages, fieldNow, appBottomNow);

    wideFrames_ = (melonDS::Wide.Owner == &nds.GPU.GPU3D) ? (wideFrames_ + 1) : 0;

    const bool battle = DetectBattle();
    const bool evo = !battle && ProbeActive(probeEvolution_, 6);
    if (!battle) {
        battleWide_.Reset();
    }

    Scene topScene;
    topScene.name = battle ? "battle" : (FieldActive() ? "overworld" : "top");
    topScene.items = { FullScreen(0) };
    topScene.smartEdges = true;
    topScene.wide = false;
    topScene.edgeFill = false;
    topScene.softBars = false;
    if (pt_.on && pt_.Weather(funcWatch_, 4)) {
        topScene.weatherObj = true;
    } else if (funcWatchOn_ && !pt_.on && WeatherParticles()) {
        topScene.weatherObj = true;
    } else if (portableWatchOn_ && screenImages[0].flags && MergedParticleWeather(screenImages[0])) {
        topScene.weatherObj = true;
    }
    if (ProbeActive(probeLeaves_, 4)) {
        topScene.weatherRepeat = LAYER_BG2 | LAYER_BG3;
    }

    WideImage wideImg;
    BuildWideImageFromGpu(wideImg, nds, topUnit, wideFrames_);
    WideImage battleImg;
    const WideImage* useWide = wideImg.pixels ? &wideImg : nullptr;

    MergedPrepareEdgeWindows(topScene, screenImages);

    if (cfg.wide3d && viewWidth > 256.5f) {
        if (battle) {
            if (cfg.battleWide) {
                const int extend = std::max(0, static_cast<int>(std::ceil((viewWidth - 256.0f) * 0.5f)));
                if (battleWide_.Build(nds, screenImages[0], extend, useWide, viewWidth, battleImg, topUnit)) {
                    useWide = &battleImg;
                    topScene.wide = true;
                }
            }
            if (!topScene.wide) {
                topScene.edgeFill = true;
                int y0 = -1, y1 = -1;
                if (screenImages[0].pixels && WideBoxFind(screenImages[0], y0, y1)) {
                    topScene.wideBox[0] = y0;
                    topScene.wideBox[1] = y1;
                }
            }
        } else if (evo) {
            topScene.edgeFill = true;
            int y0 = -1, y1 = -1;
            if (screenImages[0].pixels && WideBoxFind(screenImages[0], y0, y1)) {
                topScene.wideBox[0] = y0;
                topScene.wideBox[1] = y1;
            }
        } else if ((funcWatchOn_ || portableWatchOn_) && useWide) {
            if (FieldActive() || HasClean3DAtEdges(screenImages[0])) {
                if (MergedEdgesArePicture(topScene, screenImages)) {
                    pictureFrame_ = frame ? frame : 1;
                }
                const bool pictureCutIn = (pictureFrame_ != 0 && frame - pictureFrame_ < 10);
                topScene.wide = true;
                topScene.narrow = pictureCutIn;
            }
        }

        if (!topScene.wide && !topScene.edgeFill) {
            topScene.softBars = true;
        }
    }

    scene_ = topScene;
    MergedCompose(topScene, screenImages, outW, topH, outPixels, false, topScene.wide ? useWide : nullptr);
}

} // namespace denpocket
