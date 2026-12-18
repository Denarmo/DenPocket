#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <string>
#include "libretro.h"

namespace denpocket {

class DenPocketRunner {
public:
    virtual ~DenPocketRunner() = default;

    virtual bool Load(const struct retro_game_info* info) = 0;
    virtual void Unload() = 0;
    virtual void RunFrame() = 0;
    virtual void Reset() = 0;
    virtual void ApplyOptions() {}
    virtual void GetAvInfo(struct retro_system_av_info* info) = 0;

    virtual size_t SerializeSize() = 0;
    virtual bool Serialize(void* data, size_t size) = 0;
    virtual bool Unserialize(const void* data, size_t size) = 0;

    virtual void* GetMemoryData(unsigned id) {
        (void)id;
        return nullptr;
    }
    virtual size_t GetMemorySize(unsigned id) {
        (void)id;
        return 0;
    }
    virtual unsigned GetRegion() { return RETRO_REGION_NTSC; }
    virtual void CheatReset() {}
    virtual void CheatSet(unsigned index, bool enabled, const char* code) {
        (void)index;
        (void)enabled;
        (void)code;
    }
};

// Shared frontend callback holders maintained by denpocket_core.cpp
extern retro_environment_t g_env_cb;
extern retro_video_refresh_t g_video_cb;
extern retro_audio_sample_t g_audio_cb;
extern retro_audio_sample_batch_t g_audio_batch_cb;
extern retro_input_poll_t g_input_poll_cb;
extern retro_input_state_t g_input_state_cb;
extern retro_log_printf_t g_log_cb;

std::string GetOption(const char* key, const char* fallback = "");
bool GetOptionBool(const char* key, bool fallback = false);
int GetOptionInt(const char* key, int fallback = 0);
std::string GetSaveDir();
std::string GetSystemDir();
unsigned GetVideoViewsStatus();
bool HostHasDualDisplays();
bool SetVideoViews(const struct retro_video_views* views);
void Log(enum retro_log_level level, const char* fmt, ...);

} // namespace denpocket
