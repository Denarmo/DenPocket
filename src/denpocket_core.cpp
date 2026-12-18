#include "denpocket_options.h"
#include "denpocket_runner.h"
#include "ds_unified_runner.h"
#include "gba_unified_runner.h"
#include "n3ds_unified_runner.h"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#if defined(_WIN32) && defined(__clang__)
extern "C" {
float __extendhfsf2(_Float16 h) {
    uint16_t bits = 0;
    std::memcpy(&bits, &h, sizeof(bits));
    const uint32_t sign = static_cast<uint32_t>(bits & 0x8000u) << 16;
    const uint32_t exp = (bits >> 10) & 0x1Fu;
    uint32_t mant = bits & 0x03FFu;
    uint32_t out = 0;
    if (exp == 0) {
        if (mant == 0) {
            out = sign;
        } else {
            uint32_t e = 127 - 15 + 1;
            while ((mant & 0x0400u) == 0) {
                mant <<= 1;
                --e;
            }
            mant &= 0x03FFu;
            out = sign | (e << 23) | (mant << 13);
        }
    } else if (exp == 0x1Fu) {
        out = sign | 0x7F800000u | (mant << 13);
    } else {
        out = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
    }
    float res = 0.0f;
    std::memcpy(&res, &out, sizeof(res));
    return res;
}

_Float16 __truncsfhf2(float f) {
    uint32_t bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    const uint16_t sign = static_cast<uint16_t>((bits >> 16) & 0x8000u);
    const int32_t exp = static_cast<int32_t>((bits >> 23) & 0xFFu) - 127 + 15;
    uint32_t mant = bits & 0x007FFFFFu;
    uint16_t out = 0;
    if (((bits >> 23) & 0xFFu) == 0xFFu) {
        out = static_cast<uint16_t>(sign | 0x7C00u | (mant ? (static_cast<uint16_t>(mant >> 13) | 1u) : 0u));
    } else if (exp <= 0) {
        if (exp < -10) {
            out = sign;
        } else {
            mant |= 0x00800000u;
            const uint32_t shift = static_cast<uint32_t>(14 - exp);
            out = static_cast<uint16_t>(sign | (mant >> shift));
        }
    } else if (exp >= 0x1F) {
        out = static_cast<uint16_t>(sign | 0x7C00u);
    } else {
        out = static_cast<uint16_t>(sign | (static_cast<uint32_t>(exp) << 10) | (mant >> 13));
    }
    _Float16 res;
    std::memcpy(&res, &out, sizeof(res));
    return res;
}
} // extern "C"
#endif

namespace denpocket {

retro_environment_t g_env_cb = nullptr;
retro_video_refresh_t g_video_cb = nullptr;
retro_audio_sample_t g_audio_cb = nullptr;
retro_audio_sample_batch_t g_audio_batch_cb = nullptr;
retro_input_poll_t g_input_poll_cb = nullptr;
retro_input_state_t g_input_state_cb = nullptr;
retro_log_printf_t g_log_cb = nullptr;

std::string GetOption(const char* key, const char* fallback) {
    if (!key || !g_env_cb) {
        return fallback ? fallback : "";
    }
    struct retro_variable var{ key, nullptr };
    if (g_env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value) {
        return var.value;
    }
    return fallback ? fallback : "";
}

bool GetOptionBool(const char* key, bool fallback) {
    std::string val = GetOption(key, fallback ? "enabled" : "disabled");
    for (char& c : val) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (val == "enabled" || val == "true" || val == "on" || val == "1") return true;
    if (val == "disabled" || val == "false" || val == "off" || val == "0") return false;
    return fallback;
}

int GetOptionInt(const char* key, int fallback) {
    const std::string val = GetOption(key, "");
    if (val.empty()) return fallback;
    char* end = nullptr;
    const long v = std::strtol(val.c_str(), &end, 10);
    if (end == val.c_str()) return fallback;
    return static_cast<int>(v);
}

std::string GetSaveDir() {
    const char* dir = nullptr;
    if (g_env_cb && g_env_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &dir) && dir) {
        return dir;
    }
    return {};
}

std::string GetSystemDir() {
    const char* dir = nullptr;
    if (g_env_cb && g_env_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &dir) && dir) {
        return dir;
    }
    return {};
}

unsigned GetVideoViewsStatus() {
    unsigned status = 0;
    if (!g_env_cb || !g_env_cb(RETRO_ENVIRONMENT_GET_VIDEO_VIEWS_STATUS, &status)) {
        return 0;
    }
    return status;
}

bool HostHasDualDisplays() {
    if ((GetVideoViewsStatus() & RETRO_VIDEO_VIEWS_STATUS_PRESENTS) != 0) {
        return true;
    }
    return GetOption("denpocket_host_displays", "1") == "2";
}

bool SetVideoViews(const struct retro_video_views* views) {
    if (!g_env_cb) return false;
    return g_env_cb(RETRO_ENVIRONMENT_SET_VIDEO_VIEWS, const_cast<struct retro_video_views*>(views));
}

