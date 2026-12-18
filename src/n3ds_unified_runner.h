#pragma once

#include "denpocket_runner.h"

namespace denpocket {

class N3dsUnifiedRunner final : public DenPocketRunner {
public:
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

private:
    bool loaded_ = false;
    bool last_dual_host_ = false;
};

} // namespace denpocket
