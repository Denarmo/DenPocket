#include "gba_unified_runner.h"
#include "gbads_embedded.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace denpocket {

namespace {

bool g_gbads_option_dirty = false;
bool g_gbads_single_screen = false;
bool g_gbads_swap = false;
unsigned g_gbads_last_reported_h = 0;
int g_gbads_audio_decim = 1;
double g_gbads_reported_rate = 0.0;
int32_t g_gbads_acc_l = 0;
int32_t g_gbads_acc_r = 0;
int g_gbads_acc_n = 0;

int ComputeAudioDecim(double rate) {
    if (rate > 48000.0) {
        return std::max(1, static_cast<int>(std::lround(rate / 32768.0)));
    }
    return 1;
}

bool ComputeGbaSecondScreen() {
    std::string mode = GetOption("denpocket_gba_second_screen", "auto");
    if (mode == "on" || mode == "enabled") return true;
    if (mode == "off" || mode == "disabled") return false;
    return HostHasDualDisplays() && gbads_has_game_profile();
}

std::string MapGbadsOption(const char* key) {
    if (!key) {
        return {};
    }
    if (std::strcmp(key, "gbads_second_screen") == 0) {
        g_gbads_single_screen = !ComputeGbaSecondScreen();
        return g_gbads_single_screen ? "disabled" : "enabled";
    }
    if (std::strcmp(key, "gbads_views") == 0) {
        return ComputeGbaSecondScreen() ? "enabled" : "disabled";
    }
    if (std::strcmp(key, "gbads_screens") == 0) {
        return g_gbads_swap ? "game_bottom" : "game_top";
    }
    if (std::strcmp(key, "gbads_map_refresh") == 0) {
        return "60";
    }
    if (std::strcmp(key, "gbads_bios") == 0) {
        return "disabled";
    }
    if (std::strcmp(key, "gbads_solar_level") == 0) {
        return "6";
    }
    if (std::strcmp(key, "gbads_background_captures") == 0) {
        return "enabled";
    }
    return GetOption(key, "");
}

bool RETRO_CALLCONV GbadsEnvCallback(unsigned cmd, void* data) {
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
            *static_cast<bool*>(data) = frontend_updated || g_gbads_option_dirty;
            g_gbads_option_dirty = false;
        }
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* var = static_cast<struct retro_variable*>(data);
        if (!var || !var->key) {
            return false;
        }
        static thread_local std::string scratch;
        scratch = MapGbadsOption(var->key);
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
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
        if (!data) return false;
        struct retro_system_av_info av = *static_cast<const struct retro_system_av_info*>(data);
        const int newDecim = ComputeAudioDecim(av.timing.sample_rate);
        if (newDecim != g_gbads_audio_decim) {
            g_gbads_audio_decim = newDecim;
            g_gbads_acc_l = 0;
            g_gbads_acc_r = 0;
            g_gbads_acc_n = 0;
        }
        av.timing.sample_rate /= static_cast<double>(g_gbads_audio_decim);
        if (!ComputeGbaSecondScreen() && av.geometry.base_height == 640) {
            av.geometry.base_height = 320;
            av.geometry.max_height = 640;
            av.geometry.aspect_ratio = 3.0f / 2.0f;
        }
        if (std::fabs(av.timing.sample_rate - g_gbads_reported_rate) < 1.0 &&
            g_gbads_last_reported_h == av.geometry.base_height) {
            return true;
        }
        g_gbads_reported_rate = av.timing.sample_rate;
        g_gbads_last_reported_h = av.geometry.base_height;
        return g_env_cb ? g_env_cb(RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO, &av) : false;
    }
    case RETRO_ENVIRONMENT_GET_CURRENT_SOFTWARE_FRAMEBUFFER: {
        if (g_gbads_single_screen) {
            return false;
        }
        return g_env_cb ? g_env_cb(cmd, data) : false;
    }
    case RETRO_ENVIRONMENT_SET_VIDEO_VIEWS: {
        auto* views = static_cast<struct retro_video_views*>(data);
        if (!ComputeGbaSecondScreen() && views && views->num_views > 0) {
            struct retro_video_views empty{ nullptr, 0, 0 };
            return SetVideoViews(&empty);
        }
        return g_env_cb ? g_env_cb(cmd, data) : false;
    }
    default:
        return g_env_cb ? g_env_cb(cmd, data) : false;
    }
}

void RETRO_CALLCONV GbadsVideoCallback(const void* data, unsigned width, unsigned height, size_t pitch) {
    if (!g_video_cb) {
        return;
    }
    const bool wantSingle = !ComputeGbaSecondScreen();
    if (wantSingle != g_gbads_single_screen) {
        g_gbads_single_screen = wantSingle;
        g_gbads_option_dirty = true;
        if (wantSingle) {
            struct retro_video_views empty{ nullptr, 0, 0 };
            SetVideoViews(&empty);
        }
    }
    unsigned outHeight = height;
    const void* outData = data;
    if (wantSingle && width == 480 && height == 640 && data) {
        outHeight = 320;
        if (g_gbads_swap) {
            outData = static_cast<const uint8_t*>(data) + 320 * pitch;
        }
    }
    if (g_env_cb && g_gbads_last_reported_h != outHeight && outHeight > 0) {
        g_gbads_last_reported_h = outHeight;
        struct retro_game_geometry geom{};
        geom.base_width = width;
        geom.base_height = outHeight;
        geom.max_width = width;
        geom.max_height = 640;
        geom.aspect_ratio = (outHeight == 320) ? (3.0f / 2.0f) : (static_cast<float>(width) / static_cast<float>(outHeight));
        g_env_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &geom);
    }
    g_video_cb(outData, width, outHeight, pitch);
}

