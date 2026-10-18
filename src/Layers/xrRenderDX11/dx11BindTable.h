#pragma once
// net820 (A3.5.2.5): таблица привязок контекстов движка для SRB Diligent (dg_diligent.h: dg::BindTable). Каждое родное
// XSSetShaderResources / XSSetConstantBuffers / XSSetSamplers движка отмечается здесь (bind_note_*); таблица держит
// ссылки на объекты - SRB берёт их отсюда, и позже (A3.5.2.5 шаг 3) родные вызовы можно будет не делать.
// Только модуль DG; в остальных - пустые функции.
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_diligent.h"
#endif

namespace xray::render
{
enum bind_stage : unsigned
{
    bs_vs,
    bs_ps,
    bs_gs,
    bs_hs,
    bs_ds,
    bs_cs,
};

#ifdef XR_RENDER_DG
inline dg::BindTable g_dg_binds[R__NUM_CONTEXTS];

template <typename T>
inline bool bind_note_put(T** dst, unsigned cap, unsigned start, unsigned n, T* const* src, unsigned* hw = nullptr)
{
    bool changed = false; // net878
    for (unsigned i = 0; i < n && start + i < cap; ++i)
    {
        T* v = src ? src[i] : nullptr;
        T*& d = dst[start + i];
        if (v && hw && start + i + 1 > *hw)
            *hw = start + i + 1; // net821
        if (d == v)
            continue;
        rhi::add_ref(v); // net843: и объекты Diligent (сэмплеры)
        rhi::release(d);
        d = v;
        changed = true;
    }
    return changed;
}

// net821: делать ли родной XSSet* движка. net850: в модуле DG - никогда (ресурсы ставит только SRB Diligent из таблицы)
inline constexpr bool bind_native(unsigned, rhi::Context*) { return false; }
inline void bind_note_srv(unsigned ctx, unsigned stage, unsigned start, unsigned n, rhi::SRV* const* v)
{
    if (ctx < R__NUM_CONTEXTS && stage < dg::BindTable::stages)
        if (bind_note_put(g_dg_binds[ctx].srv[stage], dg::BindTable::srvs, start, n, v, &g_dg_binds[ctx].hw_srv[stage]))
            ++g_dg_binds[ctx].version; // net878
}
// net847: вид буфера прохода (трава GPU t8/t9) - своя строка таблицы (в Diligent вид буфера - не вид текстуры)
inline void bind_note_bsrv(unsigned ctx, unsigned stage, unsigned start, unsigned n, rhi::BufferSRV* const* v)
{
    if (ctx < R__NUM_CONTEXTS && stage < dg::BindTable::stages)
        if (bind_note_put(g_dg_binds[ctx].bsrv[stage], dg::BindTable::srvs, start, n, v))
            ++g_dg_binds[ctx].version; // net878
}
inline void bind_note_cb(unsigned ctx, unsigned stage, unsigned start, unsigned n, rhi::Buffer* const* b)
{
    if (ctx < R__NUM_CONTEXTS && stage < dg::BindTable::stages)
        if (bind_note_put(g_dg_binds[ctx].cb[stage], dg::BindTable::cbs, start, n, b, &g_dg_binds[ctx].hw_cb[stage]))
            ++g_dg_binds[ctx].version; // net878
}
inline void bind_note_smp(unsigned ctx, unsigned stage, unsigned start, unsigned n, rhi::SamplerState* const* s)
{
    if (ctx < R__NUM_CONTEXTS && stage < dg::BindTable::stages)
        if (bind_note_put(g_dg_binds[ctx].smp[stage], dg::BindTable::samplers, start, n, s, &g_dg_binds[ctx].hw_smp[stage]))
            ++g_dg_binds[ctx].version; // net878
}
// net824: UAV вычислительной стадии - родной вызов всегда (снять UAV до чтения ресурса как SRV; Diligent его не
// снимает) и отметка в таблице (SRB вычислений берёт UAV отсюда)
inline void bind_set_cs_uav(unsigned ctx, rhi::Context* c, unsigned start, unsigned n,
    rhi::UAV* const* u, const UINT* counts)
{
    dg::hazard_cs_uav(c, start, n, u, counts); // net846: снятие UAV - забота бэкенда (D3D11), не движка
    if (ctx < R__NUM_CONTEXTS)
        if (bind_note_put(g_dg_binds[ctx].uav, dg::BindTable::uavs, start, n, u))
            ++g_dg_binds[ctx].version; // net878
}
// net824: SRV вычислительной стадии - снять родным вызовом всегда (после Dispatch), отметить в таблице
inline void bind_set_cs_srv(unsigned ctx, rhi::Context* c, unsigned start, unsigned n,
    rhi::SRV* const* v)
{
    dg::hazard_srv(c, 5, start, n, v); // net846
    bind_note_srv(ctx, bs_cs, start, n, v);
}
// net824 (A3.5.2.6): цели, очистки, копии - контекстом Diligent при r_pso_draw 7; иначе (или вид/текстура не из
// реестра) - родной вызов
inline bool dg_set_targets(rhi::Context* c, rhi::RTV* const* rt, unsigned n, rhi::DSV* zb)
{
    return dg::pso_set_targets(c, rt, n, zb);
}
// net846 (A3.5.4.3e): только контекст Diligent - родного запасного пути нет (отказ - счётчик «/ N» в итоге)
inline void dg_clear_rt(rhi::Context* c, rhi::RTV* rt, const float* rgba)
{
    (void)dg::pso_clear_rt(c, rt, rgba);
}
inline void dg_clear_zb(rhi::Context* c, rhi::DSV* zb, UINT flags, float depth, u8 stencil)
{
    (void)dg::pso_clear_zb(c, zb, (flags & rhi::CLEAR_DEPTH) != 0, (flags & rhi::CLEAR_STENCIL) != 0, depth, stencil);
}
inline void dg_copy_resource(rhi::Context* c, rhi::Resource* dst, rhi::Resource* src)
{
    (void)dg::pso_copy_resource(c, dst, src);
}
inline void dg_copy_region(rhi::Context* c, rhi::Resource* dst, UINT dst_sub, UINT x, UINT y, UINT z,
    rhi::Resource* src, UINT src_sub, const rhi::Box* box) // net858
{
    (void)dg::pso_copy_region(c, dst, dst_sub, x, y, z, src, src_sub, box);
}
inline void dg_resolve(rhi::Context* c, rhi::Resource* dst, UINT dst_sub, rhi::Resource* src, UINT src_sub,
    DXGI_FORMAT fmt)
{
    (void)dg::pso_resolve(c, dst, dst_sub, src, src_sub, int(fmt));
}
// net846: снять цели (перед тем как цель станет входом) - контекстом Diligent
inline void dg_unbind_targets(rhi::Context* c)
{
    dg::pso_unbind_targets(c);
}
// net836 (A3.5.3.5f): Map/Unmap текстуры (подресурс 0) - контекстом Diligent при r_pso_draw 7; true - через Diligent
// (тем же путём - dg_unmap_texture)
inline bool dg_map_texture(rhi::Context* c, rhi::Resource* r, rhi::Map map, rhi::MappedSubresource& out) // net858
{
    unsigned pitch = 0;
    if (map == rhi::MAP_WRITE_DISCARD || map == rhi::MAP_READ)
        if (void* p = dg::map_texture(c, r, map == rhi::MAP_READ, pitch))
        {
            out.pData = p;
            out.RowPitch = pitch;
            out.DepthPitch = 0;
            return true;
        }
    out.pData = nullptr; // net846: родного Map нет
    return false;
}
// net928: чтение без ожидания GPU (готовность - по забору у вызывающего)
inline bool dg_map_texture_ready(rhi::Context* c, rhi::Resource* r, rhi::MappedSubresource& out)
{
    unsigned pitch = 0;
    if (void* p = dg::map_texture_ready(c, r, pitch))
    {
        out.pData = p;
        out.RowPitch = pitch;
        out.DepthPitch = 0;
        return true;
    }
    out.pData = nullptr;
    return false;
}
inline void dg_unmap_texture(rhi::Context* c, rhi::Resource* r, bool via_dg)
{
    if (via_dg)
        dg::unmap_texture(c, r);
}
// конец устройства: отпустить ссылки таблицы
inline void bind_tables_release()
{
    for (auto& t : g_dg_binds)
    {
        ++t.version; // net878
        bind_note_put<rhi::UAV>(t.uav, dg::BindTable::uavs, 0, dg::BindTable::uavs, nullptr); // net824
        for (unsigned s = 0; s < dg::BindTable::stages; ++s)
        {
            bind_note_put<rhi::SRV>(t.srv[s], dg::BindTable::srvs, 0, dg::BindTable::srvs, nullptr);
            bind_note_put<rhi::BufferSRV>(t.bsrv[s], dg::BindTable::srvs, 0, dg::BindTable::srvs, nullptr); // net847
            bind_note_put<rhi::Buffer>(t.cb[s], dg::BindTable::cbs, 0, dg::BindTable::cbs, nullptr);
            bind_note_put<rhi::SamplerState>(t.smp[s], dg::BindTable::samplers, 0, dg::BindTable::samplers, nullptr);
        }
    }
}
inline const dg::BindTable* bind_table(unsigned ctx) { return ctx < R__NUM_CONTEXTS ? &g_dg_binds[ctx] : nullptr; }
#else
inline bool bind_native(unsigned, rhi::Context*) { return true; }
inline void bind_flush_if_suppressed(unsigned, rhi::Context*) {}
inline void bind_note_srv(unsigned, unsigned, unsigned, unsigned, rhi::SRV* const*) {}
inline void bind_note_cb(unsigned, unsigned, unsigned, unsigned, rhi::Buffer* const*) {}
inline void bind_note_smp(unsigned, unsigned, unsigned, unsigned, rhi::SamplerState* const*) {}
inline void bind_tables_release() {}
inline void bind_set_cs_uav(unsigned, rhi::Context* c, unsigned start, unsigned n,
    rhi::UAV* const* u, const UINT* counts)
{
    c->CSSetUnorderedAccessViews(start, n, u, counts);
}
inline void bind_set_cs_srv(unsigned, rhi::Context* c, unsigned start, unsigned n, rhi::SRV* const* v)
{
    c->CSSetShaderResources(start, n, v);
}
inline bool dg_set_targets(rhi::Context*, rhi::RTV* const*, unsigned, rhi::DSV*) { return false; }
inline bool dg_map_texture(rhi::Context* c, rhi::Resource* r, D3D11_MAP map, D3D11_MAPPED_SUBRESOURCE& out)
{
    if (FAILED(c->Map(r, 0, map, 0, &out)))
        out.pData = nullptr;
    return false;
}
inline void dg_unmap_texture(rhi::Context* c, rhi::Resource* r, bool) { c->Unmap(r, 0); }
inline void dg_clear_rt(rhi::Context* c, rhi::RTV* rt, const float* rgba) { c->ClearRenderTargetView(rt, rgba); }
inline void dg_clear_zb(rhi::Context* c, rhi::DSV* zb, UINT flags, float depth, u8 stencil)
{
    c->ClearDepthStencilView(zb, flags, depth, stencil);
}
inline void dg_copy_resource(rhi::Context* c, rhi::Resource* dst, rhi::Resource* src) { c->CopyResource(dst, src); }
inline void dg_copy_region(rhi::Context* c, rhi::Resource* dst, UINT dst_sub, UINT x, UINT y, UINT z,
    rhi::Resource* src, UINT src_sub, const D3D11_BOX* box)
{
    c->CopySubresourceRegion(dst, dst_sub, x, y, z, src, src_sub, box);
}
inline void dg_resolve(rhi::Context* c, rhi::Resource* dst, UINT dst_sub, rhi::Resource* src, UINT src_sub,
    DXGI_FORMAT fmt)
{
    c->ResolveSubresource(dst, dst_sub, src, src_sub, fmt);
}
inline void dg_unbind_targets(rhi::Context* c) { c->OMSetRenderTargets(0, 0, 0); } // net846
#endif
} // namespace xray::render
