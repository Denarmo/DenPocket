#pragma once

#include <memory>
#include <string>
#include <vector>

#include "denpocket_runner.h"
#include "ds_fulldex_merge.h"

#include "companion_data.h"
#include "companion_guides.h"
#include "companion_rom.h"
#include "ds_zoom.h"
#include "emuden_ui.h"
#include "fulldex_nav.h"
#include "game_music.h"
#include "hm_anywhere.h"
#include "pokedaisy_actions.h"

namespace melonDS {
class NDS;
}

namespace denpocket {

class DsUnifiedRunner final : public DenPocketRunner {
public:
    DsUnifiedRunner() = default;
    ~DsUnifiedRunner() override { Unload(); }

    bool Load(const struct retro_game_info* info) override;
    void Unload() override;
    void RunFrame() override;
    void Reset() override;
    void ApplyOptions() override;
    void GetAvInfo(struct retro_system_av_info* info) override;

    size_t SerializeSize() override;
    bool Serialize(void* data, size_t size) override;
    bool Unserialize(const void* data, size_t size) override;
    void* GetMemoryData(unsigned id) override;
    size_t GetMemorySize(unsigned id) override;
    unsigned GetRegion() override;
    void CheatReset() override;
    void CheatSet(unsigned index, bool enabled, const char* code) override;

    void OnSaveDirty(const uint8_t* data, uint32_t len);

private:
    struct OptionsSnapshot {
        std::string screenMode = "auto";
        int scale3d = 2;
        bool jit = true;
        bool widescreen = true;
        bool sunMoonButtons = false;
        bool repelPrompt = false;
        bool touchCursor = true;
        bool zoom = false;
        bool dualHost = false;
        std::string themeKey;
    };

    enum class DsLayoutMode {
        DualViews,
        MergedFulldex,
        StackedStandard,
        SideBySide,
    };

    OptionsSnapshot ReadOptions() const;
    DsLayoutMode ResolveLayoutMode(const OptionsSnapshot& opt) const;
    void ComputeDimensions(const OptionsSnapshot& opt, DsLayoutMode mode,
                           int& outW, int& outH, float& outAspect) const;
    void RefreshCompanion(const OptionsSnapshot& opt);
    void ActivateNavApp(int sel, const OptionsSnapshot& opt, bool dualActive);
    void SyncCheatsToCore();

    struct CheatEntry {
        bool enabled = false;
        std::vector<uint32_t> words;
    };
    std::vector<CheatEntry> cheats_;

    std::unique_ptr<melonDS::NDS> nds_;
    std::vector<uint8_t> rom_;
    std::vector<uint8_t> sram_;
    std::vector<uint8_t> sramInitialSnapshot_;
    bool sramSeeded_ = false;
    std::string romPath_;
    std::string gameCode_;
    int romRev_ = 0;
    bool loaded_ = false;
    bool romHack_ = false;

    DsFulldexMerge merge_;
    DsMergeConfig mergeCfg_{};
    OptionsSnapshot opt_{};

    Companion::Profile profile_{};
    Companion::Metadata meta_{};
    std::vector<Companion::GuideEntry> dsGuides_;
    std::unique_ptr<PokeDsActions> actions_;
    GameMusic gameMusic_;
    HmAnywhere hmAnywhere_;

    Canvas overlayCanvas_;
    FdNav::State nav_;
    EmuDenUi::CompanionData companionData_;
    EmuDenUi::CompanionView companionView_;
    EmuDenUi::Toast toast_;
    std::vector<EmuDenUi::HudMon> hudParty_;
    bool inBattlePrev_ = false;
    bool wasRepelActive_ = false;
    bool dualShowCompanion_ = false;
    bool viewsSent_ = false;
    int lastReportedW_ = 0;
    int lastReportedH_ = 0;
    float lastReportedAspect_ = 0.0f;

    DsZoom zoom_;
    std::vector<uint32_t> outPixels_;
    std::vector<uint32_t> topBuf_;

    uint32_t frame_ = 0;
    uint32_t prevPadBits_ = 0;
    bool prevPointerDown_ = false;
    float touchCursorX_ = 128.0f;
    float touchCursorY_ = 96.0f;
    int cursorShownUntil_ = 0;
};

} // namespace denpocket
