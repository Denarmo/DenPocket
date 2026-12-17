# AGENTS

DenPocket — unified BIOS-free handheld libretro core fusing:
- Nintendo DS / DSi: FullDex (`../fulldex`, melonDS ARMJIT + FullDex 2-into-1 merge + FreeBIOS)
- Game Boy / Color / Advance: mGBA + GBA-DS (`../gba-ds`, 11 mGBA performance patches + Gen 3 dual-screen/widescreen + FreeBIOS HLE)
- Nintendo 3DS: Azahar (`../emuden-azahar`, GPU HW-accelerated Vulkan/GLES3/OpenGL + dual-screen SET_VIDEO_VIEWS + FreeBIOS)

## Rules
- Never include console BIOS, keys, firmware, or commercial ROMs/saves/shaders in this repository.
- Keep LF line endings across all text files.
- All three sibling source checkouts (`../fulldex`, `../gba-ds`, `../emuden-azahar`) must remain on clean `emuden` / release branches.
- Build and test locally on Windows (`clang-cl` / Ninja inside VS 2022 `vcvars64.bat`) and Android (NDK r29 `arm64-v8a`, `android-24`, `c++_static`). Never trigger GitHub Actions.
