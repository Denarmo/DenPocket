#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "NDS.h"
#include "GPU2D_Soft.h"
#include "GPU3D_Soft.h"
#include "GPU3D_Wide.h"

#include "battlewide.h"
#include "belowscreen.h"
#include "bw1.h"
#include "bw2map.h"
#include "exclusives.h"
#include "funcwatch.h"
#include "gamecode.h"
#include "gen5strip.h"
#include "layout.h"
#include "merged.h"
#include "ndsoverlays.h"
#include "platinum.h"
#include "recomp_api.h"
#include "recomp_rt.h"
#include "sm_buttons.h"
#ifndef STBTT_STATIC
#define STBTT_STATIC
#endif
#include "stb_truetype.h"
#include "sm_buttons_art.h"

namespace denpocket {

struct DsMergeConfig {
    bool jit = true;
    bool wide3d = true;
    bool wideMap = true;
    bool battleWide = true;
    bool battleButtonsSunMoon = false;
    bool singleWide = false;
    bool dualScreen = false;
    bool touchCursor = true;
    bool zoom = false;
};

struct DsMergeInput {
    // 12-bit DS key mask before merge synthesizers (A=0, B=1, Sel=2, Start=3, R=4, L=5, U=6, D=7, Rbtn=8, Lbtn=9, X=10, Y=11)
    uint32_t dsKeys = 0;
    bool touching = false;
    int touchX = 0;
    int touchY = 0;
    bool paused = false;
};

class DsFulldexMerge {
public:
    DsFulldexMerge() = default;
    ~DsFulldexMerge() { Reset(); }

    void Init(melonDS::NDS& nds, const std::vector<uint8_t>& rom, const std::string& gameCode,
              const std::string& romPath, bool romHack, const DsMergeConfig& cfg);
    void Reset();
    void AdvanceFrame();

    bool IsRomHack() const { return romHack_; }
    bool FuncWatchOn() const { return funcWatchOn_; }
    bool PortableWatchOn() const { return portableWatchOn_; }
    bool IsPt() const { return pt_.on; }
    bool IsFulldexSupported() const { return funcWatchOn_ || portableWatchOn_ || pt_.on; }
    bool DetectBattle() const;
    bool FieldActive() const;

    // Must run BEFORE nds->RunFrame() each frame: updates section streaks, applies controller->touch
    // synthesizers in merged single-screen mode, and mutates dsKeys/touching/touchX/touchY.
    void PreFrameInput(uint32_t frame, melonDS::NDS& nds, const DsMergeConfig& cfg,
                       bool mergedActive, uint32_t& dsKeys, bool& touching, int& touchX, int& touchY);

    // Must run AFTER nds->RunFrame() each frame when in merged single-screen mode:
    // chooses Scene via pickScene / pickSceneBw2, sets rc_hide_layers, runs PrepareEdgeWindows / belowscreen,
    // and fills `outPixels` (XRGB8888, outW x outH).
    void ComposeMerged(uint32_t frame, melonDS::NDS& nds, const DsMergeConfig& cfg,
                       ScreenImage screenImages[7], int topUnit,
                       int outW, int outH, float viewWidth,
                       std::vector<uint32_t>& outPixels);

    // Composes the top display for dual-screen handhelds with full 16:9 3D and glitch-free 16:9 2D side extension.
    void ComposeDualTop(uint32_t frame, melonDS::NDS& nds, const DsMergeConfig& cfg,
                        ScreenImage screenImages[7], int topUnit,
                        int outW, int topH, float viewWidth,
                        std::vector<uint32_t>& outPixels);

    const Scene& LastScene() const { return scene_; }

private:
    struct Bw2Funcs {
        int field = -1, fieldMenu = -1, bag = -1, battle = -1;
        int battleCommand = -1, battleMove = -1, party = -1, trainerCard = -1, townMap = -1;
        int options = -1, summary = -1, dexList = -1, dexEntry = -1;
        int dexOpen = -1, dexApp = -1;
        int box = -1, startContinue = -1, confirmDialog = -1, startMain = -1, intro = -1, nameEntry = -1;
        int battleList = -1, battleBag = -1, battleChoice = -1, battleYesNo = -1, battleYesNoPoll = -1;
        int setupSingle = -1, setupDouble = -1, setupTriple = -1, setupRotation = -1;
        std::vector<int> setupOther;
        int save = -1, saveWrite = -1;
        std::vector<int> levelUpWin;
        int battleTarget = -1, evolution = -1;
        int ballBarCreate = -1, ballBarTask = -1, ballBarDelete = -1;
        std::vector<int> weatherObj;
    };

    bool ProbeActive(int probe, unsigned maxFrames = 3) const;
    bool SaveWriting() const;
    bool AppRunning(const char* name) const;
    bool AppActive(const char* name) const;
    bool SectionWithin(const char* name, unsigned frames) const;
    bool SectionActive(const char* name) const { return SectionWithin(name, 3); }
    int TopUnitOf(const melonDS::NDS& nds) const;
    bool TopScreenFaded(const melonDS::NDS& nds, int topUnit) const;
    bool WeatherParticles() const;

    void UpdateTracking(const melonDS::NDS& nds, const ScreenImage screenImages[7],
                        bool& fieldNow, bool& appBottomNow);
    Scene PickSceneBw2(uint32_t frame, const melonDS::NDS& nds, const DsMergeConfig& cfg,
                       float viewWidth, const ScreenImage* screens);
    Scene PickSceneHgss(uint32_t frame, const melonDS::NDS& nds, const DsMergeConfig& cfg,
                        float viewWidth, const ScreenImage* screens);
    Scene Gen4BattleInput(uint32_t frame, const DsMergeConfig& cfg,
                          float viewWidth, const ScreenImage* screens);

