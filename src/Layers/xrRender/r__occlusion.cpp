#include "stdafx.h"
#include "r__occlusion.h"

#include "QueryHelper.h"
#include "DeviceObjectCounters.h"
#include "xrCore/frame_census.h" // net900: ожидание результатов

namespace xray::render::RENDER_NAMESPACE
{
R_occlusion::~R_occlusion(void) { occq_destroy(); }
void R_occlusion::occq_create(u32 limit)
{
    ZoneScoped;
    enabled = strstr(Core.Params, "-no_occq") ? false : true;
    pool.reserve(limit);
    used.reserve(limit);
    fids.reserve(limit);
    for (u32 it = 0; it < limit; it++)
    {
        Query q;
        q.order = it;
        if (FAILED(CreateQuery(&q.Q, D3D_QUERY_OCCLUSION)))
            break;
        pool.emplace_back(std::move(q));
    }
    std::reverse(pool.begin(), pool.end());
}
void R_occlusion::occq_destroy()
{
    for (const auto& q : used)
        ReleaseQuery(q.Q);
    for (const auto& q : pool)
        ReleaseQuery(q.Q);
    used.clear();
    pool.clear();
    fids.clear();
}

u32 R_occlusion::occq_begin(u32& ID)
{
    if (!enabled)
        return 0;

    ScopeLock lock{ &render_lock };

    if (pool.empty())
    {
        const auto sz = used.size();
        Query q;
        q.order = static_cast<u32>(sz);
        if (FAILED(CreateQuery(&q.Q, D3D_QUERY_OCCLUSION)))
        {
            if ((RHost().Frame().dwFrame % 40) == 0)
                Msg(" RENDER [Warning]: Too many occlusion queries were issued (>%zu)!!!", sz);
            ID = iInvalidHandle;
            return 0;
        }
        if (sz == used.capacity())
        {
            used.reserve(sz + occq_size_base);
            pool.reserve(sz + occq_size_base);
        }
        pool.emplace(pool.begin(), std::move(q));
    }

    RImplementation.BasicStats.OcclusionQueries++;
    note_device_object(dok_query_begin);
    if (!fids.empty())
    {
        ID = fids.back();
        fids.pop_back();
        used[ID] = std::move(pool.back());
    }
    else
    {
        ID = static_cast<u32>(used.size());
        used.emplace_back(std::move(pool.back()));
    }
    pool.pop_back();
    CHK_DX(BeginQuery(used[ID].Q));

    return used[ID].order;
}
void R_occlusion::occq_end(u32& ID)
{
    if (!enabled || ID == iInvalidHandle)
        return;

    ScopeLock lock{ &render_lock };

    CHK_DX(EndQuery(used[ID].Q));
}
R_occlusion::occq_result R_occlusion::occq_get(u32& ID)
{
    if (!enabled || ID == iInvalidHandle)
        return 0xffffffff;

    ScopeLock lock{ &render_lock };

    occq_result fragments = 0;
    HRESULT hr;
    CTimer T;
    T.Start();
    RImplementation.BasicStats.Wait.Begin();
    while ((hr = GetData(used[ID].Q, &fragments, sizeof(fragments))) == S_FALSE)
    {
        if (!SwitchToThread())
            Sleep(ps_r2_wait_sleep);

        if (T.GetElapsed_ms() > 500)
        {
            fragments = (occq_result)-1; // 0xffffffff;
            break;
        }
    }
    RImplementation.BasicStats.Wait.End();
    if (frame_census::enabled()) // net900: сколько ЦП стоит в ожидании GPU
        frame_census::add_time("occq", "get_wait", u64(T.GetElapsed_sec() * 1e9));

    if (0 == fragments)
        RImplementation.BasicStats.OcclusionCulled++;

    // insert into pool (sorting in decreasing order)
    Query& Q = used[ID];
    if (pool.empty())
        pool.emplace_back(Q);
    else
    {
        int it = int(pool.size()) - 1;
        while ((it >= 0) && (pool[it].order < Q.order))
            it--;
        pool.emplace(pool.begin() + it + 1, std::move(Q));
    }

    note_device_object(dok_query_get);

    // remove from used and shrink as nesessary
    used[ID].Q = 0;
    fids.emplace_back(ID);
    ID = 0;
    return fragments;
}

bool R_occlusion::occq_try(u32& ID, occq_result& out)
{
    if (!enabled || ID == iInvalidHandle)
    {
        out = 0xffffffff;
        return true;
    }
    {
        ScopeLock lock{ &render_lock };
        occq_result fragments = 0;
        const HRESULT hr = GetData(used[ID].Q, &fragments, sizeof(fragments));
        if (hr == S_FALSE)
        {
            if (frame_census::enabled())
                frame_census::add_count("occq", "try_not_ready", 1);
            return false;
        }
        if (frame_census::enabled())
            frame_census::add_count("occq", "try_ready", 1);
    }
    out = occq_get(ID); // готов - GetData сразу вернёт тот же результат; возврат в пул - общий
    return true;
}

void R_occlusion::occq_cancel(u32& ID)
{
    if (!enabled || ID == iInvalidHandle)
        return;

    ScopeLock lock{ &render_lock };

    if (ID >= used.size() || !used[ID].Q)
    {
        // the pool has already been destroyed, or the id is stale
        ID = 0;
        return;
    }

    // The result is deliberately not read: GetData would spin on D3D11 and
    // block outright on GL. Both APIs allow the object to be begun again with
    // the previous result simply discarded - which is what we want here.
    Query& Q = used[ID];
    // insert at the front - such a query is reused last, so the GPU gets the
    // maximum time before the object is begun again
    pool.emplace(pool.begin(), std::move(Q));

    note_device_object(dok_query_get);
    note_device_object(dok_query_cancel);

    used[ID].Q = 0;
    fids.emplace_back(ID);
    ID = 0;
}
} // namespace xray::render::RENDER_NAMESPACE
