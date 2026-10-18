#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class R_sync_point
{
    void* q_sync_point[CHWCaps::MAX_GPUS]{};
    u32 q_sync_count;
    void* dg_fence{}; // net831 (DG): забор Diligent вместо запросов-событий
    u64 dg_value[CHWCaps::MAX_GPUS]{};

public:
    R_sync_point() = default;

    void Create();
    void Destroy();

    bool Wait(u32 wait_sleep, u64 timeout);
    void End();
};
} // namespace xray::render::RENDER_NAMESPACE
