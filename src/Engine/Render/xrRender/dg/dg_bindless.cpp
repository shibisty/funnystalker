// net888 (GD2.3, doc/gpu_driven_plan.md §3b): bindless-материалы статики. Общая сигнатура (индекс привязки 1) -
// таблица текстур g_tex[] (runtime-массив, MUTABLE: слоты только дописываются, перезаписи нет - кадры в полёте
// не видят чужих текстур) и таблица материалов g_mat (StructuredBuffer, 64 байта на материал). Движок (r2_loader,
// GdMaterials) регистрирует виды текстур и шлёт таблицу материалов; шейдеры и путь рисования - следующими шагами.
// Без предкомпилированного заголовка - как dg_pso.cpp.
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include <d3d11.h>
#include <d3d12.h>
#include "Engine/Render/xrRender/rhi/RhiTypes.h"

#undef VERIFY // как dg_pso.cpp: у Diligent свой VERIFY

#include "RenderDevice.h"
#include "DeviceContext.h"
#include "PipelineResourceSignature.h"
#include "ShaderResourceBinding.h"
#include "Buffer.h"
#include "BufferView.h"
#include "TextureView.h"
#include "Texture.h"
#include "RefCntAutoPtr.hpp"

#include "dg_diligent.h"
#include "dg_internal.h"

#include <mutex>
#include <vector>
#include <unordered_map>

using namespace Diligent;

