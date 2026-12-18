cmake_minimum_required(VERSION 3.22)
cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded" CACHE STRING "" FORCE)
project(denpocket_libretro LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(WIN32 AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_definitions(BOOST_MPL_CFG_NO_ADL_BARRIER_NAMESPACE)
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)

get_filename_component(GITHUB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(FULLDEX_ROOT "${GITHUB_ROOT}/fulldex")
set(GBADS_ROOT   "${GITHUB_ROOT}/gba-ds")
set(AZAHAR_ROOT  "${GITHUB_ROOT}/emuden-azahar")
set(MGBA_ROOT    "${CMAKE_CURRENT_SOURCE_DIR}/build-deps/mgba")
set(FULLDEX_GEN  "${CMAKE_CURRENT_BINARY_DIR}/gen")

if(NOT EXISTS "${MGBA_ROOT}/include/mgba/internal/gba/video.h")
    message(FATAL_ERROR "Patched mGBA not found at ${MGBA_ROOT}. Run: python tools/prepare_mgba.py")
endif()

# Generate FullDex portable watch/symbol tables at configure time (zero ROM data)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${FULLDEX_ROOT}/tools/gen_portable_tables.py"
            --deps "${FULLDEX_ROOT}/build-deps"
            --out "${FULLDEX_GEN}"
    RESULT_VARIABLE _gen_rc
)
if(NOT _gen_rc EQUAL 0)
    message(FATAL_ERROR "gen_portable_tables.py failed (exit ${_gen_rc})")
endif()

# Windows POSIX shim headers (dirent.h, pthread.h, unistd.h, strings.h)
if(WIN32)
    set(DIRENT_INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src/win32_posix_shim" CACHE PATH "" FORCE)
endif()

# ---------------------------------------------------------------------------
# 1. Nintendo DS: FullDex + melonDS (FreeBIOS, ARMJIT, software+wide 3D)
# ---------------------------------------------------------------------------
set(BUILD_QT_SDL OFF CACHE BOOL "" FORCE)
set(ENABLE_OGLRENDERER OFF CACHE BOOL "" FORCE)
set(ENABLE_GDBSTUB OFF CACHE BOOL "" FORCE)
set(ENABLE_JIT ON CACHE BOOL "" FORCE)
set(ENABLE_LTO_RELEASE OFF CACHE BOOL "" FORCE)
set(SSR_PORTABLE_X86 ON CACHE BOOL "" FORCE)
add_subdirectory("${FULLDEX_ROOT}/melonDS" "${CMAKE_CURRENT_BINARY_DIR}/melonDS" EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# 2. GBA / GB / GBC: Patched mGBA + GBA-DS (11 performance patches, FreeBIOS HLE)
# ---------------------------------------------------------------------------
set(M_CORE_GBA ON CACHE BOOL "" FORCE)
set(M_CORE_GB ON CACHE BOOL "" FORCE)
set(GBADS_LIBRARY ON CACHE BOOL "" FORCE)
set(USE_ZLIB OFF CACHE BOOL "" FORCE)
set(USE_MINIZIP OFF CACHE BOOL "" FORCE)
set(USE_PNG OFF CACHE BOOL "" FORCE)
set(USE_SQLITE3 OFF CACHE BOOL "" FORCE)
set(USE_ELF OFF CACHE BOOL "" FORCE)
set(USE_EDITLINE OFF CACHE BOOL "" FORCE)
set(USE_LZMA OFF CACHE BOOL "" FORCE)
set(USE_LIBZIP OFF CACHE BOOL "" FORCE)
set(USE_FFMPEG OFF CACHE BOOL "" FORCE)
set(USE_MAGICK OFF CACHE BOOL "" FORCE)
set(BUILD_QT OFF CACHE BOOL "" FORCE)
set(BUILD_SDL OFF CACHE BOOL "" FORCE)
set(BUILD_LIBRETRO OFF CACHE BOOL "" FORCE)
set(BUILD_SUITE OFF CACHE BOOL "" FORCE)
set(BUILD_PYTHON OFF CACHE BOOL "" FORCE)
set(SKIP_LIBRARY OFF CACHE BOOL "" FORCE)
set(ENABLE_DEBUGGERS OFF CACHE BOOL "" FORCE)
set(ENABLE_GDB_STUB OFF CACHE BOOL "" FORCE)
set(ENABLE_SCRIPTING OFF CACHE BOOL "" FORCE)
set(USE_FREETYPE OFF CACHE BOOL "" FORCE)
set(USE_LUA OFF CACHE BOOL "" FORCE)
set(USE_DISCORD_RPC OFF CACHE BOOL "" FORCE)
set(BUILD_GL OFF CACHE BOOL "" FORCE)
set(BUILD_GLES2 OFF CACHE BOOL "" FORCE)
set(BUILD_GLES3 OFF CACHE BOOL "" FORCE)
set(CMAKE_POLICY_VERSION_MINIMUM "3.5" CACHE STRING "" FORCE)
add_subdirectory("${MGBA_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/mgba" EXCLUDE_FROM_ALL)
target_compile_definitions(mgba PRIVATE crc32=gbaw_crc32)
if(WIN32)
    target_include_directories(mgba PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/win32_posix_shim")
endif()

get_target_property(DENPOCKET_MGBA_DEFS mgba COMPILE_DEFINITIONS)
if(NOT DENPOCKET_MGBA_DEFS)
    set(DENPOCKET_MGBA_DEFS "")
endif()

add_library(gbads_embedded STATIC
    src/gbads_embedded.c
    "${GBADS_ROOT}/src/workers.c"
    "${GBADS_ROOT}/src/twins.c"
    "${GBADS_ROOT}/src/toggle.c"
    "${GBADS_ROOT}/src/second.c"
    "${GBADS_ROOT}/src/hud.c"
    "${GBADS_ROOT}/src/rgba.c"
    "${GBADS_ROOT}/src/emu.c"
    "${GBADS_ROOT}/src/patch.c"
    "${GBADS_ROOT}/src/mapcap.c"
    "${GBADS_ROOT}/src/profiles.c"
    "${GBADS_ROOT}/src/logo_masks.c"
    "${GBADS_ROOT}/src/climb.c"
    "${GBADS_ROOT}/src/trace.c"
    "${GBADS_ROOT}/src/logo.c"
    "${GBADS_ROOT}/third_party/rzstd/src/encoding_rzstd.c"
    "${GBADS_ROOT}/third_party/rzstd/src/encoding_xxh64.c"
)
target_include_directories(gbads_embedded PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    $<$<BOOL:${WIN32}>:${CMAKE_CURRENT_SOURCE_DIR}/src/win32_posix_shim>
    "${GBADS_ROOT}/src"
    "${GBADS_ROOT}/third_party/rzstd/include"
    "${MGBA_ROOT}/include"
    "${CMAKE_CURRENT_BINARY_DIR}/mgba/include"
)
target_compile_definitions(gbads_embedded PRIVATE
    ${DENPOCKET_MGBA_DEFS}
    GBADS_VERSION="1.0.3"
    GBADS_LIBRETRO
    XXH_NAMESPACE=gbads_
    crc32=gbaw_crc32
    typeof=__typeof__
    $<$<BOOL:${WIN32}>:_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX>
)
set_target_properties(gbads_embedded PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)

# ---------------------------------------------------------------------------
# 3. Nintendo 3DS: Azahar (Vulkan / OpenGL / GLES3 + SET_VIDEO_VIEWS)
# ---------------------------------------------------------------------------
if(WIN32 AND MSVC)
    set(_CRYPTOPP_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/cryptopp-cl")
    set(_CRYPTOPP_LIB "${_CRYPTOPP_BUILD_DIR}/libcryptopp.a")
    if(NOT EXISTS "${_CRYPTOPP_LIB}")
        if(EXISTS "${_CRYPTOPP_BUILD_DIR}/cryptopp.lib")
            set(_CRYPTOPP_LIB "${_CRYPTOPP_BUILD_DIR}/cryptopp.lib")
        else()
            message(STATUS "Prebuilding cryptopp with MSVC cl.exe (MultiThreaded /MT)...")
            execute_process(
                COMMAND "${CMAKE_COMMAND}"
                        -S "${AZAHAR_ROOT}/externals/cryptopp"
                        -B "${_CRYPTOPP_BUILD_DIR}"
                        -G "${CMAKE_GENERATOR}"
                        -DCMAKE_BUILD_TYPE=Release
                        -DCMAKE_C_COMPILER=cl
                        -DCMAKE_CXX_COMPILER=cl
                        -DCMAKE_POLICY_DEFAULT_CMP0091=NEW
                        -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
                        -DCRYPTOPP_BUILD_TESTING=OFF
                        -DCRYPTOPP_INSTALL=OFF
                RESULT_VARIABLE _cp_cfg_rc
            )
            if(NOT _cp_cfg_rc EQUAL 0)
                message(FATAL_ERROR "cryptopp cl configure failed (${_cp_cfg_rc})")
            endif()
            execute_process(
                COMMAND "${CMAKE_COMMAND}" --build "${_CRYPTOPP_BUILD_DIR}" --target cryptopp --parallel 12
                RESULT_VARIABLE _cp_bld_rc
            )
            if(NOT _cp_bld_rc EQUAL 0)
                message(FATAL_ERROR "cryptopp cl build failed (${_cp_bld_rc})")
            endif()
            if(NOT EXISTS "${_CRYPTOPP_LIB}" AND EXISTS "${_CRYPTOPP_BUILD_DIR}/cryptopp.lib")
                set(_CRYPTOPP_LIB "${_CRYPTOPP_BUILD_DIR}/cryptopp.lib")
            endif()
        endif()
    endif()
    set(USE_SYSTEM_CRYPTOPP ON CACHE BOOL "" FORCE)
    add_library(cryptopp::cryptopp STATIC IMPORTED GLOBAL)
    set_target_properties(cryptopp::cryptopp PROPERTIES
        IMPORTED_LOCATION "${_CRYPTOPP_LIB}"
        INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src/cryptopp_clangcl_fix;${AZAHAR_ROOT}/externals/cryptopp/include"
    )
endif()

set(ENABLE_LIBRETRO ON CACHE BOOL "" FORCE)
set(DENPOCKET_EMBEDDED ON CACHE BOOL "" FORCE)
set(ENABLE_QT OFF CACHE BOOL "" FORCE)
set(ENABLE_SDL2 OFF CACHE BOOL "" FORCE)
set(ENABLE_CLI OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_DEDICATED_ROOM OFF CACHE BOOL "" FORCE)
set(ENABLE_WEB_SERVICE OFF CACHE BOOL "" FORCE)
set(ENABLE_OPENAL OFF CACHE BOOL "" FORCE)
set(ENABLE_CUBEB OFF CACHE BOOL "" FORCE)
set(ENABLE_OPENGL ON CACHE BOOL "" FORCE)
set(ENABLE_VULKAN ON CACHE BOOL "" FORCE)
set(USE_DISCORD_PRESENCE OFF CACHE BOOL "" FORCE)
add_subdirectory("${AZAHAR_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/azahar" EXCLUDE_FROM_ALL)

if(TARGET SoundTouch)
    get_target_property(_st_defs SoundTouch COMPILE_DEFINITIONS)
    if(_st_defs)
        list(FILTER _st_defs EXCLUDE REGEX "^/")
        set_target_properties(SoundTouch PROPERTIES COMPILE_DEFINITIONS "${_st_defs}")
    endif()
    if(MSVC)
        target_compile_options(SoundTouch PRIVATE /O2 /fp:fast)
    endif()
endif()

# ---------------------------------------------------------------------------
# 4. Unified DenPocket Libretro Core
# ---------------------------------------------------------------------------
add_library(denpocket_libretro SHARED
    src/denpocket_core.cpp
    src/gba_unified_runner.cpp
    src/ds_fulldex_merge.cpp
    src/ds_unified_runner.cpp
    src/n3ds_unified_runner.cpp
    "${FULLDEX_ROOT}/frontend/platform.cpp"
    "${FULLDEX_ROOT}/frontend/launcher_fonts.cpp"
    "${FULLDEX_ROOT}/frontend/launcher_cjk.cpp"
    "${FULLDEX_ROOT}/frontend/trade_evolutions.cpp"
    "${FULLDEX_ROOT}/frontend/pokedaisy/pk_nds_field.cpp"
    "${FULLDEX_ROOT}/frontend/pokedaisy/pk_nds_field_gpu.cpp"
    "${FULLDEX_ROOT}/frontend/pokedaisy/pk_nds_call.cpp"
    "${FULLDEX_ROOT}/frontend/pokedaisy/pk_nds_call_melonds.cpp"
    "${FULLDEX_ROOT}/runtime/recomp_rt.cpp"
    "${FULLDEX_ROOT}/runtime/recomp_mem.cpp"
    "${FULLDEX_GEN}/apps_table.cpp"
    "${FULLDEX_GEN}/rc_tables.cpp"
    "${FULLDEX_GEN}/rc_portable.cpp"
    "${FULLDEX_GEN}/embedded_funcs.cpp"
)

# Zero-SDL2 stub first so merged.h / frontend headers resolve <SDL.h> without real SDL2
target_include_directories(denpocket_libretro BEFORE PRIVATE
    "${FULLDEX_ROOT}/libretro/sdl_stub"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_include_directories(denpocket_libretro PRIVATE
    $<$<BOOL:${WIN32}>:${CMAKE_CURRENT_SOURCE_DIR}/src/win32_posix_shim>
    "${FULLDEX_GEN}"
    "${FULLDEX_ROOT}/frontend"
    "${FULLDEX_ROOT}/runtime"
    "${FULLDEX_ROOT}/libretro"
    "${FULLDEX_ROOT}/melonDS/src"
    "${MGBA_ROOT}/include"
    "${CMAKE_CURRENT_BINARY_DIR}/mgba/include"
    "${AZAHAR_ROOT}/src"
    "${AZAHAR_ROOT}/src/citra_libretro"
)

target_compile_definitions(denpocket_libretro PRIVATE
    ${DENPOCKET_MGBA_DEFS}
    SSR_NO_PNG
    crc32=gbaw_crc32
    $<$<BOOL:${MSVC}>:_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX>
)

target_link_libraries(denpocket_libretro PRIVATE
    core
    mgba
    gbads_embedded
    citra_libretro
    Threads::Threads
)

set_target_properties(denpocket_libretro PROPERTIES PREFIX "")
if(ANDROID)
    set_target_properties(denpocket_libretro PROPERTIES OUTPUT_NAME "denpocket_libretro_android")
    target_link_libraries(denpocket_libretro PRIVATE android log EGL GLESv3 m)
    target_link_options(denpocket_libretro PRIVATE
        "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/libretro.T"
        "-Wl,-z,max-page-size=16384"
        "-Wl,-z,common-page-size=16384"
        "-Wl,--exclude-libs,ALL"
    )
elseif(WIN32)
    set_target_properties(denpocket_libretro PROPERTIES OUTPUT_NAME "denpocket_libretro")
    target_link_libraries(denpocket_libretro PRIVATE
        ws2_32 winmm shlwapi shell32 ole32 uuid iphlpapi bcrypt crypt32 opengl32 user32 gdi32
    )
    if(MSVC)
        set_property(TARGET denpocket_libretro PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
    endif()
elseif(UNIX AND NOT APPLE)
    set_target_properties(denpocket_libretro PROPERTIES OUTPUT_NAME "denpocket_libretro")
    target_link_libraries(denpocket_libretro PRIVATE m dl)
    target_link_options(denpocket_libretro PRIVATE
        "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/libretro.T"
        "-Wl,--exclude-libs,ALL"
    )
endif()
