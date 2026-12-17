#pragma once

#include "libretro.h"

namespace denpocket {

#ifdef __ANDROID__
#define DENPOCKET_DEFAULT_SCALE "2"
#else
#define DENPOCKET_DEFAULT_SCALE "3"
#endif

inline const struct retro_core_option_v2_category kOptionCategories[] = {
    { "system", "System & Performance", "Shared hardware, JIT, and screen detection settings." },
    { "nds", "Nintendo DS (FullDex + melonDS)", "Nintendo DS dual-screen, merged 2-in-1 widescreen, and gameplay options." },
    { "gba", "Game Boy & GBA (mGBA + GBA-DS)", "Game Boy, Game Boy Color, and Game Boy Advance video, dual-screen, and audio options." },
    { "n3ds", "Nintendo 3DS (Azahar)", "Nintendo 3DS hardware rendering, resolution, layout, and shader options." },
    { nullptr, nullptr, nullptr },
};

inline const struct retro_core_option_v2_definition kOptionDefs[] = {
    // Shared host capabilities set by EmuDEN
    {
        "denpocket_host_displays",
        "Host Displays (Internal)",
        "Host Displays",
        "Internal option set by EmuDEN indicating connected display count (1 or 2).",
        nullptr,
        "system",
        { { "1", "1" }, { "2", "2" }, { nullptr, nullptr } },
        "1"
    },
    {
        "denpocket_host_theme",
        "Host Theme (Internal)",
        "Host Theme",
        "Internal option set by EmuDEN indicating UI accent theme.",
        nullptr,
        "system",
        {
            { "", "Default" },
            { "Dark", "Dark" },
            { "Light", "Light" },
            { "Green", "Green" },
            { "Magenta", "Magenta" },
            { "Amber", "Amber" },
            { "High contrast", "High Contrast" },
            { "High contrast dark", "High Contrast Dark" },
            { nullptr, nullptr }
        },
        ""
    },

    // Nintendo DS (FullDex + melonDS)
    {
        "denpocket_nds_screen_mode",
        "DS Screen Mode",
        "Screen Mode",
        "Auto uses dual-screen VIDEO_VIEWS on dual-display hardware and FullDex 2-into-1 merged widescreen on single displays.",
        nullptr,
        "nds",
        {
            { "auto", "Auto (Dual on 2-Screen / FullDex Merge on 1-Screen)" },
            { "single_wide", "Single Screen (FullDex 2-into-1 Merged Widescreen)" },
            { "dual_top_bottom", "Dual Screen (Top / Bottom Stacked)" },
            { "dual_side_by_side", "Dual Screen (Side by Side)" },
            { nullptr, nullptr }
        },
        "auto"
    },
    {
        "denpocket_3ds_widescreen",
        "3DS Widescreen (FullDex)",
        "3DS Widescreen",
        "Render supported 3DS Pokémon titles in true 16:9 widescreen with unstretched 2D HUD in FullDex single-screen mode.",
        nullptr,
        "n3ds",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_3ds_battle_zoom",
        "3DS Battle Zoom (FullDex)",
        "3DS Battle Zoom",
        "Pull the 3D battle camera back in FullDex single-screen mode.",
        nullptr,
        "n3ds",
        {
            { "off", "Off" },
            { "1.25x", "1.25x" },
            { "1.5x", "1.5x" },
            { nullptr, nullptr }
        },
        "off"
    },
    {
        "denpocket_nds_3d_scale",
        "DS 3D Internal Scale",
        "3D Scale",
        "3D geometry/rasterizer internal resolution multiplier.",
        nullptr,
        "nds",
        { { "1", "1x (256x192)" }, { "2", "2x (512x384)" }, { "3", "3x (768x576)" }, { "4", "4x (1024x768)" }, { nullptr, nullptr } },
        DENPOCKET_DEFAULT_SCALE
    },
    {
        "denpocket_nds_jit",
        "DS CPU JIT Recompiler",
        "JIT Recompiler",
        "Enable ARMJIT recompiler for full-speed Nintendo DS emulation.",
        nullptr,
        "nds",
        { { "enabled", "Enabled" }, { "disabled", "Disabled (Interpreter)" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_nds_widescreen",
        "DS 3D Widescreen",
        "3D Widescreen",
        "Expand the 3D overworld/battle camera horizontally in FullDex merged single-screen mode.",
        nullptr,
        "nds",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_nds_battle_buttons",
        "DS Battle Button Style",
        "Battle Buttons",
        "Style of battle command buttons drawn in FullDex merged single-screen mode.",
        nullptr,
        "nds",
        { { "classic", "Classic DS" }, { "sun_moon", "Sun / Moon Panel" }, { nullptr, nullptr } },
        "classic"
    },
    {
        "denpocket_nds_repel_prompt",
        "DS Repel Refill Prompt",
        "Repel Prompt",
        "Prompt when a Repel wears off in supported Pokémon DS games (runs at 12 Hz).",
        nullptr,
        "nds",
        { { "disabled", "Disabled" }, { "enabled", "Enabled" }, { nullptr, nullptr } },
        "disabled"
    },
    {
        "denpocket_nds_touch_cursor",
        "DS Right-Stick Touch Cursor",
        "Touch Cursor",
        "Move touch cursor with the right analog stick and tap with R2/L2 in merged mode.",
        nullptr,
        "nds",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_nds_zoom",
        "DS Overworld Look-Around Zoom",
        "Overworld Zoom",
        "Control overworld camera zoom level for supported Pokémon DS titles.",
        nullptr,
        "nds",
        { { "100", "Default (1.0x)" }, { "115", "Close (1.15x)" }, { "85", "Wide (0.85x)" }, { nullptr, nullptr } },
        "100"
    },

    // Game Boy / Color / Advance (mGBA + GBA-DS)
    {
        "denpocket_gba_second_screen",
        "GBA Second Screen HUD",
        "Second Screen",
        "Auto enables GBA-DS second screen on dual-display devices for supported GBA games, and uses clean single-screen otherwise.",
        nullptr,
        "gba",
        { { "auto", "Auto (Second Screen on Dual-Display)" }, { "off", "Off" }, { "on", "Always On" }, { nullptr, nullptr } },
        "auto"
    },
    {
        "denpocket_3ds_widescreen",
        "3DS Widescreen (FullDex)",
        "3DS Widescreen",
        "Render supported 3DS Pokémon titles in true 16:9 widescreen with unstretched 2D HUD in FullDex single-screen mode.",
        nullptr,
        "n3ds",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_3ds_battle_zoom",
        "3DS Battle Zoom (FullDex)",
        "3DS Battle Zoom",
        "Pull the 3D battle camera back in FullDex single-screen mode.",
        nullptr,
        "n3ds",
        {
            { "off", "Off" },
            { "1.25x", "1.25x" },
            { "1.5x", "1.5x" },
            { nullptr, nullptr }
        },
        "off"
    },
    {
        "denpocket_gba_color_correction",
        "GBA LCD Color Correction",
        "Color Correction",
        "Simulate the original handheld LCD gamma and color gamut.",
        nullptr,
        "gba",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_gba_audio_filter",
        "GBA Audio Low-Pass Filter",
        "Audio Filter",
        "Apply gentle low-pass smoothing to handheld PCM/PSG audio.",
        nullptr,
        "gba",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_gba_widescreen",
        "GBA Widescreen (Gen 3)",
        "GBA Widescreen",
        "Enable widescreen 16:9 viewport support where supported.",
        nullptr,
        "gba",
        { { "auto", "Auto" }, { "off", "Off" }, { "on", "On" }, { nullptr, nullptr } },
        "auto"
    },
    {
        "denpocket_3ds_widescreen",
        "3DS Widescreen (FullDex)",
        "3DS Widescreen",
        "Render supported 3DS Pokémon titles in true 16:9 widescreen with unstretched 2D HUD in FullDex single-screen mode.",
        nullptr,
        "n3ds",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_3ds_battle_zoom",
        "3DS Battle Zoom (FullDex)",
        "3DS Battle Zoom",
        "Pull the 3D battle camera back in FullDex single-screen mode.",
        nullptr,
        "n3ds",
        {
            { "off", "Off" },
            { "1.25x", "1.25x" },
            { "1.5x", "1.5x" },
            { nullptr, nullptr }
        },
        "off"
    },

    // Nintendo 3DS (Azahar)
    {
        "denpocket_3ds_graphics_api",
        "3DS Graphics API",
        "Graphics API",
        "Hardware rendering backend for Nintendo 3DS.",
        nullptr,
        "n3ds",
        {
            { "Auto", "Auto (Prefer Vulkan/OpenGL)" },
            { "Vulkan", "Vulkan" },
            { "OpenGL", "OpenGL / GLES" },
            { "Software", "Software" },
            { nullptr, nullptr }
        },
        "Auto"
    },
    {
        "denpocket_3ds_resolution_factor",
        "3DS Internal Resolution",
        "Internal Resolution",
        "Render the 3DS screens at higher resolution for sharp graphics.",
        nullptr,
        "n3ds",
        {
            { "1", "1x (Native 400x240)" },
            { "2", "2x (800x480)" },
            { "3", "3x (1200x720)" },
            { "4", "4x (1600x960)" },
            { "5", "5x (2000x1200)" },
            { "6", "6x (2400x1440)" },
            { nullptr, nullptr }
        },
        DENPOCKET_DEFAULT_SCALE
    },
    {
        "denpocket_3ds_layout_option",
        "3DS Screen Layout",
        "Screen Layout",
        "Auto uses dual-screen VIDEO_VIEWS on 2-screen devices and FullDex one-screen merge for supported 3DS Pokémon games on 1-screen devices.",
        nullptr,
        "n3ds",
        {
            { "auto", "Auto (Dual on 2-Screen / FullDex Merge on 1-Screen)" },
            { "fulldex_single", "FullDex One-Screen Merge" },
            { "default", "Default Top-Bottom" },
            { "single_screen", "Single Screen Only" },
            { "large_screen", "Large Screen, Small Screen" },
            { "side_by_side", "Side by Side" },
            { nullptr, nullptr }
        },
        "auto"
    },
    {
        "denpocket_3ds_widescreen",
        "3DS Widescreen (FullDex)",
        "3DS Widescreen",
        "Render supported 3DS Pokémon titles in true 16:9 widescreen with unstretched 2D HUD in FullDex single-screen mode.",
        nullptr,
        "n3ds",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },
    {
        "denpocket_3ds_battle_zoom",
        "3DS Battle Zoom (FullDex)",
        "3DS Battle Zoom",
        "Pull the 3D battle camera back in FullDex single-screen mode.",
        nullptr,
        "n3ds",
        {
            { "off", "Off" },
            { "1.25x", "1.25x" },
            { "1.5x", "1.5x" },
            { nullptr, nullptr }
        },
        "off"
    },
    {
        "denpocket_3ds_swap_screen",
        "3DS Prominent Screen",
        "Prominent Screen",
        "Choose which screen is emphasized in single/large layouts.",
        nullptr,
        "n3ds",
        { { "Top", "Top Screen" }, { "Bottom", "Bottom Screen" }, { nullptr, nullptr } },
        "Top"
    },
    {
        "denpocket_3ds_shaders_accurate_mul",
        "3DS Accurate Shader Multiplication",
        "Accurate Multiplication",
        "Keep Disabled for maximum full speed on mobile GPUs.",
        nullptr,
        "n3ds",
        { { "disabled", "Disabled" }, { "enabled", "Enabled" }, { nullptr, nullptr } },
        "disabled"
    },
    {
        "denpocket_3ds_texture_filter",
        "3DS Texture Filter",
        "Texture Filter",
        "Post-process filter applied to 3DS game textures.",
        nullptr,
        "n3ds",
        {
            { "none", "None" },
            { "Anime4K Ultrafast", "Anime4K Ultrafast" },
            { "Bicubic", "Bicubic" },
            { "ScaleForce", "ScaleForce" },
            { "xBRZ", "xBRZ" },
            { "MMPX", "MMPX" },
            { nullptr, nullptr }
        },
        "none"
    },
    {
        "denpocket_3ds_is_new_3ds",
        "3DS System Model",
        "System Model",
        "New 3DS provides faster CPU clock for supported 3DS titles.",
        nullptr,
        "n3ds",
        { { "New 3DS", "New 3DS" }, { "Old 3DS", "Original 3DS" }, { nullptr, nullptr } },
        "New 3DS"
    },
    {
        "denpocket_3ds_render_3d",
        "3DS Stereoscopic 3D",
        "Stereo 3D Mode",
        "Off renders only the left eye for best speed.",
        nullptr,
        "n3ds",
        {
            { "off", "Off (2D)" },
            { "side-by-side", "Side by Side" },
            { "side-by-side-full", "Side by Side (Full)" },
            { "anaglyph", "Anaglyph" },
            { "interlaced", "Interlaced" },
            { nullptr, nullptr }
        },
        "off"
    },
    {
        "denpocket_3ds_factor_3d",
        "3DS Stereo Depth",
        "Stereo 3D Depth",
        "3D intensity when stereoscopic 3D is active.",
        nullptr,
        "n3ds",
        {
            { "0", "0%" }, { "25", "25%" }, { "50", "50%" }, { "75", "75%" }, { "100", "100%" },
            { nullptr, nullptr }
        },
        "0"
    },
    {
        "denpocket_3ds_precompile_shaders",
        "Precompile Shaders on Launch",
        "Precompile Shaders",
        "Precompile cached and game shaders before gameplay starts to reduce Vulkan stutter.",
        nullptr,
        "n3ds",
        { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { nullptr, nullptr } },
        "enabled"
    },

    { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, { { nullptr, nullptr } }, nullptr }
};

} // namespace denpocket