void Log(enum retro_log_level level, const char* fmt, ...) {
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (g_log_cb) {
        g_log_cb(level, "[DenPocket] %s\n", buf);
    } else {
        std::fprintf(stderr, "[DenPocket] %s\n", buf);
    }
}

namespace {

enum class CoreFamily {
    Unknown,
    Gba,
    Nds,
    N3ds,
};

std::string LowerExt(const char* path) {
    if (!path) return {};
    const std::string p(path);
    const size_t dot = p.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string ext = p.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext;
}

CoreFamily DetectFamily(const struct retro_game_info* info) {
    if (!info) return CoreFamily::Unknown;
    const std::string ext = LowerExt(info->path);
    if (ext == "gba" || ext == "gb" || ext == "gbc" || ext == "sgb" || ext == "dmg" || ext == "cgb" || ext == "agb") {
        return CoreFamily::Gba;
    }
    if (ext == "nds" || ext == "dsi" || ext == "ids") {
        return CoreFamily::Nds;
    }
    if (ext == "3ds" || ext == "cci" || ext == "cxi" || ext == "3dsx" || ext == "app" ||
        ext == "elf" || ext == "axf" || ext == "z3dsx" || ext == "zcci" || ext == "zcxi" ||
        ext == "bcci" || ext == "bcxi") {
        return CoreFamily::N3ds;
    }

    // Header magic fallback when loaded from memory or renamed file
    const auto* bytes = static_cast<const uint8_t*>(info->data);
    if (bytes && info->size >= 0x200) {
        // 3DS NCSD ("NCSD" at 0x100) or NCCH ("NCCH" at 0x100) or 3DSX ("3DSX" at 0x00)
        if (std::memcmp(bytes + 0x100, "NCSD", 4) == 0 ||
            std::memcmp(bytes + 0x100, "NCCH", 4) == 0 ||
            std::memcmp(bytes, "3DSX", 4) == 0) {
            return CoreFamily::N3ds;
        }
        // GBA fixed byte 0x96 at offset 0xB2 & Nintendo logo at 0x04
        if (bytes[0xB2] == 0x96 && bytes[0x04] == 0x24 && bytes[0x05] == 0xFF) {
            return CoreFamily::Gba;
        }
        // GB/GBC Nintendo logo at 0x104
        if (bytes[0x104] == 0xCE && bytes[0x105] == 0xED && bytes[0x106] == 0x66 && bytes[0x107] == 0x66) {
            return CoreFamily::Gba;
        }
        // NDS Nintendo logo at 0xC0 & header CRC sanity
        if (bytes[0xC0] == 0x24 && bytes[0xC1] == 0xFF && bytes[0xC2] == 0xAE && bytes[0xC3] == 0x51) {
            return CoreFamily::Nds;
        }
    }
    return CoreFamily::Unknown;
}

std::unique_ptr<DenPocketRunner> g_runner;
bool g_initialized = false;

void RegisterOptions() {
    if (!g_env_cb) return;
    unsigned version = 0;
    if (g_env_cb(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &version) && version >= 2) {
        struct retro_core_options_v2 opts{
            const_cast<struct retro_core_option_v2_category*>(kOptionCategories),
            const_cast<struct retro_core_option_v2_definition*>(kOptionDefs)
        };
        if (g_env_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &opts)) {
            return;
        }
    }

    // Legacy V1 fallback
    std::vector<struct retro_variable> legacy;
    std::vector<std::string> storage;
    for (size_t i = 0; kOptionDefs[i].key != nullptr; ++i) {
        std::string desc = kOptionDefs[i].desc ? kOptionDefs[i].desc : kOptionDefs[i].key;
        desc += "; ";
        if (kOptionDefs[i].default_value) {
            desc += kOptionDefs[i].default_value;
        }
        for (size_t v = 0; v < RETRO_NUM_CORE_OPTION_VALUES_MAX && kOptionDefs[i].values[v].value; ++v) {
            const char* val = kOptionDefs[i].values[v].value;
            if (kOptionDefs[i].default_value && std::strcmp(val, kOptionDefs[i].default_value) == 0) continue;
            desc += '|';
            desc += val;
        }
        storage.push_back(std::move(desc));
    }
    for (size_t i = 0; i < storage.size(); ++i) {
        legacy.push_back({ kOptionDefs[i].key, storage[i].c_str() });
    }
    legacy.push_back({ nullptr, nullptr });
    g_env_cb(RETRO_ENVIRONMENT_SET_VARIABLES, legacy.data());
}

} // namespace

} // namespace denpocket

