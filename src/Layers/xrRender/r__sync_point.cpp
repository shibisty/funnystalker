#include "stdafx.h"
#include "r__sync_point.h"

#include "QueryHelper.h"

namespace xray::render::RENDER_NAMESPACE
{
#ifdef USE_OGL
// Assert this just in case
static_assert(sizeof(void*) == sizeof(GLsync), "void* is used instead of GLsync, sizes should match");

void R_sync_point::Create() {}
void R_sync_point::Destroy() {}

bool R_sync_point::Wait(u32 /*wait_sleep*/, u64 timeout)
{
    ZoneScoped;
    CHK_GL(q_sync_point[q_sync_count] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0));

    const auto status = glClientWaitSync((GLsync)q_sync_point[q_sync_count],
        GL_SYNC_FLUSH_COMMANDS_BIT, timeout * 1000 * 1000);

    bool result = false;
    switch (status)
    {
    case GL_ALREADY_SIGNALED:
    case GL_CONDITION_SATISFIED:
        result = true;
        break;

    case GL_TIMEOUT_EXPIRED:
        // This is bad, but we skip it.
        break;

    case GL_WAIT_FAILED:
        Log("! R_sync_point::Wait raised GL_WAIT_FAILED");
        [[fallthrough]];
    default:
        NODEFAULT;
    }
    return result;
}

void R_sync_point::End()
{
    q_sync_count = (q_sync_count + 1) % HW.Caps.iGPUNum;
    CHK_GL(glDeleteSync((GLsync)q_sync_point[q_sync_count]));
}
#elif defined(USE_DX11)
void R_sync_point::Create()
{
#ifdef XR_RENDER_DG
    dg_fence = dg::fence_create(); // net831 (A3.5.3.5): точка синхронизации - IFence Diligent
    if (dg_fence)
    {
        q_sync_count = 0;
        dg_value[0] = dg::fence_signal(dg_fence);
        return;
    }
#endif
    for (u32 i = 0; i < HW.Caps.iGPUNum; ++i)
        R_CHK(CreateQuery((rhi::Query**)&q_sync_point[i], D3D_QUERY_EVENT));
    // Prevent error on first get data
    CHK_DX(EndQuery((rhi::Query*)q_sync_point[0]));
}

void R_sync_point::Destroy()
{
#ifdef XR_RENDER_DG
    if (dg_fence)
    {
        dg::fence_release(dg_fence);
        dg_fence = nullptr;
        return;
    }
#endif
    for (u32 i = 0; i < HW.Caps.iGPUNum; ++i)
        R_CHK(ReleaseQuery((rhi::Query*)q_sync_point[i]));
}

bool R_sync_point::Wait(u32 wait_sleep, u64 timeout)
{
    ZoneScoped;
#ifdef XR_RENDER_DG
    if (dg_fence)
        return dg::fence_wait(dg_fence, dg_value[q_sync_count], wait_sleep, timeout);
#endif
    CTimer T;
    T.Start();
    BOOL result = FALSE;
    HRESULT hr = S_FALSE;
    while ((hr = GetData((rhi::Query*)q_sync_point[q_sync_count], &result, sizeof(result))) == S_FALSE)
    {
        if (!SwitchToThread())
            Sleep(wait_sleep);
        if (T.GetElapsed_ms() > timeout)
        {
            result = FALSE;
            break;
        }
    }
    return result;
}

void R_sync_point::End()
{
    q_sync_count = (q_sync_count + 1) % HW.Caps.iGPUNum;
#ifdef XR_RENDER_DG
    if (dg_fence)
    {
        dg_value[q_sync_count] = dg::fence_signal(dg_fence);
        return;
    }
#endif
    CHK_DX(EndQuery((rhi::Query*)q_sync_point[q_sync_count]));
}
#else
#   error No graphics API selected or enabled!
#endif
} // namespace xray::render::RENDER_NAMESPACE