namespace xray::render::dg
{
namespace
{
constexpr Uint32 kBindlessSlots = 16384;
std::mutex g_bl_lock;
RefCntAutoPtr<IPipelineResourceSignature> g_bl_sig;
RefCntAutoPtr<IShaderResourceBinding> g_bl_srb;
RefCntAutoPtr<IBuffer> g_bl_mat;
Uint32 g_bl_mat_cap = 0;
std::unordered_map<ITextureView*, Uint32> g_bl_slots;
std::vector<RefCntAutoPtr<ITextureView>> g_bl_views; // слот -> вид (держим ссылку: слот не перезаписывается)
bool g_bl_failed = false;
BindlessStats g_bl_stats{};

bool bl_init() // под g_bl_lock
{
    if (g_bl_sig || g_bl_failed)
        return bool(g_bl_sig);
    IRenderDevice* dev = diligent_device();
    g_bl_failed = true;
    if (!dev || api_d3d11() || dev->GetDeviceInfo().Features.BindlessResources != DEVICE_FEATURE_STATE_ENABLED)
        return false;
    const SHADER_TYPE stages = SHADER_TYPE_VERTEX | SHADER_TYPE_PIXEL;
    PipelineResourceDesc res[] = {
        {stages, "g_tex", kBindlessSlots, SHADER_RESOURCE_TYPE_TEXTURE_SRV, SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE,
            PIPELINE_RESOURCE_FLAG_RUNTIME_ARRAY},
        {stages, "g_mat", 1, SHADER_RESOURCE_TYPE_BUFFER_SRV, SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE,
            PIPELINE_RESOURCE_FLAG_NONE},
        // net899 (GD5): данные деревьев (StructuredBuffer, 96 байт на дерево) - номер из StartInstanceLocation
        {SHADER_TYPE_VERTEX, "g_tree", 1, SHADER_RESOURCE_TYPE_BUFFER_SRV, SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE,
            PIPELINE_RESOURCE_FLAG_NONE},
    };
    PipelineResourceSignatureDesc sd;
    sd.Name = "dg bindless (GD2.3)";
    sd.Resources = res;
    sd.NumResources = _countof(res);
    sd.BindingIndex = 1;
    dev->CreatePipelineResourceSignature(sd, &g_bl_sig);
    if (!g_bl_sig)
    {
        Msg("! dg: bindless signature rejected by Diligent - GD2.3 off");
        return false;
    }
    g_bl_sig->CreateShaderResourceBinding(&g_bl_srb, true);
    if (!g_bl_srb)
    {
        g_bl_sig.Release();
        Msg("! dg: bindless SRB not created - GD2.3 off");
        return false;
    }
    g_bl_failed = false;
    Msg("* dg: bindless table ready (%u texture slots)", kBindlessSlots);
    return true;
}
} // namespace

bool bindless_supported()
{
    std::lock_guard<std::mutex> l(g_bl_lock);
    return bl_init();
}

unsigned bindless_texture_slot(Diligent::ITextureView* view)
{
    if (!view)
        return ~0u;
    std::lock_guard<std::mutex> l(g_bl_lock);
    if (!bl_init())
        return ~0u;
    const auto it = g_bl_slots.find(view);
    if (it != g_bl_slots.end())
        return it->second;
    const Uint32 slot = Uint32(g_bl_views.size());
    if (slot >= kBindlessSlots)
        return ~0u;
    IShaderResourceVariable* var = g_bl_srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex");
    if (!var)
        var = g_bl_srb->GetVariableByName(SHADER_TYPE_VERTEX, "g_tex");
    if (!var)
        return ~0u;
    // net889: таблица коммитится без переходов - текстура должна уже быть для чтения шейдером
    if (ITexture* tex = view->GetTexture())
        if (tex->GetState() != RESOURCE_STATE_UNKNOWN && (tex->GetState() & RESOURCE_STATE_SHADER_RESOURCE) == 0)
            if (IDeviceContext* ctx = diligent_context())
            {
                state_foreign();
                StateTransitionDesc b{tex, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
                    STATE_TRANSITION_FLAG_UPDATE_STATE};
                ctx->TransitionResourceStates(1, &b);
            }
    IDeviceObject* obj = view;
    var->SetArray(&obj, slot, 1, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE); // после bindless_reset - те же слоты
    g_bl_views.emplace_back(view);
    g_bl_slots.emplace(view, slot);
    ++g_bl_stats.slots;
    return slot;
}

bool bindless_upload_materials(const BindlessMaterial* m, unsigned count)
{
    if (!m || !count)
        return false;
    std::lock_guard<std::mutex> l(g_bl_lock);
    if (!bl_init())
        return false;
    IRenderDevice* dev = diligent_device();
    IDeviceContext* ctx = diligent_context();
    if (!dev || !ctx)
        return false;
    if (count > g_bl_mat_cap)
    {
        g_bl_mat.Release();
        BufferDesc d;
        d.Name = "dg bindless materials";
        d.Size = Uint64(count) * sizeof(BindlessMaterial);
        d.Usage = USAGE_DEFAULT;
        d.BindFlags = BIND_SHADER_RESOURCE;
        d.Mode = BUFFER_MODE_STRUCTURED;
        d.ElementByteStride = sizeof(BindlessMaterial);
        dev->CreateBuffer(d, nullptr, &g_bl_mat);
        if (!g_bl_mat)
        {
            Msg("! dg: bindless material buffer (%u) not created", count);
            g_bl_mat_cap = 0;
            return false;
        }
        g_bl_mat_cap = count;
        // новый буфер - в SRB (MUTABLE: до первого использования в кадре; таблица шлётся при загрузке и редко)
        if (IShaderResourceVariable* var = g_bl_srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_mat"))
            var->Set(g_bl_mat->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
        else if (IShaderResourceVariable* vv = g_bl_srb->GetVariableByName(SHADER_TYPE_VERTEX, "g_mat"))
            vv->Set(g_bl_mat->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    }
    state_foreign();
    ctx->UpdateBuffer(g_bl_mat, 0, Uint64(count) * sizeof(BindlessMaterial), m, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    StateTransitionDesc b{g_bl_mat, RESOURCE_STATE_UNKNOWN, RESOURCE_STATE_SHADER_RESOURCE,
        STATE_TRANSITION_FLAG_UPDATE_STATE}; // net889: таблица коммитится без переходов
    ctx->TransitionResourceStates(1, &b);
    g_bl_stats.materials = count;
    ++g_bl_stats.uploads;
    return true;
}

bool bindless_set_trees(Diligent::IBufferView* view) // net899 (GD5): при загрузке уровня (GPU простаивает)
{
    if (!view)
        return false;
    std::lock_guard<std::mutex> l(g_bl_lock);
    if (!bl_init())
        return false;
    IShaderResourceVariable* var = g_bl_srb->GetVariableByName(SHADER_TYPE_VERTEX, "g_tree");
    if (!var)
        return false;
    var->Set(view, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    return true;
}
BindlessStats bindless_stats()
{
    std::lock_guard<std::mutex> l(g_bl_lock);
    return g_bl_stats;
}

Diligent::IPipelineResourceSignature* bindless_signature()
{
    std::lock_guard<std::mutex> l(g_bl_lock);
    return g_bl_sig;
}

Diligent::IShaderResourceBinding* bindless_srb()
{
    std::lock_guard<std::mutex> l(g_bl_lock);
    return g_bl_srb;
}

void bindless_reset() // смена уровня: слоты и таблица заново (GPU при загрузке уровня простаивает)
{
    std::lock_guard<std::mutex> l(g_bl_lock);
    g_bl_slots.clear();
    g_bl_views.clear();
    g_bl_stats.slots = 0;
    g_bl_stats.materials = 0;
}

void bindless_release()
{
    std::lock_guard<std::mutex> l(g_bl_lock);
    g_bl_slots.clear();
    g_bl_views.clear();
    g_bl_mat.Release();
    g_bl_mat_cap = 0;
    g_bl_srb.Release();
    g_bl_sig.Release();
    g_bl_failed = false;
    g_bl_stats = {};
}
} // namespace xray::render::dg