    // State
    std::string gameCode_;
    bool romHack_ = false;
    bool funcWatchOn_ = false;
    bool portableWatchOn_ = false;
    FuncWatch funcWatch_;
    Bw2Funcs bw2_;
    Bw1Layouts bw1_;
    PtFuncs pt_;
    struct AutoFocusState {
        int mode = 0;
        bool wantBottom = false;
        bool manualFlip = false;
        int pending = 0;
        std::vector<const RcApp*> bottomApps;
        std::vector<const RcApp*> athlonApps;
        std::vector<const RcApp*> touchOnlyApps;

        void Init();
        static bool TopTextBox(const uint32_t* top);
        bool AthlonBottom(bool active, const uint32_t* top, const uint32_t* bot) const;
        static bool Blank(const uint32_t* fb);
        void Update(const uint32_t* top, const uint32_t* bot, bool fieldNow, bool appBottom);
        bool Swapped() const;
    };

    Bw2Map bw2map_;
    VersionExclusives exclusives_;
    BattleWide battleWide_;
    AutoFocusState focus_;

    // HG/SS portable probes
    int probeStartMenu_ = -1;
    int probeStartMenuWait_ = -1;
    int probeBattleInput_ = -1;
    int probeSave_[6] = { -1, -1, -1, -1, -1, -1 };
    int probeChoice_ = -1;
    int probeMart_ = -1;
    int probeTouch_[6] = { -1, -1, -1, -1, -1, -1 };
    int probeFieldMap_ = -1;
    int probeEvolution_ = -1;
    int probeLeaves_ = -1;
    int probeSaveWrite_[2] = { -1, -1 };

    struct AppProbe {
        const char* name = nullptr;
        int probe = -1;
    };
    std::vector<AppProbe> appProbes_;
    std::vector<AppProbe> appMainProbes_;
    std::vector<int> appOwnSection_;
    std::vector<unsigned> sectionStreak_;
    std::vector<int> bottomAppIdx_;
    std::vector<int> touchOnlyAppIdx_;
    std::vector<int> athlonAppIdx_;

    std::vector<int> touchOnlyFuncs_;
    std::vector<int> touchLargeFuncs_;
    int contestDressFunc_ = -1;
    int musicalDressFunc_ = -1;

    // Frame-to-frame layout/merge state
    bool fieldHeldBySave_ = false;
    bool fieldHeldByFade_ = false;
    unsigned battleSubmenuLast_ = 0;
    int menuReturn_ = 0;
    uint32_t lastMenuishFrame_ = 0;
    int battleUnknown_ = 0;
    uint32_t battleStripUntil_ = 0;
    int battleSel_ = 0;
    bool battleFightOnly_ = false;
    bool battleMega_ = false;

    Scene scene_;
    Scene lastKnownBw2_;
    uint32_t lastKnownBw2Frame_ = 0;
    Scene lastApp_;
    uint32_t lastAppFrame_ = 0;
    std::string shownName_;
    std::string pendingName_;
    int pendingCount_ = 0;
    uint32_t pictureFrame_ = 0;

    Element bw2BoxesTop_ = {};
    std::vector<Element> bw2Boxes_;
    uint32_t bw2BoxesFrame_ = 0;
    int bw2ChoiceMissing_ = 0;

    // HG/SS Pokedex cover & page persistence across transitions
    uint32_t dexCover_[2][256 * 192] = {};
    bool dexCoverKept_ = false;
    uint32_t dexPages_[2][256 * 192] = {};
    bool dexPagesKept_ = false;

    // HG/SS Running Shoes toggle & capture state
    static constexpr int kShoesX = 182, kShoesY = 89, kShoesW = 74, kShoesH = 42;
    std::vector<uint32_t> shoesPix_;
    std::vector<uint32_t> shoesRowBuf_; // 256-stride scratch so MergedCompose samples safely without OOB
    bool shoesSeen_ = false;
    bool shoesOn_ = false;
    int shoesStep_ = 0;
    uint32_t shoesStepAt_ = 0;
    float shoesRect_[4] = {};

    // Merged battle controller->touch synthesizers
    uint32_t prevSmKeys_ = 0;
    bool smWasShown_ = false;
    int smTouch_ = 0, smX_ = 0, smY_ = 0;

    std::string stripKind_;
    uint32_t prevStripKeys_ = 0;
    int stripTouch_ = 0, stripTouchX_ = 0, stripTouchY_ = 0;
    int lastMove_ = 0;
    uint32_t lastStripFrame_ = 0;
    int megaRow_ = 0;

    uint32_t prevShoesKeys_ = 0;
    uint32_t lastWideSerial_ = 0;
    uint32_t wideFrames_ = 0;

    // Persistent scratch buffers (avoids per-frame heap allocs inside RenderScreenRows)
    std::vector<uint32_t> tallPx_[2][2];
    std::vector<uint8_t> tallFlags_[2][2];
    std::vector<uint32_t> againPx_;
    std::vector<uint8_t> againFlags_;
    std::vector<uint32_t> spriteSeen_[2];
    std::vector<uint8_t> spriteSeenFlags_[2];
};

} // namespace denpocket