extern "C" {

RETRO_API unsigned retro_api_version(void) {
    return RETRO_API_VERSION;
}

RETRO_API void retro_get_system_info(struct retro_system_info* info) {
    if (!info) return;
    std::memset(info, 0, sizeof(*info));
    info->library_name = "DenPocket";
    info->library_version = "1.0.9";
    info->valid_extensions = "gba|gb|gbc|sgb|nds|dsi|ids|3ds|cci|cxi|3dsx|app";
    info->need_fullpath = true;
    info->block_extract = false;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info* info) {
    if (!info) return;
    std::memset(info, 0, sizeof(*info));
    if (denpocket::g_runner) {
        denpocket::g_runner->GetAvInfo(info);
        return;
    }
    info->geometry.base_width = 1280;
    info->geometry.base_height = 720;
    info->geometry.max_width = 2560;
    info->geometry.max_height = 2160;
    info->geometry.aspect_ratio = 16.0f / 9.0f;
    info->timing.fps = 60.0;
    info->timing.sample_rate = 48000.0;
}

RETRO_API void retro_set_environment(retro_environment_t cb) {
    denpocket::g_env_cb = cb;
    if (cb) {
        struct retro_log_callback log_cb{};
        if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log_cb)) {
            denpocket::g_log_cb = log_cb.log;
        }
        bool no_content = false;
        cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no_content);
        denpocket::RegisterOptions();
    }
}

RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) {
    denpocket::g_video_cb = cb;
}

RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) {
    denpocket::g_audio_cb = cb;
}

RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) {
    denpocket::g_audio_batch_cb = cb;
}

RETRO_API void retro_set_input_poll(retro_input_poll_t cb) {
    denpocket::g_input_poll_cb = cb;
}

RETRO_API void retro_set_input_state(retro_input_state_t cb) {
    denpocket::g_input_state_cb = cb;
}

RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device) {
    (void)port;
    (void)device;
}

RETRO_API void retro_init(void) {
    denpocket::g_initialized = true;
}

RETRO_API void retro_deinit(void) {
    if (denpocket::g_runner) {
        denpocket::g_runner->Unload();
        denpocket::g_runner.reset();
    }
    denpocket::g_initialized = false;
}

RETRO_API void retro_reset(void) {
    if (denpocket::g_runner) {
        denpocket::g_runner->Reset();
    }
}

RETRO_API bool retro_load_game(const struct retro_game_info* info) {
    if (!denpocket::g_initialized) {
        retro_init();
    }
    if (denpocket::g_runner) {
        denpocket::g_runner->Unload();
        denpocket::g_runner.reset();
    }

    const denpocket::CoreFamily family = denpocket::DetectFamily(info);
    switch (family) {
    case denpocket::CoreFamily::Gba:
        denpocket::g_runner = std::make_unique<denpocket::GbaUnifiedRunner>();
        break;
    case denpocket::CoreFamily::Nds:
        denpocket::g_runner = std::make_unique<denpocket::DsUnifiedRunner>();
        break;
    case denpocket::CoreFamily::N3ds:
        denpocket::g_runner = std::make_unique<denpocket::N3dsUnifiedRunner>();
        break;
    default:
        denpocket::Log(RETRO_LOG_ERROR, "Unsupported ROM format: %s", (info && info->path) ? info->path : "<memory>");
        return false;
    }

    if (!denpocket::g_runner->Load(info)) {
        denpocket::g_runner.reset();
        return false;
    }
    return true;
}

RETRO_API bool retro_load_game_special(unsigned game_type, const struct retro_game_info* info, size_t num_info) {
    (void)game_type;
    if (!info || num_info == 0) return false;
    return retro_load_game(&info[0]);
}

RETRO_API void retro_unload_game(void) {
    if (denpocket::g_runner) {
        denpocket::g_runner->Unload();
        denpocket::g_runner.reset();
    }
}

RETRO_API void retro_run(void) {
    if (!denpocket::g_runner) return;
    bool updated = false;
    if (denpocket::g_env_cb && denpocket::g_env_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) {
        denpocket::g_runner->ApplyOptions();
    }
    denpocket::g_runner->RunFrame();
}

RETRO_API size_t retro_serialize_size(void) {
    return denpocket::g_runner ? denpocket::g_runner->SerializeSize() : 0;
}

RETRO_API bool retro_serialize(void* data, size_t size) {
    return denpocket::g_runner ? denpocket::g_runner->Serialize(data, size) : false;
}

RETRO_API bool retro_unserialize(const void* data, size_t size) {
    return denpocket::g_runner ? denpocket::g_runner->Unserialize(data, size) : false;
}

RETRO_API void* retro_get_memory_data(unsigned id) {
    return denpocket::g_runner ? denpocket::g_runner->GetMemoryData(id) : nullptr;
}

RETRO_API size_t retro_get_memory_size(unsigned id) {
    return denpocket::g_runner ? denpocket::g_runner->GetMemorySize(id) : 0;
}

RETRO_API unsigned retro_get_region(void) {
    return denpocket::g_runner ? denpocket::g_runner->GetRegion() : RETRO_REGION_NTSC;
}

RETRO_API void retro_cheat_reset(void) {
    if (denpocket::g_runner) {
        denpocket::g_runner->CheatReset();
    }
}

RETRO_API void retro_cheat_set(unsigned index, bool enabled, const char* code) {
    if (denpocket::g_runner) {
        denpocket::g_runner->CheatSet(index, enabled, code);
    }
}

} // extern "C"
