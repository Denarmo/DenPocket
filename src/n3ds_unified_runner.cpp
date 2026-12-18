#include "n3ds_unified_runner.h"
#include "citra_libretro/denpocket_azahar_api.h"

#include <cstring>
#include <string>
#include <utility>

namespace denpocket {

namespace {

bool g_azahar_option_dirty = false;

std::string MapCitraOption(const char* key) {
    if (!key) {
        return {};
    }
    struct Mapping {
        const char* citra_key;
        const char* denpocket_key;
        const char* fallback;
    };
    static constexpr Mapping kMappings[] = {
        { "citra_graphics_api", "denpocket_3ds_graphics_api", "Auto" },
#ifdef __ANDROID__
        { "citra_resolution_factor", "denpocket_3ds_resolution_factor", "2" },
#else
        { "citra_resolution_factor", "denpocket_3ds_resolution_factor", "3" },
#endif
        { "citra_layout_option", "denpocket_3ds_layout_option", "auto" },
        { "citra_swap_screen", "denpocket_3ds_swap_screen", "Top" },
        { "citra_shaders_accurate_mul", "denpocket_3ds_shaders_accurate_mul", "disabled" },
        { "citra_texture_filter", "denpocket_3ds_texture_filter", "none" },
        { "citra_is_new_3ds", "denpocket_3ds_is_new_3ds", "New 3DS" },
        { "citra_render_3d", "denpocket_3ds_render_3d", "off" },
        { "citra_factor_3d", "denpocket_3ds_factor_3d", "0" },
        { "citra_precompile_shaders", "denpocket_3ds_precompile_shaders", "enabled" },
        { "citra_fulldex_widescreen", "denpocket_3ds_widescreen", "enabled" },
        { "citra_fulldex_battle_zoom", "denpocket_3ds_battle_zoom", "off" },
    };

    for (const auto& m : kMappings) {
        if (std::strcmp(key, m.citra_key) == 0) {
            return GetOption(m.denpocket_key, m.fallback);
        }
    }
    if (std::strcmp(key, "denpocket_host_displays") == 0) {
        return HostHasDualDisplays() ? "2" : "1";
    }
    if (std::strcmp(key, "citra_use_cpu_jit") == 0 ||
        std::strcmp(key, "citra_use_hw_shader") == 0 ||
        std::strcmp(key, "citra_use_shader_jit") == 0 ||
        std::strcmp(key, "citra_use_disk_shader_cache") == 0 ||
        std::strcmp(key, "citra_use_virtual_sd") == 0 ||
        std::strcmp(key, "citra_enable_touch_touchscreen") == 0) {
        return "enabled";
    }
    if (std::strcmp(key, "citra_use_fastinterp") == 0 ||
        std::strcmp(key, "citra_custom_textures") == 0 ||
        std::strcmp(key, "citra_dump_textures") == 0) {
        return "disabled";
    }
    return GetOption(key, "");
}

bool RETRO_CALLCONV AzaharEnvCallback(unsigned cmd, void* data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_VARIABLES:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: {
        if (data) {
            bool frontend_updated = false;
            if (g_env_cb) {
                g_env_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &frontend_updated);
            }
            *static_cast<bool*>(data) = frontend_updated || g_azahar_option_dirty;
            g_azahar_option_dirty = false;
        }
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* var = static_cast<struct retro_variable*>(data);
        if (!var || !var->key) {
            return false;
        }
        static thread_local std::string scratch;
        scratch = MapCitraOption(var->key);
        if (scratch.empty() && g_env_cb && g_env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, var) && var->value) {
            return true;
        }
        if (scratch.empty()) {
            var->value = nullptr;
            return false;
        }
        var->value = scratch.c_str();
        return true;
    }
    default:
        return g_env_cb ? g_env_cb(cmd, data) : false;
    }
}

void RETRO_CALLCONV AzaharVideoCallback(const void* data, unsigned width, unsigned height, size_t pitch) {
    if (g_video_cb) {
        g_video_cb(data, width, height, pitch);
    }
}

void RETRO_CALLCONV AzaharAudioSampleCallback(int16_t left, int16_t right) {
    if (g_audio_cb) {
        g_audio_cb(left, right);
    }
}

size_t RETRO_CALLCONV AzaharAudioBatchCallback(const int16_t* data, size_t frames) {
    return g_audio_batch_cb ? g_audio_batch_cb(data, frames) : frames;
}

void RETRO_CALLCONV AzaharInputPollCallback() {
    if (g_input_poll_cb) {
        g_input_poll_cb();
    }
}

int16_t RETRO_CALLCONV AzaharInputStateCallback(unsigned port, unsigned device, unsigned index, unsigned id) {
    return g_input_state_cb ? g_input_state_cb(port, device, index, id) : 0;
}

} // namespace

bool N3dsUnifiedRunner::Load(const struct retro_game_info* info) {
    g_azahar_option_dirty = true;
    last_dual_host_ = HostHasDualDisplays();
    azahar_retro_set_environment(AzaharEnvCallback);
    azahar_retro_set_video_refresh(AzaharVideoCallback);
    azahar_retro_set_audio_sample(AzaharAudioSampleCallback);
    azahar_retro_set_audio_sample_batch(AzaharAudioBatchCallback);
    azahar_retro_set_input_poll(AzaharInputPollCallback);
    azahar_retro_set_input_state(AzaharInputStateCallback);
    azahar_retro_init();

    if (!azahar_retro_load_game(info)) {
        azahar_retro_deinit();
        return false;
    }
    loaded_ = true;
    return true;
}

void N3dsUnifiedRunner::Unload() {
    if (!loaded_) {
        return;
    }
    azahar_retro_unload_game();
    azahar_retro_deinit();
    loaded_ = false;
}

void N3dsUnifiedRunner::RunFrame() {
    if (loaded_) {
        const bool cur_dual = HostHasDualDisplays();
        if (cur_dual != last_dual_host_) {
            last_dual_host_ = cur_dual;
            g_azahar_option_dirty = true;
        }
        azahar_retro_run();
    }
}

void N3dsUnifiedRunner::Reset() {
    if (loaded_) {
        azahar_retro_reset();
    }
}

void N3dsUnifiedRunner::ApplyOptions() {
    g_azahar_option_dirty = true;
}

void N3dsUnifiedRunner::GetAvInfo(struct retro_system_av_info* info) {
    azahar_retro_get_system_av_info(info);
}

size_t N3dsUnifiedRunner::SerializeSize() {
    return loaded_ ? azahar_retro_serialize_size() : 0;
}

bool N3dsUnifiedRunner::Serialize(void* data, size_t size) {
    return loaded_ ? azahar_retro_serialize(data, size) : false;
}

bool N3dsUnifiedRunner::Unserialize(const void* data, size_t size) {
    return loaded_ ? azahar_retro_unserialize(data, size) : false;
}

void* N3dsUnifiedRunner::GetMemoryData(unsigned id) {
    return loaded_ ? azahar_retro_get_memory_data(id) : nullptr;
}

size_t N3dsUnifiedRunner::GetMemorySize(unsigned id) {
    return loaded_ ? azahar_retro_get_memory_size(id) : 0;
}

unsigned N3dsUnifiedRunner::GetRegion() {
    return azahar_retro_get_region();
}

void N3dsUnifiedRunner::CheatReset() {
    if (loaded_) {
        azahar_retro_cheat_reset();
    }
}

void N3dsUnifiedRunner::CheatSet(unsigned index, bool enabled, const char* code) {
    if (loaded_) {
        azahar_retro_cheat_set(index, enabled, code);
    }
}

} // namespace denpocket