void RETRO_CALLCONV GbadsAudioSampleCallback(int16_t left, int16_t right) {
    if (g_audio_cb) {
        g_audio_cb(left, right);
    }
}

size_t RETRO_CALLCONV GbadsAudioBatchCallback(const int16_t* data, size_t frames) {
    if (!g_audio_batch_cb) {
        return frames;
    }
    const int k = g_gbads_audio_decim;
    if (k <= 1 || !data || frames == 0) {
        return g_audio_batch_cb(data, frames);
    }
    thread_local std::vector<int16_t> out;
    out.clear();
    out.reserve((frames / static_cast<size_t>(k) + 1) * 2);
    for (size_t i = 0; i < frames; ++i) {
        g_gbads_acc_l += data[i * 2 + 0];
        g_gbads_acc_r += data[i * 2 + 1];
        if (++g_gbads_acc_n >= k) {
            out.push_back(static_cast<int16_t>(g_gbads_acc_l / g_gbads_acc_n));
            out.push_back(static_cast<int16_t>(g_gbads_acc_r / g_gbads_acc_n));
            g_gbads_acc_l = 0;
            g_gbads_acc_r = 0;
            g_gbads_acc_n = 0;
        }
    }
    if (!out.empty()) {
        g_audio_batch_cb(out.data(), out.size() / 2);
    }
    return frames;
}

void RETRO_CALLCONV GbadsInputPollCallback() {
    if (g_input_poll_cb) {
        g_input_poll_cb();
    }
}

int16_t RETRO_CALLCONV GbadsInputStateCallback(unsigned port, unsigned device, unsigned index, unsigned id) {
    return g_input_state_cb ? g_input_state_cb(port, device, index, id) : 0;
}

} // namespace

bool GbaUnifiedRunner::Load(const struct retro_game_info* info) {
    g_gbads_option_dirty = true;
    g_gbads_single_screen = !ComputeGbaSecondScreen();
    g_gbads_swap = false;
    g_gbads_last_reported_h = 0;
    g_gbads_audio_decim = 1;
    g_gbads_reported_rate = 0.0;
    g_gbads_acc_l = 0;
    g_gbads_acc_r = 0;
    g_gbads_acc_n = 0;
    gbads_retro_set_environment(GbadsEnvCallback);
    gbads_retro_set_video_refresh(GbadsVideoCallback);
    gbads_retro_set_audio_sample(GbadsAudioSampleCallback);
    gbads_retro_set_audio_sample_batch(GbadsAudioBatchCallback);
    gbads_retro_set_input_poll(GbadsInputPollCallback);
    gbads_retro_set_input_state(GbadsInputStateCallback);
    gbads_retro_init();

    if (!gbads_retro_load_game(info)) {
        gbads_retro_deinit();
        return false;
    }
    loaded_ = true;
    // Re-evaluate now that emu.gameCode and gba-ds profiles are populated.
    g_gbads_single_screen = !ComputeGbaSecondScreen();
    g_gbads_option_dirty = true;
    return true;
}

void GbaUnifiedRunner::Unload() {
    if (!loaded_) {
        return;
    }
    gbads_retro_unload_game();
    gbads_retro_deinit();
    loaded_ = false;
}

void GbaUnifiedRunner::RunFrame() {
    if (loaded_) {
        gbads_retro_run();
    }
}

void GbaUnifiedRunner::Reset() {
    if (loaded_) {
        gbads_retro_reset();
    }
}

void GbaUnifiedRunner::ApplyOptions() {
    g_gbads_option_dirty = true;
}

void GbaUnifiedRunner::GetAvInfo(struct retro_system_av_info* info) {
    gbads_retro_get_system_av_info(info);
    if (!info) return;
    g_gbads_audio_decim = ComputeAudioDecim(info->timing.sample_rate);
    info->timing.sample_rate /= static_cast<double>(g_gbads_audio_decim);
    g_gbads_reported_rate = info->timing.sample_rate;
    if (!ComputeGbaSecondScreen() && info->geometry.base_height == 640) {
        info->geometry.base_height = 320;
        info->geometry.max_height = 640;
        info->geometry.aspect_ratio = 3.0f / 2.0f;
        g_gbads_last_reported_h = 320;
    } else {
        g_gbads_last_reported_h = info->geometry.base_height;
    }
}

size_t GbaUnifiedRunner::SerializeSize() {
    return loaded_ ? gbads_retro_serialize_size() : 0;
}

bool GbaUnifiedRunner::Serialize(void* data, size_t size) {
    return loaded_ ? gbads_retro_serialize(data, size) : false;
}

bool GbaUnifiedRunner::Unserialize(const void* data, size_t size) {
    return loaded_ ? gbads_retro_unserialize(data, size) : false;
}

void* GbaUnifiedRunner::GetMemoryData(unsigned id) {
    return loaded_ ? gbads_retro_get_memory_data(id) : nullptr;
}

size_t GbaUnifiedRunner::GetMemorySize(unsigned id) {
    return loaded_ ? gbads_retro_get_memory_size(id) : 0;
}

unsigned GbaUnifiedRunner::GetRegion() {
    return gbads_retro_get_region();
}

void GbaUnifiedRunner::CheatReset() {
    if (loaded_) {
        gbads_retro_cheat_reset();
    }
}

void GbaUnifiedRunner::CheatSet(unsigned index, bool enabled, const char* code) {
    if (loaded_) {
        gbads_retro_cheat_set(index, enabled, code);
    }
}

} // namespace denpocket
