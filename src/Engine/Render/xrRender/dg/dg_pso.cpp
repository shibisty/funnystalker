// net805 (A3.5.2.1, doc/architecture_plan.md): теневой кэш PSO - см. dg_diligent.h (PsoState).
// Перепись net800 дала 289 наборов состояний на сессию: строим объект конвейера Diligent на каждый новый набор
// прямо из состояния D3D11 и ничего им не рисуем. Что проверяем: каждый набор игры переводится (шейдеры есть у
// Diligent, входной формат и форматы целей знакомы, Diligent принимает описание); сколько стоит создание. Кэш -
// заготовка A3.5.2.2 (CBackend рисует через PSO и SRB).
// Без предкомпилированного заголовка - как dg_diligent.cpp.
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include <d3d11.h>
#include <d3d11_1.h>
#include <d3d12.h> // net852: форматы бэкенда D3D12
#include "Core/xrCore/frame_census.h" // net876: цена вызова рисования
#include <d3dcompiler.h> // net809: отражение шейдера - регистры ресурсов
#include "Engine/Render/xrRender/rhi/RhiTypes.h" // net843: rhi::StateObject (описания состояний движка)

#undef VERIFY
#include "RenderDevice.h"
#include "PipelineResourceSignature.h"
#include "RefCntAutoPtr.hpp"
#include "PipelineStateD3D11.h" // net810: объекты D3D11 у PSO
#include "TextureViewD3D11.h" // net847: родные виды для снятия опасностей D3D11
#include "TextureD3D11.h"
#include "BufferViewD3D11.h"
#include "DeviceContextD3D11.h" // net811: ForgetCachedState
#include "CommandList.h" // net848: списки команд отложенных контекстов
#include "dg_buffers.h" // net814: IBuffer родного буфера
#include "dg_textures.h" // net816: ITextureView родного вида
#include "ShaderResourceBinding.h"
#include "ShaderD3D.h" // net859: регистры HLSL у шейдеров DXIL
#include "DeviceContextD3D12.h" // net866: барьеры отложенных списков D3D12 - свои
#include "TextureD3D12.h"
#include "BufferD3D12.h"

#include "dg_diligent.h"
#include "dg_internal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <type_traits>
#include <shared_mutex> // net832
#include <cstring>

namespace xray::render::dg
{
namespace
{
using namespace Diligent;

// net816: ресурс сигнатуры (без заглушек) - что SRB берёт из привязок движка: стадия, диапазон, регистр, имя
struct BindRes
{
    SHADER_TYPE stage{};
    int range{};
    UINT reg{}, count{};
    std::string name;
};

struct PsoEntry
{
    RefCntAutoPtr<IPipelineState> pso; // пусто - не построился (повторно не пробуем)
    // net816 (A3.5.2.5): сигнатура (исходные регистры), её ресурсы и SRB - свой на каждый контекст Diligent (отложенные
    // рисуют одновременно; SRB держит ресурсы до вызова)
    RefCntAutoPtr<IPipelineResourceSignature> sig;
    std::vector<BindRes> res;
    std::vector<RefCntAutoPtr<IShaderResourceBinding>> srb;
    std::vector<std::vector<IShaderResourceVariable*>> vars;
    // net822: что стояло в SRB этого контекста в прошлый раз (родные объекты по порядку ресурсов) - совпало, SRB не
    // трогаем (объекты в SRB держатся им же - адреса не уходят другим)
    std::vector<std::vector<const void*>> memo;
    std::vector<unsigned long long> memo_ver; // net878: поколение таблицы при memo (0 - нет)
    // net866: ресурсы SRB этого контекста ({объект, текстура?}, состояние) - учёт состояний отложенного списка D3D12
    std::vector<std::vector<std::pair<std::pair<IDeviceObject*, bool>, RESOURCE_STATE>>> uses;
    IShader* shaders[6]{}; // net844
    bool other_slots{}; // net814: входной формат берёт и слоты кроме 0 - движок ставит их сам, рисуем по-старому
    bool bindless{}; // net889 (GD2.3): шейдеры берут g_tex/g_mat - вторая сигнатура (dg_bindless.cpp)
};

struct DrawStats
{
    std::atomic<u64> applied{}, no_pso{}; // net850: режимы 1-6 r_pso_draw сняты
    u64 dg_draws{}, no_buffer{}, slots{}; // net814: вызовов рисования контекстом Diligent; буфер не из реестра; слоты >0
    u64 srb_commits{}, res_cb{}, res_view{}, res_sampler{}, res_other{}; // net816: SRB; отказы по виду ресурса
    u64 view_buffer{}, view_notex{}, view_desc{}; // net817: отказы видов - вид буфера, текстура не в реестре, описание
    std::atomic<u64> srb_reused{}; // net822: SRB без перезаписи (те же объекты)
    // net876: тот же SRB с теми же объектами и тот же PSO, что у прошлого вызова этого контекста (коммит лишний,
    // если между ними состояние контекста никто не трогал)
    std::atomic<u64> srb_same_as_last{};
};
// net876: замер пути вызова рисования - каждый 8-й вызов потока (время частей, мкс на вызов) и счётчики за кадр
thread_local bool t_draw_sample = false;
thread_local u64 t_commit_ns = 0;
struct DrawLast
{
    IDeviceContext* ctx{};
    IPipelineState* pso{};
    IShaderResourceBinding* srb{};
};
thread_local DrawLast t_draw_last;
// net877: поколение состояния контекстов - растёт при любом изменении мимо пути вызова рисования (state_foreign)
std::atomic<unsigned> g_state_gen{1};
// net877: -dg_no_draw_skip - без пропуска повторов PSO / буферов / SRB (сравнение)
bool draw_skip_on()
{
    static const bool on = strstr(Core.Params, "-dg_no_draw_skip") == nullptr;
    return on;
}
// net824 (A3.5.2.6): косвенные вызовы, вычисления, цели, очистки, копии - через контекст Diligent / движком
struct ExtraStats
{
    std::atomic<u64> indirect{}, indirect_native{};
    std::atomic<u64> dispatch{}, dispatch_native{};
    std::atomic<u64> targets{}, targets_native{};
    std::atomic<u64> clears{}, clears_native{};
    std::atomic<u64> copies{}, copies_native{};
    std::atomic<u64> res_uav{}, res_native_obj{}; // отказ UAV; ресурс взят из реестра объектов проходов
    std::atomic<u64> maps{}, maps_native{}; // net828: Map/Unmap буферов движка
};
ExtraStats g_extra;
std::atomic<u64> g_desc_hits{}; // PSO: описание из объекта состояния движка
// net843 (A3.5.4.3): объект состояния движка - rhi::StateObject<D> (RhiTypes.h), описание - в нём самом
template <class D>
void desc_for_pso(state_kind k, const void* obj, D& d)
{
    (void)k;
    d = static_cast<const xray::render::rhi::StateObject<D>*>(obj)->desc();
    ++g_desc_hits;
}
// net822: поколение кэша PSO - растёт при любом удалении записей (вытеснение, сброс): потоковые кэши указателей
std::atomic<unsigned> g_cache_gen{1};
// net851: область вывода и обрезка контекста движка (по номеру контекста Diligent) - вернуть после SetRenderTargets
// не-D3D11 (Diligent сбрасывает область вывода на размер цели; на D3D11 - SetRenderTargetsKeepViewport)
struct CtxRaster
{
    Viewport vp{};
    Uint32 vp_w{}, vp_h{};
    bool has_vp{};
    Rect sc{};
    Uint32 sc_w{}, sc_h{};
    bool has_sc{};
};
constexpr size_t kMaxCtx = 16; // контекстов Diligent (немедленный + отложенные) - SRB на каждый, без resize на ходу
CtxRaster g_raster[kMaxCtx]; // net851
// net852: запись потоков движка (D3D12/Vulkan) до unmap_stream
std::mutex g_stream_lock;
std::unordered_map<IBuffer*, std::vector<unsigned char>> g_stream_mem;
// net855: буферы потоков движка (D3D12/Vulkan). Пишет только немедленный контекст (UpdateBuffer и переход обратно в
// состояние чтения), отложенные контексты ставят их без переходов: иначе состояние в Diligent меняют оба потока, а
// списки исполняются не в порядке записи (слой D3D12: "Before state COPY_DEST ... does not match")
constexpr size_t kMaxStreams = 16;
std::atomic<IBuffer*> g_streams[kMaxStreams];
std::atomic<u64> g_stream_deferred_unmap{}; // запись потока не немедленным контекстом (не ожидается)
std::atomic<u64> g_extra_pending_targets{}; // net855: переходов целей отложенных списков немедленным контекстом
bool is_stream(IBuffer* b)
{
    if (!b)
        return false;
    for (const auto& s : g_streams)
    {
        IBuffer* v = s.load(std::memory_order_acquire);
        if (!v)
            return false;
        if (v == b)
            return true;
    }
    return false;
}
void stream_register(IBuffer* b) // под g_stream_lock
{
    for (auto& s : g_streams)
    {
        IBuffer* v = s.load(std::memory_order_relaxed);
        if (v == b)
            return;
        if (!v)
        {
            s.store(b, std::memory_order_release);
            return;
        }
    }
}
// net855/866: состояния ресурсов в отложенном списке (D3D12/Vulkan) - свои, по списку. Отслеживаемое состояние
// Diligent общее на все контексты: переходы при записи из нескольких потоков не сходятся с порядком исполнения
// (rt_smap_depth: каскады пишет воркер, читает основной поток; net865 - 51281 ошибка kind 527). Поэтому в отложенном
// списке переходов Diligent нет (режим NONE): первое использование ресурса в списке запоминается (first), смена
// состояния внутри списка - свой барьер D3D12 из известного состояния списка (cur). Перед исполнением списка
// немедленный контекст ставит ресурс в first (свой барьер из отслеживаемого), после - отслеживаемое = cur.
struct ListUse
{
    RefCntAutoPtr<IDeviceObject> obj;
    ID3D12Resource* res{};
    bool tex{};
    RESOURCE_STATE first{};
    RESOURCE_STATE cur{};
};
struct ListUses
{
    std::vector<ListUse> v;
    std::unordered_map<IDeviceObject*, size_t> at;
    void clear()
    {
        v.clear();
        at.clear();
    }
};
ListUses g_list_uses[kMaxCtx];
std::atomic<u64> g_list_barriers{}; // net866: барьеров внутри отложенных списков
std::atomic<u64> g_list_untracked{}; // net866: ресурс без отслеживаемого состояния - перед списком не ставится
RESOURCE_STATE_TRANSITION_MODE tm();
// net855: трассировка состояний цели по имени (-dg_state_trace <часть имени>), первые 96 событий
std::atomic<int> g_trace_left{96};
const char* trace_filter()
{
    static const std::string f = [] {
        const char* p = strstr(Core.Params, "-dg_state_trace ");
        if (!p)
            return std::string();
        p += 16;
        std::string s;
        while (*p && *p != ' ')
            s += *p++;
        return s;
    }();
    return f.empty() ? nullptr : f.c_str();
}
void trace_state(const char* where, IDeviceContext* ctx, ITexture* t, int want)
{
    const char* f = trace_filter();
    if (!f || !t || !t->GetDesc().Name || !strstr(t->GetDesc().Name, f))
        return;
    if (g_trace_left.fetch_sub(1) <= 0)
        return;
    Msg("~ dg: state %s ctx %d%s '%s' tracked 0x%X want 0x%X", where, ctx ? diligent_context_index(ctx) : -1,
        ctx && ctx->GetDesc().IsDeferred ? " (deferred)" : "", t->GetDesc().Name, unsigned(t->GetState()),
        unsigned(want));
}
// net866: состояние Diligent -> D3D12 (только те, что бывают у ресурсов движка)
D3D12_RESOURCE_STATES d3d12_state(RESOURCE_STATE s)
{
    int r = 0;
    if (s & (RESOURCE_STATE_VERTEX_BUFFER | RESOURCE_STATE_CONSTANT_BUFFER))
        r |= D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    if (s & RESOURCE_STATE_INDEX_BUFFER)
        r |= D3D12_RESOURCE_STATE_INDEX_BUFFER;
    if (s & RESOURCE_STATE_RENDER_TARGET)
        r |= D3D12_RESOURCE_STATE_RENDER_TARGET;
    if (s & RESOURCE_STATE_UNORDERED_ACCESS)
        r |= D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    if (s & RESOURCE_STATE_DEPTH_WRITE)
        r |= D3D12_RESOURCE_STATE_DEPTH_WRITE;
    if (s & RESOURCE_STATE_DEPTH_READ)
        r |= D3D12_RESOURCE_STATE_DEPTH_READ;
    if (s & RESOURCE_STATE_SHADER_RESOURCE)
        r |= D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    if (s & RESOURCE_STATE_INDIRECT_ARGUMENT)
        r |= D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
    if (s & RESOURCE_STATE_COPY_DEST)
        r |= D3D12_RESOURCE_STATE_COPY_DEST;
    if (s & RESOURCE_STATE_COPY_SOURCE)
        r |= D3D12_RESOURCE_STATE_COPY_SOURCE;
    if (s & RESOURCE_STATE_RESOLVE_DEST)
        r |= D3D12_RESOURCE_STATE_RESOLVE_DEST;
    if (s & RESOURCE_STATE_RESOLVE_SOURCE)
        r |= D3D12_RESOURCE_STATE_RESOLVE_SOURCE;
    return D3D12_RESOURCE_STATES(r);
}

constexpr int kReadStates = RESOURCE_STATE_GENERIC_READ | RESOURCE_STATE_DEPTH_READ;
bool read_only(RESOURCE_STATE s) { return s != RESOURCE_STATE_UNKNOWN && (int(s) & ~kReadStates) == 0; }

// net866: барьер D3D12 в список контекста (переход или UAV)
void native_barrier(IDeviceContext* ctx, ID3D12Resource* res, RESOURCE_STATE from, RESOURCE_STATE to)
{
    RefCntAutoPtr<IDeviceContextD3D12> c12(ctx, IID_DeviceContextD3D12);
    if (!c12 || !res)
        return;
    D3D12_RESOURCE_BARRIER b{};
    if (from == to)
    {
        if (to != RESOURCE_STATE_UNORDERED_ACCESS)
            return;
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; // UAV -> UAV: доступы по порядку (как Diligent)
        b.UAV.pResource = res;
    }
    else
    {
        const D3D12_RESOURCE_STATES a = d3d12_state(from), z = d3d12_state(to);
        if (a == z)
            return;
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = res;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = a;
        b.Transition.StateAfter = z;
    }
    c12->GetD3D12CommandList()->ResourceBarrier(1, &b);
}

// net866: отложенный список D3D12/Vulkan с переходами Diligent - свой учёт состояний (иначе режим как был)
bool own_states(IDeviceContext* dctx)
{
    return dctx && tm() != RESOURCE_STATE_TRANSITION_MODE_NONE && dctx->GetDesc().IsDeferred;
}
RESOURCE_STATE_TRANSITION_MODE use_tm(IDeviceContext* dctx)
{
    return own_states(dctx) ? RESOURCE_STATE_TRANSITION_MODE_NONE : tm();
}

// net866: ресурс используется отложенным списком в состоянии need
void list_use(IDeviceContext* dctx, IDeviceObject* obj, bool tex, RESOURCE_STATE need)
{
    if (!obj || need == RESOURCE_STATE_UNKNOWN)
        return;
    if (!tex && static_cast<IBuffer*>(obj)->GetDesc().Usage == USAGE_DYNAMIC)
        return; // динамический буфер D3D12 - в куче загрузки, состояний нет
    const int idx = diligent_context_index(dctx);
    if (idx < 0 || size_t(idx) >= kMaxCtx)
        return;
    ListUses& L = g_list_uses[idx];
    const auto it = L.at.find(obj);
    if (it == L.at.end())
    {
        ID3D12Resource* res = nullptr;
        if (tex)
        {
            RefCntAutoPtr<ITextureD3D12> t12(obj, IID_TextureD3D12);
            res = t12 ? t12->GetD3D12Texture() : nullptr;
        }
        else
        {
            RefCntAutoPtr<IBufferD3D12> b12(obj, IID_BufferD3D12);
            Uint64 offset = 0;
            res = b12 ? b12->GetD3D12Buffer(offset, nullptr) : nullptr;
        }
        L.at.emplace(obj, L.v.size());
        L.v.push_back({RefCntAutoPtr<IDeviceObject>(obj), res, tex, need, need});
        return;
    }
    ListUse& u = L.v[it->second];
    if ((u.cur & need) == need && need != RESOURCE_STATE_UNORDERED_ACCESS)
        return;
    const RESOURCE_STATE to = read_only(u.cur) && read_only(need) ? RESOURCE_STATE(u.cur | need) : need;
    native_barrier(dctx, u.res, u.cur, to);
    g_list_barriers.fetch_add(1, std::memory_order_relaxed);
    u.cur = to;
}
void list_use_view(IDeviceContext* dctx, ITextureView* v, RESOURCE_STATE need)
{
    if (v)
        list_use(dctx, v->GetTexture(), true, need);
}

RESOURCE_STATE_TRANSITION_MODE target_tm(IDeviceContext* dctx, ITextureView* const* views, Uint32 n, ITextureView* ds)
{
    const RESOURCE_STATE_TRANSITION_MODE m = tm();
    if (trace_filter()) // net855
    {
        for (Uint32 i = 0; i < n; ++i)
            if (views && views[i])
                trace_state("target", dctx, views[i]->GetTexture(), RESOURCE_STATE_RENDER_TARGET);
        if (ds)
            trace_state("depth", dctx, ds->GetTexture(), RESOURCE_STATE_DEPTH_WRITE);
    }
    if (!own_states(dctx))
        return m;
    for (Uint32 i = 0; i < n; ++i)
        list_use_view(dctx, views[i], RESOURCE_STATE_RENDER_TARGET);
    if (ds)
        list_use_view(dctx, ds, ds->GetDesc().ViewType == TEXTURE_VIEW_READ_ONLY_DEPTH_STENCIL ? RESOURCE_STATE_DEPTH_READ
                                                                                               : RESOURCE_STATE_DEPTH_WRITE);
    return RESOURCE_STATE_TRANSITION_MODE_NONE;
}

RESOURCE_STATE stream_read_state(IBuffer* b)
{
    const Diligent::BIND_FLAGS f = b->GetDesc().BindFlags;
    int st = 0;
    if (f & BIND_VERTEX_BUFFER)
        st |= RESOURCE_STATE_VERTEX_BUFFER;
    if (f & BIND_INDEX_BUFFER)
        st |= RESOURCE_STATE_INDEX_BUFFER;
    return st ? RESOURCE_STATE(st) : RESOURCE_STATE_SHADER_RESOURCE;
}
// net850: рисование через Diligent включено (от подключения устройства до pso_release); режимы r_pso_draw 0-6 сняты
std::atomic<bool> g_draw{};
bool draw_on() { return g_draw.load(std::memory_order_relaxed); }
// net851 (A3.5.4.4b): переходы состояний ресурсов на пути движка - D3D11 без них, D3D12/Vulkan - Diligent отслеживает
std::atomic<int> g_tm{-1};
RESOURCE_STATE_TRANSITION_MODE tm()
{
    int v = g_tm.load(std::memory_order_relaxed);
    if (v < 0)
    {
        v = api_d3d11() ? int(RESOURCE_STATE_TRANSITION_MODE_NONE) : int(RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        g_tm.store(v, std::memory_order_relaxed);
    }
    return static_cast<RESOURCE_STATE_TRANSITION_MODE>(v);
}
DrawStats g_draw_stats;
std::unordered_map<std::string, u64> g_view_fail_names; // net817: какие ресурсы шейдеров не перевелись

struct Stats
{
    u64 notes{}, hits{}, created{}, failed{};
    u64 no_shader{}, bad_layout{}, bad_format{}, rejected{}; // причины отказа
    u64 evicted{};
    double ms_total{}, ms_max{};
};

std::mutex g_lock; // реестр шейдеров и кэш: шейдеры создаются и в потоках загрузки, рисование - и на воркерах
// net844: шейдеры, отпущенные движком, - до конца кадра (снять PSO с ними), со ссылкой движка
std::vector<RefCntAutoPtr<IShader>> g_released_shaders;
std::atomic<bool> g_alive{true};
u64 g_shaders_released{};
std::unordered_map<unsigned long long, PsoEntry> g_cache;
Stats g_stats;
std::vector<std::string> g_fail_notes; // первые причины отказа - в итог

// net1022: отказ PSO - сразу в лог с именами шейдеров (итог печатался только при уничтожении устройства, а вылет
// до него терял причину; тесселяция статики - объекты без PSO не рисуются)
thread_local const PsoState* t_build{};
void fail_note(const char* what)
{
    if (g_fail_notes.size() < 8)
        g_fail_notes.emplace_back(what);
    static std::atomic<int> s_left{32};
    if (s_left.fetch_sub(1) <= 0)
        return;
    const auto nm = [](IShader* sh) { return sh && sh->GetDesc().Name ? sh->GetDesc().Name : "-"; };
    const PsoState* st = t_build;
    if (st)
    {
        Msg("! dg: PSO not built - %s (vs %s | hs %s | ds %s | ps %s; topology %d)", what, nm(st->vs), nm(st->hs),
            nm(st->ds), nm(st->ps), st->topology);
        // net1063: входной формат геометрии этого вызова (имена и смещения) - у отказа «NORMAL/TANGENT/BINORMAL нет в
        // объявлении» видно, какой формат вершин пришёл с шейдером, которому нужна касательная
        if (st->layout && st->layout_count)
        {
            std::string lay;
            for (unsigned i = 0; i < st->layout_count && i < 16; ++i)
                lay += std::string(i ? " " : "") + (st->layout[i].SemanticName ? st->layout[i].SemanticName : "?") +
                    std::to_string(st->layout[i].SemanticIndex) + "@" + std::to_string(st->layout[i].AlignedByteOffset);
            Msg("! dg:   layout (%u): %s | vs name %s", st->layout_count, lay.c_str(),
                st->vs && st->vs->GetDesc().Name ? st->vs->GetDesc().Name : "-");
        }
    }
    else
        Msg("! dg: PSO not built - %s", what);
}

IShader* find_shader(IShader* s) { return s; } // net844: движок держит сам IShader

BLEND_FACTOR blend_factor(int b) // net857: значение rhi::Blend (= D3D11_BLEND)
{
    const int v = int(b);
    if (v >= 1 && v <= 11) // ZERO .. SRC_ALPHA_SAT - тот же порядок
        return static_cast<BLEND_FACTOR>(v);
    if (v >= 14 && v <= 19) // BLEND_FACTOR .. INV_SRC1_ALPHA (у D3D11 12-13 пропущены)
        return static_cast<BLEND_FACTOR>(v - 2);
    return BLEND_FACTOR_UNDEFINED;
}

PRIMITIVE_TOPOLOGY topology(int t)
{
    switch (t)
    {
    case D3D_PRIMITIVE_TOPOLOGY_POINTLIST: return PRIMITIVE_TOPOLOGY_POINT_LIST;
    case D3D_PRIMITIVE_TOPOLOGY_LINELIST: return PRIMITIVE_TOPOLOGY_LINE_LIST;
    case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP: return PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST: return PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP: return PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case D3D_PRIMITIVE_TOPOLOGY_LINELIST_ADJ: return PRIMITIVE_TOPOLOGY_LINE_LIST_ADJ;
    case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ: return PRIMITIVE_TOPOLOGY_LINE_STRIP_ADJ;
    case D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ: return PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_ADJ;
    case D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ: return PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_ADJ;
    default:
        if (t >= D3D_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST && t <= D3D_PRIMITIVE_TOPOLOGY_32_CONTROL_POINT_PATCHLIST)
            return static_cast<PRIMITIVE_TOPOLOGY>(
                PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST + (t - D3D_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST));
        return PRIMITIVE_TOPOLOGY_UNDEFINED;
    }
}

// формат элемента вершины -> тип, число компонент, нормализация (обратное TypeToDXGI_Format Diligent)
// net1133: Vulkan - location входа вершинного шейдера по стандартной семантике D3D (таблица совпадает с Diligent SPIRVShaderResources.cpp)
static unsigned vk_input_location(const char* name, unsigned idx, unsigned fallback)
{
    static const struct { const char* n; unsigned base, count; } T[] = {{"POSITIONT", 0, 1}, {"POSITION", 0, 4}, {"NORMAL", 4, 2}, {"TANGENT", 6, 1},
        {"BINORMAL", 7, 1}, {"COLOR", 8, 2}, {"TEXCOORD", 10, 12}, {"BLENDINDICES", 22, 1}, {"BLENDWEIGHT", 23, 1}, {"PSIZE", 24, 1}, {"FOG", 25, 1}};
    if (!name)
        return fallback;
    if (!_strnicmp(name, "ATTRIB", 6))
        return idx;
    for (const auto& t : T)
        if (!_stricmp(name, t.n) && idx < t.count)
            return t.base + idx;
    return fallback;
}

bool vertex_format(DXGI_FORMAT f, LayoutElement& e)
{
    struct Row { DXGI_FORMAT f; VALUE_TYPE vt; Uint32 n; bool norm; };
    static constexpr Row rows[] = {
        {DXGI_FORMAT_R32_FLOAT, VT_FLOAT32, 1, false}, {DXGI_FORMAT_R32G32_FLOAT, VT_FLOAT32, 2, false},
        {DXGI_FORMAT_R32G32B32_FLOAT, VT_FLOAT32, 3, false}, {DXGI_FORMAT_R32G32B32A32_FLOAT, VT_FLOAT32, 4, false},
        {DXGI_FORMAT_R16G16_FLOAT, VT_FLOAT16, 2, false}, {DXGI_FORMAT_R16G16B16A16_FLOAT, VT_FLOAT16, 4, false},
        {DXGI_FORMAT_R8G8B8A8_UNORM, VT_UINT8, 4, true}, {DXGI_FORMAT_R8G8B8A8_UINT, VT_UINT8, 4, false},
        {DXGI_FORMAT_R8G8B8A8_SNORM, VT_INT8, 4, true}, {DXGI_FORMAT_R8G8B8A8_SINT, VT_INT8, 4, false},
        {DXGI_FORMAT_R16G16_SINT, VT_INT16, 2, false}, {DXGI_FORMAT_R16G16B16A16_SINT, VT_INT16, 4, false},
        {DXGI_FORMAT_R16G16_SNORM, VT_INT16, 2, true}, {DXGI_FORMAT_R16G16B16A16_SNORM, VT_INT16, 4, true},
        {DXGI_FORMAT_R16G16_UNORM, VT_UINT16, 2, true}, {DXGI_FORMAT_R16G16B16A16_UNORM, VT_UINT16, 4, true},
        {DXGI_FORMAT_R16G16_UINT, VT_UINT16, 2, false}, {DXGI_FORMAT_R16G16B16A16_UINT, VT_UINT16, 4, false},
        {DXGI_FORMAT_R32_UINT, VT_UINT32, 1, false}, {DXGI_FORMAT_R32G32_UINT, VT_UINT32, 2, false},
        {DXGI_FORMAT_R32G32B32A32_UINT, VT_UINT32, 4, false}, {DXGI_FORMAT_R32_SINT, VT_INT32, 1, false},
    };
    for (const Row& r : rows)
        if (r.f == f)
        {
            e.ValueType = r.vt;
            e.NumComponents = r.n;
            e.IsNormalized = r.norm;
            return true;
        }
    return false;
}

void evict_shader(IShader* native)
{
    for (auto it = g_cache.begin(); it != g_cache.end();)
    {
        bool uses = false;
        for (IShader* s : it->second.shaders)
            uses |= s == native;
        if (uses)
        {
            g_cache_gen.fetch_add(1); // net822
            it = g_cache.erase(it);
            ++g_stats.evicted;
        }
        else
            ++it;
    }
}


// net809 (A3.5.2.2): явная сигнатура с исходными регистрами шейдеров. Diligent D3D11 раздаёт регистры подряд
// (AllocBindPoints: по стадии и диапазону CB/SRV/сэмплер/UAV, в порядке ресурсов сигнатуры - сортировка по типу
// переменной устойчивая, тип у всех MUTABLE). Ресурсы стадии кладутся по возрастанию регистра, пропуски
// закрываются заглушками-массивами нужной длины - выданные номера совпадают с регистрами шейдера, и PSO
// с PSO_CREATE_FLAG_DONT_REMAP_SHADER_RESOURCES проходит сверку (у net808 не проходили dg_grass_inst в t8, s_position в t1).
struct SigRes
{
    int range; // 0 CB, 1 SRV, 2 сэмплер, 3 UAV
    UINT reg, count;
    std::string name;
    SHADER_RESOURCE_TYPE type;
    PIPELINE_RESOURCE_FLAGS flags;
};

// net859: отражение Diligent (байт-код DXIL/SPIR-V - D3DReflect его не читает). Регистры - IShaderD3D (D3D12);
// типизированный буфер от структурированного Diligent не отличает - флаг FORMATTED_BUFFER не ставится (D3D12 он не
// нужен; Vulkan - отдельно)
thread_local bool t_bindless_seen = false; // net889: отражение встретило g_tex/g_mat

bool reflect_stage_dg(IShader* sh, std::vector<SigRes>& out, std::string& why)
{
    RefCntAutoPtr<IShaderD3D> d3d(sh, IID_ShaderD3D);
    // net1127 (A3.5.4.5 V3): Vulkan (SPIR-V) - регистров HLSL нет; точки привязки условные - по порядку в своём виде
    // (cbuffer, SRV, сэмплер, UAV), ровно как у reflect_shader (таблица констант движка): совпадение номеров обязательно
    UINT seq[4]{};
    const Uint32 n = sh->GetResourceCount();
    for (Uint32 i = 0; i < n; ++i)
    {
        HLSLShaderResourceDesc h{};
        ShaderResourceDesc rd{};
        if (d3d)
            d3d->GetHLSLResource(i, h);
        else
        {
            sh->GetResourceDesc(i, rd);
            h.Name = rd.Name;
            h.Type = rd.Type;
            h.ArraySize = rd.ArraySize;
        }
        SigRes r{};
        r.count = h.ArraySize ? h.ArraySize : 1;
        r.flags = PIPELINE_RESOURCE_FLAG_NONE;
        r.type = h.Type;
        switch (h.Type)
        {
        case SHADER_RESOURCE_TYPE_CONSTANT_BUFFER: r.range = 0; break;
        case SHADER_RESOURCE_TYPE_TEXTURE_SRV:
        case SHADER_RESOURCE_TYPE_BUFFER_SRV: r.range = 1; break;
        case SHADER_RESOURCE_TYPE_SAMPLER: r.range = 2; break;
        case SHADER_RESOURCE_TYPE_TEXTURE_UAV:
        case SHADER_RESOURCE_TYPE_BUFFER_UAV: r.range = 3; break;
        default: why = std::string("unsupported resource type of ") + (h.Name ? h.Name : "?"); return false;
        }
        r.name = h.Name ? h.Name : "";
        if (r.name == "g_tex" || r.name == "g_mat" || r.name == "g_tree") // net899 (GD5) - // net889 (GD2.3): таблицы bindless - общая сигнатура
        {
            t_bindless_seen = true;
            continue;
        }
        r.reg = d3d ? h.ShaderRegister : seq[r.range]++;
        // net1154: буферы травы движок кладёт в таблицу привязок по жёстким слотам t8/t9 (RenderIndirectDG) - на Vulkan
        // условная нумерация давала другой номер, SRB оставался без буферов (валидация 08114), DrawIndexedIndirect читал
        // мусорный дескриптор - VK_ERROR_DEVICE_LOST в первом кадре
        if (!d3d && r.range == 1 && (r.name == "dg_grass_inst" || r.name == "dg_grass_base"))
        {
            --seq[1];
            r.reg = r.name == "dg_grass_inst" ? 8 : 9;
        }
        out.push_back(std::move(r));
    }
    return true;
}

bool reflect_stage(IShader* sh, std::vector<SigRes>& out, std::string& why)
{
    const void* code = nullptr;
    Uint64 size = 0;
    sh->GetBytecode(&code, size);
    if (!code || !size)
    {
        why = "no bytecode";
        return false;
    }
    ID3D11ShaderReflection* refl = nullptr;
    if (FAILED(D3DReflect(code, SIZE_T(size), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(&refl))) || !refl)
        return reflect_stage_dg(sh, out, why); // net859: DXIL
    D3D11_SHADER_DESC sd{};
    refl->GetDesc(&sd);
    bool ok = true;
    for (UINT i = 0; i < sd.BoundResources && ok; ++i)
    {
        D3D11_SHADER_INPUT_BIND_DESC bd{};
        refl->GetResourceBindingDesc(i, &bd);
        SigRes r{};
        r.reg = bd.BindPoint;
        r.count = bd.BindCount ? bd.BindCount : 1;
        r.flags = PIPELINE_RESOURCE_FLAG_NONE;
        switch (bd.Type)
        {
        case D3D_SIT_CBUFFER: r.range = 0; r.type = SHADER_RESOURCE_TYPE_CONSTANT_BUFFER; break;
        case D3D_SIT_TEXTURE:
            r.range = 1;
            if (bd.Dimension == D3D_SRV_DIMENSION_BUFFER)
            {
                r.type = SHADER_RESOURCE_TYPE_BUFFER_SRV;
                r.flags = PIPELINE_RESOURCE_FLAG_FORMATTED_BUFFER;
            }
            else
                r.type = SHADER_RESOURCE_TYPE_TEXTURE_SRV;
            break;
        case D3D_SIT_STRUCTURED:
        case D3D_SIT_BYTEADDRESS: r.range = 1; r.type = SHADER_RESOURCE_TYPE_BUFFER_SRV; break;
        case D3D_SIT_SAMPLER: r.range = 2; r.type = SHADER_RESOURCE_TYPE_SAMPLER; break;
        case D3D_SIT_UAV_RWTYPED:
            r.range = 3;
            if (bd.Dimension == D3D_SRV_DIMENSION_BUFFER)
            {
                r.type = SHADER_RESOURCE_TYPE_BUFFER_UAV;
                r.flags = PIPELINE_RESOURCE_FLAG_FORMATTED_BUFFER;
            }
            else
                r.type = SHADER_RESOURCE_TYPE_TEXTURE_UAV;
            break;
        case D3D_SIT_UAV_RWSTRUCTURED:
        case D3D_SIT_UAV_RWBYTEADDRESS: r.range = 3; r.type = SHADER_RESOURCE_TYPE_BUFFER_UAV; break;
        default:
            why = std::string("unsupported resource type of ") + (bd.Name ? bd.Name : "?");
            ok = false;
            continue;
        }
        // массивы SM5: элементы перечисляются по одному - "name[i]"; имя без индекса, как у Diligent
        std::string nm = bd.Name ? bd.Name : "";
        const size_t br = nm.find('[');
        if (br != std::string::npos)
        {
            const UINT idx = UINT(atoi(nm.c_str() + br + 1));
            nm.resize(br);
            while (!nm.empty() && (nm.back() == ' ' || nm.back() == '\t'))
                nm.pop_back();
            if (!out.empty() && out.back().name == nm && out.back().range == r.range)
            {
                out.back().count = std::max(out.back().count, idx + 1);
                continue;
            }
            r.reg = bd.BindPoint >= idx ? bd.BindPoint - idx : bd.BindPoint;
            r.count = idx + 1;
        }
        r.name = nm;
        out.push_back(std::move(r));
    }
    refl->Release();
    return ok;
}

// stages[i] - шейдер и его стадия; num_rt - UAV пиксельного шейдера у D3D11 начинаются после целей
// net853: тип переменной SRB. D3D11 - MUTABLE (ставится при коммите). D3D12/Vulkan: дескрипторы MUTABLE лежат в
// видимой шейдерам куче и перезапись (SetArray) меняет их сразу - и для уже записанных, ещё не исполненных вызовов
// того же кадра (интерфейс брал чужие текстуры, мигал). DYNAMIC - копия в динамическую кучу при каждом коммите.
// Сэмплеры - MUTABLE (динамическая куча сэмплеров D3D12 мала; у материалов они почти не меняются)
// net859: регистры шейдера как есть (сигнатура с заполнителями пропусков + DONT_REMAP) - только D3D11. У D3D12
// Diligent нумерует регистры сигнатуры подряд по всем стадиям - совпасть с регистрами шейдера они не могут; DXIL
// переписывает сам (правка Diligent net859 - имя $Globals в разборе DXIL)
bool keep_registers() { return api_d3d11(); }

SHADER_RESOURCE_VARIABLE_TYPE var_type(SHADER_RESOURCE_TYPE t)
{
    // net1134: Vulkan - набор дескрипторов MUTABLE нельзя обновлять после записи в буфер команд (валидация: буфер недействителен),
    // сэмплеры тоже DYNAMIC (ограничения кучи сэмплеров - только у D3D12)
    if (api_d3d11() || (t == SHADER_RESOURCE_TYPE_SAMPLER && strcmp(render_api(), "vulkan")))
        return SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
    return SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
}

bool build_signature(IRenderDevice* device, const char* name, IShader* const* shaders, const SHADER_TYPE* types,
    int count, Uint32 num_rt, RefCntAutoPtr<IPipelineResourceSignature>& sig, std::string& why,
    std::vector<BindRes>* out = nullptr)
{
    std::deque<std::string> names; // имена до создания сигнатуры (deque - адреса строк не переезжают)
    std::vector<PipelineResourceDesc> res;
    for (int st = 0; st < count; ++st)
    {
        if (!shaders[st])
            continue;
        std::vector<SigRes> list;
        if (!reflect_stage(shaders[st], list, why))
            return false;
        for (int range = 0; range < 4; ++range)
        {
            std::vector<const SigRes*> in_range;
            for (const SigRes& r : list)
                if (r.range == range)
                    in_range.push_back(&r);
            std::sort(in_range.begin(), in_range.end(), [](const SigRes* a, const SigRes* b) { return a->reg < b->reg; });
            UINT cursor = (range == 3 && types[st] == SHADER_TYPE_PIXEL) ? num_rt : 0;
            static constexpr SHADER_RESOURCE_TYPE pad_type[] = {SHADER_RESOURCE_TYPE_CONSTANT_BUFFER,
                SHADER_RESOURCE_TYPE_TEXTURE_SRV, SHADER_RESOURCE_TYPE_SAMPLER, SHADER_RESOURCE_TYPE_TEXTURE_UAV};
            for (const SigRes* r : in_range)
            {
                if (r->reg < cursor)
                {
                    why = "register overlap at " + r->name;
                    return false;
                }
                // net852: заполнители пропусков регистров - только D3D11 (сигнатура = исходные слоты); на D3D12/Vulkan
                // Diligent переназначает регистры сам, а лишние дескрипторы (особенно сэмплеров) - расход кучи
                if (r->reg > cursor && keep_registers())
                {
                    names.push_back("__xr_pad_" + std::to_string(int(types[st])) + "_" + std::to_string(range) + "_" +
                        std::to_string(cursor));
                    res.push_back(PipelineResourceDesc{types[st], names.back().c_str(), r->reg - cursor, pad_type[range],
                        SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE});
                }
                names.push_back(r->name);
                res.push_back(PipelineResourceDesc{types[st], names.back().c_str(), r->count, r->type,
                    var_type(r->type), r->flags});
                if (out)
                    out->push_back(BindRes{types[st], range, r->reg, r->count, r->name});
                cursor = r->reg + r->count;
            }
        }
    }
    PipelineResourceSignatureDesc sd;
    sd.Name = name;
    sd.Resources = res.data();
    sd.NumResources = Uint32(res.size());
    sd.BindingIndex = 0;
    device->CreatePipelineResourceSignature(sd, &sig);
    if (!sig)
    {
        why = "signature rejected by Diligent";
        return false;
    }
    return true;
}

// под g_lock
void build(unsigned long long key, const PsoState& s)
{
    PsoEntry& entry = g_cache[key]; // запись и при отказе: тот же набор не пробуем каждый вызов
    t_build = &s; // net1022
    struct BuildScope { ~BuildScope() { t_build = nullptr; } } build_scope;
    entry.srb.resize(kMaxCtx); // net822: без resize в быстром пути (потоки)
    entry.vars.resize(kMaxCtx);
    entry.memo.resize(kMaxCtx);
    entry.memo_ver.assign(kMaxCtx, 0); // net878
    entry.uses.resize(kMaxCtx); // net866
    IShader* natives[6] = {s.vs, s.ps, s.gs, s.hs, s.ds, s.cs};
    for (int i = 0; i < 6; ++i)
        entry.shaders[i] = natives[i];
    IRenderDevice* device = diligent_device();
    if (!device)
        return;

    const auto t0 = std::chrono::steady_clock::now();
    const auto finish = [&](bool ok) {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        g_stats.ms_total += ms;
        g_stats.ms_max = std::max(g_stats.ms_max, ms);
        ++(ok ? g_stats.created : g_stats.failed);
    };

    for (IShader* n : natives)
        if (n && !find_shader(n))
        {
            ++g_stats.no_shader;
            fail_note("no shader");
            finish(false);
            return;
        }

    char name[48];
    xr_sprintf(name, "xr_pso_%016llx", key);
    {   // net1396: -d3d_debug - имя PSO -> шейдеры (сообщения слоя отладки называют только "xr_pso_<ключ>")
        static const bool dbg = strstr(Core.Params, "-d3d_debug") != nullptr;
        if (dbg)
        {
            const auto nm = [](IShader* n) -> const char* {
                IShader* d = n ? find_shader(n) : nullptr;
                return d ? d->GetDesc().Name : "-";
            };
            Msg("* dg: pso %s: vs %s | ps %s | gs %s | hs %s | ds %s | cs %s", name, nm(s.vs), nm(s.ps), nm(s.gs), nm(s.hs), nm(s.ds), nm(s.cs));
        }
    }

    if (s.cs)
    {
        ComputePipelineStateCreateInfo ci;
        ci.PSODesc.Name = name;
        ci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
        ci.pCS = find_shader(s.cs);
        RefCntAutoPtr<IPipelineResourceSignature> sig; // net809
        IPipelineResourceSignature* sigs[1]{};
        { // net850: всегда исходные слоты и своя сигнатура
            if (keep_registers()) // net852/859: D3D12 с fxc/Vulkan - Diligent переназначает регистры байт-кода сам (без заполнителей)
                ci.Flags |= PSO_CREATE_FLAG_DONT_REMAP_SHADER_RESOURCES; // net808
            IShader* sh[1] = {ci.pCS};
            const SHADER_TYPE ty[1] = {SHADER_TYPE_COMPUTE};
            std::string why;
            if (!build_signature(device, name, sh, ty, 1, 0, sig, why, &entry.res))
            {
                ++g_stats.rejected;
                fail_note(("signature: " + why).c_str());
                finish(false);
                return;
            }
            sigs[0] = sig;
            entry.sig = sig; // net816
            ci.ppResourceSignatures = sigs;
            ci.ResourceSignaturesCount = 1;
            ci.PSODesc.ResourceLayout = PipelineResourceLayoutDesc{};
        }
        device->CreateComputePipelineState(ci, &entry.pso);
        if (!entry.pso)
        {
            ++g_stats.rejected;
            fail_note("compute PSO rejected by Diligent (see dg: Diligent messages above)");
        }
        finish(entry.pso != nullptr);
        return;
    }

    GraphicsPipelineStateCreateInfo ci;
    ci.PSODesc.Name = name;
    ci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    // привязки - как у D3D11: у каждой стадии свои ресурсы (DefaultVariableMergeStages не задан), меняются между
    // вызовами (MUTABLE) - SRB на материал, A3.5.2.2
    ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
    if (keep_registers()) // net852/859: D3D12 с fxc/Vulkan - Diligent переназначает регистры байт-кода сам (без заполнителей)
        ci.Flags |= PSO_CREATE_FLAG_DONT_REMAP_SHADER_RESOURCES; // net808: шейдеры как есть, слоты сверяются с сигнатурой
    ci.pVS = find_shader(s.vs);
    ci.pPS = find_shader(s.ps);
    ci.pGS = find_shader(s.gs);
    ci.pHS = find_shader(s.hs);
    ci.pDS = find_shader(s.ds);
    GraphicsPipelineDesc& g = ci.GraphicsPipeline;

    // входной формат
    std::vector<LayoutElement> elements(s.layout_count);
    for (unsigned i = 0; i < s.layout_count; ++i)
    {
        const rhi::InputElementDesc& d = s.layout[i]; // net860
        LayoutElement& e = elements[i];
        e.HLSLSemantic = d.SemanticName;
        e.InputIndex = d.SemanticIndex;
        if (device->GetDeviceInfo().IsVulkanDevice()) // net1133: location = по таблице (как MapHLSLVertexShaderInputs в SPIRVShaderResources.cpp)
        {
            e.InputIndex = vk_input_location(d.SemanticName, d.SemanticIndex, e.InputIndex);
        }
        e.BufferSlot = d.InputSlot;
        e.RelativeOffset = d.AlignedByteOffset == rhi::APPEND_ALIGNED_ELEMENT ? LAYOUT_ELEMENT_AUTO_OFFSET : d.AlignedByteOffset;
        e.Frequency = d.InputSlotClass == rhi::INPUT_PER_INSTANCE_DATA ? INPUT_ELEMENT_FREQUENCY_PER_INSTANCE :
                                                                          INPUT_ELEMENT_FREQUENCY_PER_VERTEX;
        e.InstanceDataStepRate = d.InstanceDataStepRate;
        // net814: шаг слота 0 - как у движка (у Diligent шаг из формата, иначе - сумма элементов)
        if (d.InputSlot == 0 && s.vb_stride)
            e.Stride = s.vb_stride;
        if (d.InputSlot != 0)
            entry.other_slots = true;
        if (!vertex_format(d.Format, e))
        {
            ++g_stats.bad_layout;
            fail_note("vertex element format not mapped");
            finish(false);
            return;
        }
    }
    g.InputLayout.LayoutElements = elements.data();
    g.InputLayout.NumElements = Uint32(elements.size());
    g.PrimitiveTopology = topology(s.topology);
    g.SampleMask = s.sample_mask; // net850: маска выборок движка - в PSO (в ключе CBackend::pso_note)

    // смешивание
    if (s.blend)
    {
        rhi::BlendDesc d{}; // net857
        desc_for_pso(state_kind::blend, s.blend, d); // net832
        g.BlendDesc.AlphaToCoverageEnable = d.AlphaToCoverageEnable != FALSE;
        g.BlendDesc.IndependentBlendEnable = d.IndependentBlendEnable != FALSE;
        for (int i = 0; i < 8; ++i)
        {
            const rhi::RenderTargetBlendDesc& r = d.RenderTarget[i];
            RenderTargetBlendDesc& o = g.BlendDesc.RenderTargets[i];
            o.BlendEnable = r.BlendEnable != FALSE;
            o.SrcBlend = blend_factor(r.SrcBlend);
            o.DestBlend = blend_factor(r.DestBlend);
            o.BlendOp = static_cast<BLEND_OPERATION>(r.BlendOp); // ADD..MAX - тот же порядок (1..5)
            o.SrcBlendAlpha = blend_factor(r.SrcBlendAlpha);
            o.DestBlendAlpha = blend_factor(r.DestBlendAlpha);
            o.BlendOpAlpha = static_cast<BLEND_OPERATION>(r.BlendOpAlpha);
            o.RenderTargetWriteMask = static_cast<COLOR_MASK>(r.RenderTargetWriteMask); // биты те же
        }
    }
    // растеризация (нет состояния - умолчания D3D11: заливка, отсечение задних, обрезка по глубине)
    if (s.raster)
    {
        rhi::RasterizerDesc d{}; // net857
        desc_for_pso(state_kind::raster, s.raster, d); // net832
        RasterizerStateDesc& r = g.RasterizerDesc;
        r.FillMode = d.FillMode == rhi::FILL_WIREFRAME ? FILL_MODE_WIREFRAME : FILL_MODE_SOLID;
        r.CullMode = static_cast<CULL_MODE>(d.CullMode); // NONE, FRONT, BACK - 1..3
        r.FrontCounterClockwise = d.FrontCounterClockwise != FALSE;
        r.DepthBias = d.DepthBias;
        r.DepthBiasClamp = d.DepthBiasClamp;
        r.SlopeScaledDepthBias = d.SlopeScaledDepthBias;
        r.DepthClipEnable = d.DepthClipEnable != FALSE;
        r.ScissorEnable = d.ScissorEnable != FALSE;
        r.AntialiasedLineEnable = d.AntialiasedLineEnable != FALSE;
    }
    // глубина и трафарет: сравнения и операции - тот же порядок (1..8)
    if (s.depth)
    {
        rhi::DepthStencilDesc d{}; // net857
        desc_for_pso(state_kind::depth, s.depth, d); // net832
        DepthStencilStateDesc& z = g.DepthStencilDesc;
        z.DepthEnable = d.DepthEnable != FALSE;
        z.DepthWriteEnable = d.DepthWriteMask == rhi::DEPTH_WRITE_MASK_ALL;
        z.DepthFunc = static_cast<COMPARISON_FUNCTION>(d.DepthFunc);
        z.StencilEnable = d.StencilEnable != FALSE;
        z.StencilReadMask = d.StencilReadMask;
        z.StencilWriteMask = d.StencilWriteMask;
        const auto face = [](const rhi::DepthStencilOpDesc& f, StencilOpDesc& o) {
            o.StencilFailOp = static_cast<STENCIL_OP>(f.StencilFailOp);
            o.StencilDepthFailOp = static_cast<STENCIL_OP>(f.StencilDepthFailOp);
            o.StencilPassOp = static_cast<STENCIL_OP>(f.StencilPassOp);
            o.StencilFunc = static_cast<COMPARISON_FUNCTION>(f.StencilFunc);
        };
        face(d.FrontFace, z.FrontFace);
        face(d.BackFace, z.BackFace);
    }
    else
    {
        g.DepthStencilDesc.DepthFunc = COMPARISON_FUNC_LESS; // умолчание D3D11
    }

    // цели: форматы видов, число выборок - у ресурса
    Uint32 samples = 1;
    const auto samples_of = [&samples](ITextureView* v) { // net847: число выборок - у текстуры вида
        if (ITexture* t = v->GetTexture())
            samples = std::max<Uint32>(samples, t->GetDesc().SampleCount);
    };
    Uint8 n_rt = 0;
    for (unsigned i = 0; i < s.rt_count && i < 8; ++i)
    {
        ITextureView* rtv = s.rt[i];
        if (!rtv)
            continue;
        const TEXTURE_FORMAT f = rtv->GetDesc().Format; // net847
        if (f == TEX_FORMAT_UNKNOWN)
        {
            ++g_stats.bad_format;
            fail_note("render target format not mapped");
            finish(false);
            return;
        }
        g.RTVFormats[i] = f;
        n_rt = Uint8(i + 1);
        samples_of(rtv);
    }
    g.NumRenderTargets = n_rt;
    if (s.zb)
    {
        g.DSVFormat = s.zb->GetDesc().Format; // net847
        if (g.DSVFormat == TEX_FORMAT_UNKNOWN)
        {
            ++g_stats.bad_format;
            fail_note("depth format not mapped");
            finish(false);
            return;
        }
        samples_of(s.zb);
    }
    g.SmplDesc.Count = Uint8(samples);

    RefCntAutoPtr<IPipelineResourceSignature> sig; // net809: исходные регистры шейдеров
    IPipelineResourceSignature* sigs[2]{};
    t_bindless_seen = false; // net889
    { // net850: всегда исходные слоты и своя сигнатура
        IShader* sh[5] = {ci.pVS, ci.pPS, ci.pGS, ci.pHS, ci.pDS};
        const SHADER_TYPE ty[5] = {SHADER_TYPE_VERTEX, SHADER_TYPE_PIXEL, SHADER_TYPE_GEOMETRY, SHADER_TYPE_HULL,
            SHADER_TYPE_DOMAIN};
        std::string why;
        if (!build_signature(device, name, sh, ty, 5, n_rt, sig, why, &entry.res))
        {
            ++g_stats.rejected;
            fail_note(("signature: " + why).c_str());
            finish(false);
            return;
        }
        sigs[0] = sig;
        entry.sig = sig; // net816
        {   // net1396: -d3d_debug - ресурсы PSO по стадиям (регистр, имя): слоты из сообщений слоя отладки
            static const bool dbg = strstr(Core.Params, "-d3d_debug") != nullptr;
            if (dbg)
            {
                std::string r;
                for (const BindRes& b : entry.res)
                {
                    char one[96];
                    xr_sprintf(one, " %c%u:%s", b.stage == SHADER_TYPE_PIXEL ? 'P' : b.stage == SHADER_TYPE_VERTEX ? 'V' : b.stage == SHADER_TYPE_HULL ? 'H' : b.stage == SHADER_TYPE_DOMAIN ? 'D' : 'G', unsigned(b.reg), b.name.c_str());
                    r += one;
                }
                Msg("* dg: pso %s resources:%s", name, r.c_str());
            }
        }
        ci.ppResourceSignatures = sigs;
        ci.ResourceSignaturesCount = 1;
        ci.PSODesc.ResourceLayout = PipelineResourceLayoutDesc{}; // с явной сигнатурой раскладка не задаётся
        if (t_bindless_seen) // net889 (GD2.3): таблицы текстур и материалов - общая сигнатура, индекс привязки 1
        {
            sigs[1] = bindless_signature();
            if (!sigs[1])
            {
                ++g_stats.rejected;
                fail_note("bindless shader without the bindless signature");
                finish(false);
                return;
            }
            ci.ResourceSignaturesCount = 2;
            entry.bindless = true;
            static std::atomic<unsigned> n_bl{0};
            if (n_bl.fetch_add(1) < 3) // net890: проверка - PSO с таблицами bindless строятся
                Msg("* dg: PSO %s with the bindless signature (vs %s, ps %s)", name,
                    ci.pVS && ci.pVS->GetDesc().Name ? ci.pVS->GetDesc().Name : "-",
                    ci.pPS && ci.pPS->GetDesc().Name ? ci.pPS->GetDesc().Name : "-");
        }
    }

    device->CreateGraphicsPipelineState(ci, &entry.pso);
    if (!entry.pso)
    {
        ++g_stats.rejected;
        // net807: какие шейдеры - причину Diligent пишет выше строками «! dg: Diligent:»
        const auto nm = [](IShader* sh) { return sh && sh->GetDesc().Name ? sh->GetDesc().Name : "-"; };
        string512 what;
        xr_sprintf(what, "graphics PSO rejected by Diligent: vs %s, ps %s, gs %s", nm(ci.pVS), nm(ci.pPS), nm(ci.pGS));
        fail_note(what);
    }
    finish(entry.pso != nullptr);
}


// net816 (A3.5.2.5): ресурсы вызова - через SRB. Источник - то, что движок уже поставил в контекст (SRVSManager,
// set_Constants, сэмплеры прохода): по ресурсам сигнатуры PSO (стадия, регистр) читается родной объект и
// переводится в объект Diligent (буфер - BufferRegistry, вид - TextureRegistry, сэмплер - реестр create_sampler).
// SRB заполняется и коммитится контекстом Diligent; при вызове Diligent ставит те же объекты в те же регистры.
// Любой не переводимый объект - SRB не коммитится, ресурсы остаются как поставил движок (отказ по виду).
// под g_lock
// net820: стадия Diligent -> строка таблицы привязок (VS, PS, GS, HS, DS, CS)
unsigned stage_row(SHADER_TYPE st)
{
    switch (st)
    {
    case SHADER_TYPE_VERTEX: return 0;
    case SHADER_TYPE_PIXEL: return 1;
    case SHADER_TYPE_GEOMETRY: return 2;
    case SHADER_TYPE_HULL: return 3;
    case SHADER_TYPE_DOMAIN: return 4;
    case SHADER_TYPE_COMPUTE: return 5;
    default: return 0;
    }
}

// net820: объект из таблицы привязок движка (без ссылки) или чтением из контекста (со ссылкой - отпустить)
template <typename T>
T* bound_one(const BindTable* t, IDeviceContext* ctx, SHADER_TYPE st, int range, UINT reg, bool& from_ctx)
{
    if (t)
    {
        from_ctx = false;
        const unsigned row = stage_row(st);
        if constexpr (std::is_same_v<T, IBuffer>)
            return reg < BindTable::cbs ? t->cb[row][reg] : nullptr;
        else if constexpr (std::is_same_v<T, ITextureView>)
            return reg < BindTable::srvs ? t->srv[row][reg] : nullptr;
        else if constexpr (std::is_same_v<T, IBufferView>)
            return reg < BindTable::srvs ? t->bsrv[row][reg] : nullptr;
        else
            return reg < BindTable::samplers ? t->smp[row][reg] : nullptr;
    }
    // net847: всё - объекты Diligent, только из таблицы (родной контекст движок не трогает)
    (void)ctx;
    (void)st;
    (void)range;
    (void)reg;
    from_ctx = false;
    return nullptr;
}

// net1145: сэмплер по умолчанию (линейный, clamp) для слотов, которые движок не заполнил (blender не звал r_dx11Sampler):
// на D3D12 пустой дескриптор терпится, на Vulkan выборка не определена (валидация vkCmdDraw*-None-08114)
ISampler* default_sampler()
{
    static RefCntAutoPtr<ISampler> s = [] {
        RefCntAutoPtr<ISampler> r;
        SamplerDesc d;
        d.Name = "dg: default sampler";
        d.MinFilter = d.MagFilter = d.MipFilter = FILTER_TYPE_LINEAR;
        d.AddressU = d.AddressV = d.AddressW = TEXTURE_ADDRESS_CLAMP;
        if (IRenderDevice* dev = diligent_device())
            dev->CreateSampler(d, &r);
        return r;
    }();
    return s;
}

// net1396: текстура по умолчанию (1x1, нули) для SRV-слотов, которые движок не заполнил. Раньше в SRB уходил nullptr:
// на D3D12 дескриптор оставался незаписанным (или указывал на уже освобождённый ресурс прошлого рисования) - слой проверки GPU:
// "Uninitialized descriptor accessed"/"Invalid resource pointed to by descriptor" (s_mask тесселированной земли Припяти), на железе -
// зависание адаптера (DXGI_ERROR_DEVICE_HUNG)
ITextureView* default_srv()
{
    static RefCntAutoPtr<ITexture> t = [] {
        RefCntAutoPtr<ITexture> r;
        TextureDesc d;
        d.Name = "dg: default srv";
        d.Type = RESOURCE_DIM_TEX_2D;
        d.Width = d.Height = 1;
        d.Format = TEX_FORMAT_RGBA8_UNORM;
        d.BindFlags = BIND_SHADER_RESOURCE;
        d.Usage = USAGE_IMMUTABLE;
        static const Uint32 zero = 0;
        TextureSubResData sub{&zero, 4};
        TextureData data{&sub, 1};
        if (IRenderDevice* dev = diligent_device())
            dev->CreateTexture(d, &data, &r);
        return r;
    }();
    return t ? t->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE) : nullptr;
}

bool bind_resources(PsoEntry& e, IDeviceContext* ctx, IDeviceContext* dctx, const BindTable* table, bool warm_srb)
{
    const int idx = diligent_context_index(ctx);
    if (idx < 0 || !e.sig)
    {
        ++g_draw_stats.res_other;
        return false;
    }
    if (size_t(idx) >= e.srb.size())
    {
        ++g_draw_stats.res_other;
        return false;
    }
    if (!e.srb[idx])
    {
        e.sig->CreateShaderResourceBinding(&e.srb[idx], true);
        if (!e.srb[idx])
        {
            ++g_draw_stats.res_other;
            return false;
        }
        auto& vars = e.vars[idx];
        vars.resize(e.res.size());
        for (size_t i = 0; i < e.res.size(); ++i)
            vars[i] = e.srb[idx]->GetVariableByName(e.res[i].stage, e.res[i].name.c_str());
    }
    // net822: родные объекты из таблицы - если те же, что в прошлый раз, SRB уже заполнен: только коммит
    static thread_local std::vector<const void*> natives;
    natives.clear();
    // net878: таблица не менялась с тех пор, как SRB заполнен (то же поколение) - объекты те же, без сбора
    const bool same_table = table && !e.memo[idx].empty() && e.memo_ver[idx] == table->version;
    if (table)
    {
        if (!same_table)
        for (const BindRes& r : e.res)
        {
            const unsigned row = stage_row(r.stage);
            const UINT n = std::min<UINT>(r.count, 128);
            for (UINT k = 0; k < n; ++k)
            {
                const UINT reg = r.reg + k;
                const void* o = nullptr;
                if (r.range == 0)
                    o = reg < BindTable::cbs ? table->cb[row][reg] : nullptr;
                else if (r.range == 1)
                {
                    o = reg < BindTable::srvs ? static_cast<const void*>(table->srv[row][reg]) : nullptr;
                    if (!o && reg < BindTable::srvs)
                        o = table->bsrv[row][reg]; // net847
                }
                else if (r.range == 2)
                    o = reg < BindTable::samplers ? table->smp[row][reg] : nullptr;
                else if (r.range == 3) // net824: UAV - только вычислительная стадия
                    o = row == 5 && reg < BindTable::uavs ? table->uav[reg] : nullptr;
                natives.push_back(o);
            }
        }
        if (same_table || (!e.memo[idx].empty() && e.memo[idx] == natives))
        {
            e.memo_ver[idx] = table->version; // net878
            if (own_states(dctx)) // net866
                for (const auto& [o, st] : e.uses[idx])
                    list_use(dctx, o.first, o.second, st);
            // net877: тот же PSO и тот же SRB с теми же объектами уже стоят в контексте, состояние никто не менял -
            // коммит лишний (Diligent переставил бы те же таблицы и проверил бы те же состояния)
            if (warm_srb && t_draw_last.srb == e.srb[idx].RawPtr())
            {
                ++g_draw_stats.srb_same_as_last;
                ++g_draw_stats.srb_reused;
                return true;
            }
            const u64 tc = t_draw_sample ? frame_census::now_ns() : 0;
            dctx->CommitShaderResources(e.srb[idx], use_tm(dctx));
            if (tc)
                t_commit_ns = frame_census::now_ns() - tc;
            t_draw_last = {dctx, e.pso.RawPtr(), e.srb[idx].RawPtr()};
            ++g_draw_stats.srb_commits;
            ++g_draw_stats.srb_reused;
            return true;
        }
    }
    TextureRegistry* textures = texture_registry();
    // сначала всё перевести (без записи в SRB): один отказ - SRB не трогаем
    static thread_local std::vector<IDeviceObject*> objs;
    static thread_local std::vector<size_t> first;
    objs.clear();
    first.clear();
    bool ok = true;
    for (size_t i = 0; i < e.res.size() && ok; ++i)
    {
        const BindRes& r = e.res[i];
        first.push_back(objs.size());
        const UINT n = std::min<UINT>(r.count, 128);
        if (!e.vars[idx][i])
        {
            ++g_draw_stats.res_other;
            ok = false;
            break;
        }
        switch (r.range)
        {
        case 0:
        case 1:
        case 2:
        {
            for (UINT k = 0; k < n; ++k)
            {
                const UINT reg = r.reg + k;
                bool from_ctx = false;
                IDeviceObject* d = nullptr;
                const void* native = nullptr;
                if (r.range == 0)
                {
                    IBuffer* b = bound_one<IBuffer>(table, ctx, r.stage, 0, reg, from_ctx);
                    native = b;
                    d = b; // net845: таблица держит сам IBuffer
                }
                else if (r.range == 1)
                {
                    // net847: вид текстуры (ITextureView) или вид буфера прохода (IBufferView, трава t8/t9)
                    ITextureView* v = bound_one<ITextureView>(table, ctx, r.stage, 1, reg, from_ctx);
                    if (v)
                    {
                        native = v;
                        d = v;
                    }
                    else if (IBufferView* bv = bound_one<IBufferView>(table, ctx, r.stage, 1, reg, from_ctx))
                    {
                        native = bv;
                        d = bv;
                    }
                    else if (ITextureView* dv = default_srv())
                    {   // net1396: слот не заполнен движком - вид по умолчанию вместо nullptr
                        native = dv;
                        d = dv;
                        static std::atomic<unsigned> s_logged{0};
                        if (s_logged.load() < 40 && s_logged.fetch_add(1) < 40)
                            Msg("~ dg: pso srv slot not bound by the engine -> default 1x1: stage %u reg %u (%s)", unsigned(r.stage), unsigned(reg), r.name.c_str());
                    }
                }
                else
                {
                    ISampler* sm = bound_one<ISampler>(table, ctx, r.stage, 2, reg, from_ctx);
                    if (!sm && diligent_device()->GetDeviceInfo().IsVulkanDevice())
                        sm = default_sampler(); // net1145: не заданный движком сэмплер - на Vulkan дескриптор не определён
                    native = sm;
                    d = sm; // net843: таблица держит сам ISampler
                }
                objs.push_back(d);
            }
            break;
        }
        case 3: // net824: UAV вычислительной стадии - из таблицы (CBackend: bind_set_cs_uav)
        {
            if (r.stage != SHADER_TYPE_COMPUTE || !table)
            {
                ++g_extra.res_uav;
                ok = false;
                break;
            }
            const UINT n3 = std::min<UINT>(r.count, BindTable::uavs);
            for (UINT k = 0; k < n3; ++k)
            {
                const UINT reg = r.reg + k;
                ITextureView* u = reg < BindTable::uavs ? table->uav[reg] : nullptr;
                IDeviceObject* d = nullptr;
                if (u)
                {
                    d = u; // net847: сам вид Diligent
                    if (!d)
                    {
                        ok = false;
                        ++g_extra.res_uav;
                        std::lock_guard fail_guard(g_lock);
                        if (g_view_fail_names.size() < 64 || g_view_fail_names.count(r.name + " (uav)"))
                            ++g_view_fail_names[r.name + " (uav)"];
                    }
                }
                objs.push_back(d);
            }
            break;
        }
        default:
            ++g_draw_stats.res_other;
            ok = false;
            break;
        }
    }
    if (!ok)
        return false;
    // net866: ресурсы SRB с их состояниями - для учёта отложенного списка (и повтора по memo)
    auto& uses = e.uses[idx];
    uses.clear();
    for (size_t i = 0; i < e.res.size(); ++i)
    {
        const size_t from = first[i];
        const size_t to = i + 1 < first.size() ? first[i + 1] : objs.size();
        e.vars[idx][i]->SetArray(objs.data() + from, 0, Uint32(to - from), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
        const UINT range = e.res[i].range;
        for (size_t k = from; k < to; ++k)
        {
            IDeviceObject* d = objs[k];
            if (!d || range == 2)
                continue; // сэмплер
            if (range == 0)
                uses.push_back({{d, false}, RESOURCE_STATE_CONSTANT_BUFFER});
            else if (range == 3)
                uses.push_back({{static_cast<ITextureView*>(d)->GetTexture(), true}, RESOURCE_STATE_UNORDERED_ACCESS});
            else if (RefCntAutoPtr<ITextureView> tv{d, IID_TextureView})
                uses.push_back({{tv->GetTexture(), true}, RESOURCE_STATE_SHADER_RESOURCE});
            else if (RefCntAutoPtr<IBufferView> bv{d, IID_BufferView})
                uses.push_back({{bv->GetBuffer(), false}, RESOURCE_STATE_SHADER_RESOURCE});
        }
    }
    if (own_states(dctx))
        for (const auto& [o, st] : uses)
            list_use(dctx, o.first, o.second, st);
    const u64 tc = t_draw_sample ? frame_census::now_ns() : 0;
    dctx->CommitShaderResources(e.srb[idx], use_tm(dctx));
    if (tc)
        t_commit_ns = frame_census::now_ns() - tc;
    t_draw_last = {dctx, e.pso.RawPtr(), e.srb[idx].RawPtr()}; // net876
    ++g_draw_stats.srb_commits;
    if (table)
    {
        e.memo[idx] = natives; // net822
        e.memo_ver[idx] = table->version; // net878
    }
    return true;
}


// net822: кэш потока - записи PSO по ключу (до смены поколения) и последний контекст движка -> Diligent
struct TlDraw
{
    unsigned gen{};
    std::unordered_map<unsigned long long, PsoEntry*> entries;
    ID3D11DeviceContext* ctx_native{};
    IDeviceContext* ctx{};
    IDeviceContextD3D11* ctx11{};
    unsigned sample{}; // net876
    // net877: что этот поток последним поставил в контекст last_ctx (при поколении last_gen)
    IDeviceContext* last_ctx{};
    unsigned last_gen{};
    IPipelineState* last_pso{};
    IShaderResourceBinding* last_srb{};
    IBuffer* last_vb{};
    IBuffer* last_ib{};
    bool no_targets{}; // net1143: после pso_unbind_targets / set_targets без целей - рисовать нечего (Vulkan: вне прохода)
};
std::atomic<unsigned> g_no_target_draws{0}; // net1143
// net1143: на Vulkan вызов рисования без целей - команда вне render pass (валидация vkCmdDraw*-renderpass, поведение не
// определено); на D3D12 такой вызов просто ничего не пишет. Пропускаем и считаем; первые - в лог с именем PSO
bool skip_no_targets(TlDraw& tl, const char* what)
{
    if (!tl.no_targets || !tl.ctx || !diligent_device()->GetDeviceInfo().IsVulkanDevice())
        return false;
    const unsigned n = g_no_target_draws.fetch_add(1, std::memory_order_relaxed);
    if (n < 8)
        Msg("~ dg: %s without render targets skipped (pso '%s')", what, tl.last_pso ? tl.last_pso->GetDesc().Name : "?");
    return true;
}
TlDraw& tl_draw()
{
    static thread_local TlDraw t;
    const unsigned gen = g_cache_gen.load(std::memory_order_acquire);
    if (t.gen != gen) // записи вытеснены / устройство пересоздано - указатели кэша недействительны
    {
        t.gen = gen;
        t.entries.clear();
        t.ctx_native = nullptr;
        t.ctx = nullptr;
        t.ctx11 = nullptr;
    }
    return t;
}
// net848 (A3.5.4.3f): контекст движка - сам контекст Diligent; кэш потока - его D3D11-интерфейс и родной контекст
// (только бэкенд D3D11; на D3D12/Vulkan - nullptr)
void tl_context(TlDraw& t, IDeviceContext* c)
{
    if (t.ctx == c && c)
        return;
    t.ctx = c;
    t.ctx11 = nullptr;
    t.ctx_native = nullptr;
    if (c)
    {
        RefCntAutoPtr<IDeviceContextD3D11> d11(c, IID_DeviceContextD3D11);
        t.ctx11 = d11.RawPtr(); // контекст живёт до конца устройства (pso_release двигает поколение)
        t.ctx_native = t.ctx11 ? t.ctx11->GetD3D11DeviceContext() : nullptr;
    }
}

void log_stats(const char* tag)
{
    const Stats& st = g_stats;
    Msg("* %s: notes %llu, hits %llu; PSO built %llu, failed %llu (no Diligent shader %llu, vertex format %llu, "
        "target format %llu, rejected %llu); in cache %u, evicted %llu; build %.1f ms total, max %.2f ms; "
        "shaders released %u",
        tag, (unsigned long long)st.notes, (unsigned long long)st.hits, (unsigned long long)st.created,
        (unsigned long long)st.failed, (unsigned long long)st.no_shader, (unsigned long long)st.bad_layout,
        (unsigned long long)st.bad_format, (unsigned long long)st.rejected, unsigned(g_cache.size()),
        (unsigned long long)st.evicted, st.ms_total, st.ms_max, unsigned(g_shaders_released));
    for (const std::string& n : g_fail_notes)
        Msg("~ %s: failed - %s", tag, n.c_str());
}

// net824
void log_extra(const char* tag)
{
    const ExtraStats& x = g_extra;
    const auto u = [](const std::atomic<u64>& a) { return (unsigned long long)a.load(); };
    Msg("* %s: via Diligent / engine - indirect draws %llu / %llu, dispatches %llu / %llu, render targets %llu / %llu, "
        "clears %llu / %llu, copies %llu / %llu, buffer maps %llu / %llu; UAV fallbacks %llu, pass objects used %llu; "
        "PSO state descs from engine %llu",
        tag, u(x.indirect), u(x.indirect_native), u(x.dispatch), u(x.dispatch_native), u(x.targets),
        u(x.targets_native), u(x.clears), u(x.clears_native), u(x.copies), u(x.copies_native), u(x.maps),
        u(x.maps_native), u(x.res_uav), u(x.res_native_obj), u(g_desc_hits));
}
} // namespace

void pso_release_shader(IShader* shader)
{
    if (!shader)
        return;
    RefCntAutoPtr<IShader> ref;
    ref.Attach(shader); // ссылка движка
    if (!g_alive.load())
        return; // кэш уже отпущен - отпустить сразу
    std::lock_guard guard(g_lock);
    g_released_shaders.push_back(std::move(ref));
}

// net882 (GD2): кольцо аргументов косвенных вызовов кадра - буфер USAGE_DEFAULT, запись UpdateBuffer (копия идёт в
// очереди до вызова), смещение обнуляется в конце кадра (pso_frame_end)
namespace
{
constexpr Uint32 kMultiArgsBytes = 4u << 20; // 4 МБ - ~210 тыс. вызовов за кадр
RefCntAutoPtr<IBuffer> g_multi_args;
Uint32 g_multi_offset = 0;
bool g_multi_failed = false;
std::atomic<u64> g_multi_calls{}, g_multi_draws{};
std::atomic<u64> g_tess_draws{}, g_tess_patches{}, g_tess_patches_last{}; // net1054 (T6)
} // namespace

// net1054 (T6): вне безымянного пространства имён - их зовут dx11R_Backend_Runtime.h и r2.cpp
void tess_note(unsigned patches)
{
    g_tess_draws.fetch_add(1, std::memory_order_relaxed);
    g_tess_patches.fetch_add(patches, std::memory_order_relaxed);
}
unsigned long long tess_patches_last() { return g_tess_patches_last.load(std::memory_order_relaxed); }

void state_foreign() { g_state_gen.fetch_add(1, std::memory_order_acq_rel); } // net877

void pso_frame_end()
{
    // net882 (GD2): кольцо аргументов - с начала; перепись - вызовов multi-draw и рисований в них за кадр
    g_multi_offset = 0;
    {
        // net1054 (T6): патчей с тесселяцией за кадр - в «прошлый кадр» (бюджет r_pom_tess_budget) и в перепись
        const u64 draws = g_tess_draws.exchange(0), patches = g_tess_patches.exchange(0);
        g_tess_patches_last.store(patches, std::memory_order_relaxed);
        if (frame_census::enabled())
        {
            frame_census::add_count("dg_tess", "draws", draws);
            frame_census::add_count("dg_tess", "patches", patches);
        }
    }
    if (frame_census::enabled())
    {
        frame_census::add_count("dg_draw", "multi_calls", g_multi_calls.exchange(0));
        frame_census::add_count("dg_draw", "multi_draws", g_multi_draws.exchange(0));
    }
    state_foreign(); // net877: кадр закончен - контексты сданы и сброшены
    // net876: счётчики пути вызова за кадр (разности)
    if (frame_census::enabled())
    {
        static u64 prev[4]{};
        const u64 now[4] = {g_draw_stats.dg_draws, g_draw_stats.srb_commits, g_draw_stats.srb_reused.load(),
            g_draw_stats.srb_same_as_last.load()};
        static const char* names[4] = {"draws", "srb_commits", "srb_reused", "srb_skipped"};
        for (int i = 0; i < 4; ++i)
        {
            frame_census::add_count("dg_draw", names[i], now[i] - prev[i]);
            prev[i] = now[i];
        }
    }
    // net844: шейдеры, отпущенные движком за кадр, - снять PSO с ними (ключ кэша на указателях), затем отпустить
    std::vector<RefCntAutoPtr<IShader>> drop;
    {
        std::lock_guard guard(g_lock);
        if (g_released_shaders.empty())
            return;
        for (const auto& sh : g_released_shaders)
            evict_shader(sh);
        g_shaders_released += g_released_shaders.size();
        drop.swap(g_released_shaders);
    }
}

void annotations_release(); // net846: метки GPU (ниже)

void pso_release()
{
    g_multi_args.Release(); // net882
    g_multi_failed = false;
    std::lock_guard guard(g_lock);
    log_stats("dg: pso"); // net850: кэш PSO (сборка, вытеснение)
    if (g_draw || g_draw_stats.applied)
    {
        const DrawStats& d = g_draw_stats;
        log_extra("dg: pso draw"); // net824
        // net845: родного пути в модуле DG нет - вызовы мимо Diligent видны здесь (ждём нули)
        Msg("%s dg: pso draw: applied %llu, no PSO %llu; draws by Diligent %llu, not drawn - extra vertex slots %llu, "
            "no buffer %llu; SRB commits %llu (reused %llu), not committed - view %llu, other %llu",
            (d.no_pso || d.slots || d.no_buffer || d.res_view || d.res_other) ? "~" : "*",
            (unsigned long long)d.applied.load(), (unsigned long long)d.no_pso.load(), (unsigned long long)d.dg_draws,
            (unsigned long long)d.slots, (unsigned long long)d.no_buffer, (unsigned long long)d.srb_commits,
            (unsigned long long)d.srb_reused.load(), (unsigned long long)d.res_view, (unsigned long long)d.res_other);
        {
            // net817: ресурсы шейдеров, чей вид не перевёлся - по убыванию
            std::vector<std::pair<std::string, u64>> v(g_view_fail_names.begin(), g_view_fail_names.end());
            std::sort(v.begin(), v.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
            for (size_t i = 0; i < v.size() && i < 16; ++i)
                Msg("~ dg: pso draw: view not via Diligent - %s x%llu", v[i].first.c_str(), (unsigned long long)v[i].second);
        }
        g_draw = false;
    }
    for (CtxRaster& r : g_raster) // net851
        r = CtxRaster{};
    g_tm = -1; // net851: следующее устройство может быть другим API
    {
        std::lock_guard sguard(g_stream_lock); // net852
        g_stream_mem.clear();
        if (const u64 n = g_stream_deferred_unmap.exchange(0)) // net855
            Msg("! dg: stream buffers written by a deferred context %llu times (expected 0)", (unsigned long long)n);
        // net866: ресурсы отложенных списков (состояние первого использования ставит немедленный), барьеры внутри
        // списков, ресурсы без отслеживаемого состояния (ждём 0)
        const u64 untracked = g_list_untracked.exchange(0);
        Msg("%s dg: deferred lists - resources set up by the immediate context %llu, barriers inside lists %llu, "
            "untracked %llu", untracked ? "!" : "*", (unsigned long long)g_extra_pending_targets.exchange(0),
            (unsigned long long)g_list_barriers.exchange(0), (unsigned long long)untracked);
        for (auto& v : g_list_uses) // ссылки - до конца устройства
            v.clear();
        for (auto& s : g_streams)
            s.store(nullptr, std::memory_order_relaxed);
    }
    g_cache.clear();
    g_cache_gen.fetch_add(1); // net822
    g_released_shaders.clear(); // net844
    annotations_release(); // net846
    g_alive = false;
}

void pso_log()
{
    std::lock_guard guard(g_lock);
    log_stats("dg_resources: pso");
}

// net823: рисование CBackend через Diligent - с подключением устройства. net850: только так (r_pso_draw, -dg_pso_draw,
// r_pso_shadow сняты)
void pso_draw_init()
{
    if (strstr(Core.Params, "-dg_pso_draw "))
        Msg("! dg: -dg_pso_draw is not supported since net843 - ignored");
    if (strstr(Core.Params, "-dg_pso_shadow"))
        Msg("! dg: -dg_pso_shadow is not supported since net850 - ignored");
    if (!diligent_device())
        Msg("! dg: Diligent is not attached - the DG module cannot draw");
    std::lock_guard guard(g_lock);
    g_draw_stats.~DrawStats(); // net822: счётчики - атомарные (быстрый путь без замка)
    new (&g_draw_stats) DrawStats();
    g_extra.~ExtraStats(); // net824
    new (&g_extra) ExtraStats();
    g_view_fail_names.clear(); // net817
    g_draw = true;
}

// net850: только путь Diligent (режимы 1-6 сняты): PSO, буферы, SRB - контекстом Diligent; 1 - всё поставлено,
// 0 - вызов не рисуется (нет PSO, буфер, лишние слоты), 2 - буферы стоят, SRB не закоммичен
int pso_draw_apply(unsigned long long key, const PsoState& s, IDeviceContext* ctx, unsigned stencil_ref)
{
    if (!draw_on() || !ctx)
        return 0;
    // net822: быстрый путь - запись PSO из потокового кэша (без общего замка); промах - под замком
    TlDraw& tl = tl_draw();
    // net876: замер частей - каждый 8-й вызов потока
    t_draw_sample = frame_census::enabled() && ((++tl.sample & 7u) == 0);
    u64 t_mark = t_draw_sample ? frame_census::now_ns() : 0;
    const auto mark = [&](const char* name) {
        if (!t_mark)
            return;
        const u64 n = frame_census::now_ns();
        frame_census::add_time("dg_draw", name, n - t_mark);
        t_mark = n;
    };
    const unsigned gen = g_cache_gen.load(std::memory_order_acquire);
    PsoEntry* ep = nullptr;
    if (const auto f = tl.entries.find(key); f != tl.entries.end())
        ep = f->second;
    std::unique_lock<std::mutex> lk(g_lock, std::defer_lock);
    if (!ep)
    {
        lk.lock();
        auto it = g_cache.find(key);
        if (it == g_cache.end())
        {
            build(key, s);
            it = g_cache.find(key);
        }
        ep = &it->second;
        if (g_cache_gen.load(std::memory_order_acquire) == gen)
            tl.entries[key] = ep;
    }
    PsoEntry& e = *ep;
    if (lk.owns_lock())
        lk.unlock(); // net822: дальше - контекст этого потока и запись PSO (живёт до вытеснения в конце кадра)
    if (!e.pso)
    {
        ++g_draw_stats.no_pso;
        return 0;
    }
    mark("lookup"); // net876
    tl_context(tl, ctx); // net822: контекст Diligent и его D3D11-интерфейс - кэш потока
    IDeviceContext* dctx = tl.ctx;
    if (tl.ctx11)
    {
        // бэкенд D3D11: проходы и ImGui ставят своё в обход кэша Diligent - кэш забыть; коэффициенты и трафарет -
        // движка (A3.5.4.4b: на D3D12/Vulkan не нужно)
        static const float blend_factor[4] = {0.f, 0.f, 0.f, 0.f}; // как у StateManager
        tl.ctx11->ForgetCachedState(blend_factor, stencil_ref);
    }
    else
        dctx->SetStencilRef(stencil_ref);
    // net877: повторы - только D3D12/Vulkan (на D3D11 кэш Diligent забыт выше) и пока поколение то же
    const unsigned sgen = g_state_gen.load(std::memory_order_acquire);
    const bool warm = !tl.ctx11 && draw_skip_on() && tl.last_ctx == dctx && tl.last_gen == sgen;
    if (!warm)
    {
        tl.last_ctx = dctx;
        tl.last_gen = sgen;
        tl.last_pso = nullptr;
        tl.last_vb = tl.last_ib = nullptr;
        t_draw_last.srb = nullptr;
    }
    const bool same_pso = warm && tl.last_pso == e.pso.RawPtr();
    if (!same_pso)
    {
        dctx->SetPipelineState(e.pso);
        tl.last_pso = e.pso.RawPtr();
        t_draw_last.srb = nullptr; // новый PSO - ресурсы коммитить заново
        if (e.bindless) // net889 (GD2.3): таблицы bindless (MUTABLE, состояния ведёт dg_bindless)
            if (IShaderResourceBinding* b = bindless_srb())
                dctx->CommitShaderResources(b, RESOURCE_STATE_TRANSITION_MODE_NONE);
    }
    mark("set_pso"); // net876
    ++g_draw_stats.applied;
    // net814 (A3.5.2.4): буферы ставит Diligent, вызов рисования - тоже (pso_draw_*); входной формат со слотами >0
    // (экземпляры) - вызов не рисуется
    if (e.other_slots)
    {
        ++g_draw_stats.slots;
        return 0;
    }
    IBuffer* vbs[1] = {s.vb};
    const Uint64 offsets[1] = {0};
    // net855: потоки на отложенных контекстах - без переходов (их состояние ведёт немедленный, см. unmap_stream).
    // net865: прочие буферы - тоже без переходов в списке; не в нужном состоянии - переход немедленным контекстом
    // перед исполнением списка (submit_deferred)
    RESOURCE_STATE_TRANSITION_MODE vtm = tm(), itm = tm();
    if (own_states(dctx)) // net866: учёт состояний списка (потоки - отдельно, их ведёт немедленный)
    {
        if (s.vb && !is_stream(s.vb))
            list_use(dctx, s.vb, false, RESOURCE_STATE_VERTEX_BUFFER);
        if (s.ib && !is_stream(s.ib))
            list_use(dctx, s.ib, false, RESOURCE_STATE_INDEX_BUFFER);
        vtm = itm = RESOURCE_STATE_TRANSITION_MODE_NONE;
    }
    if (!(warm && tl.last_vb == s.vb && tl.last_ib == s.ib)) // net877
    {
        dctx->SetVertexBuffers(0, 1, vbs, offsets, vtm, SET_VERTEX_BUFFERS_FLAG_RESET);
        dctx->SetIndexBuffer(s.ib, 0, itm);
        tl.last_vb = s.vb;
        tl.last_ib = s.ib;
    }
    mark("vb_ib"); // net876
    t_commit_ns = 0;
    const bool bound = bind_resources(e, ctx, dctx, s.binds, same_pso);
    if (!bound)
        t_draw_last.srb = nullptr;
    if (t_mark)
    {
        const u64 n = frame_census::now_ns();
        frame_census::add_time("dg_draw", "bind_total", n - t_mark);
        if (t_commit_ns)
            frame_census::add_time("dg_draw", "bind_commit", t_commit_ns);
        t_mark = n;
    }
    return bound ? 1 : 2; // net816/820/821
}

// mm8 (LW3d): индексы 32 бита - сетки мира библиотеки (pipeline/r2_lw_draw.cpp); флаг потока на время его вызовов
static thread_local bool tl_index32 = false;
void pso_index32(bool on) { tl_index32 = on; }

void pso_draw_indexed(IDeviceContext* ctx, unsigned index_count, unsigned start_index, int base_vertex,
    unsigned instances)
{
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx); // net822
    IDeviceContext* dctx = tl.ctx;
    if (!dctx)
        return;
    DrawIndexedAttribs a;
    a.NumIndices = index_count;
    a.IndexType = tl_index32 ? VT_UINT32 : VT_UINT16; // индексы движка - 16 бит (CBackend::set_Indices); mm8: мир библиотеки - 32
    a.FirstIndexLocation = start_index;
    a.BaseVertex = Uint32(base_vertex);
    a.NumInstances = instances;
    a.Flags = DRAW_FLAG_NONE;
    if (skip_no_targets(tl, "DrawIndexed")) // net1143
        return;
    const u64 td = t_draw_sample ? frame_census::now_ns() : 0; // net876: Diligent - корневые таблицы, динамические буферы
    dctx->DrawIndexed(a);
    if (td)
    {
        frame_census::add_time("dg_draw", "draw_indexed", frame_census::now_ns() - td);
        t_draw_sample = false;
    }
    ++g_draw_stats.dg_draws;
}

void pso_draw(IDeviceContext* ctx, unsigned vertex_count, unsigned start_vertex)
{
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx); // net822
    IDeviceContext* dctx = tl.ctx;
    if (!dctx)
        return;
    DrawAttribs a;
    a.NumVertices = vertex_count;
    a.StartVertexLocation = start_vertex;
    a.Flags = DRAW_FLAG_NONE;
    if (skip_no_targets(tl, "Draw")) // net1143
        return;
    dctx->Draw(a);
    ++g_draw_stats.dg_draws;
}

bool pso_draw_indexed_indirect(IDeviceContext* ctx, IBuffer* args, unsigned args_offset)
{
    state_foreign(); // net877
    IDeviceObject* o = args; // net845: сам буфер аргументов
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!o || !tl.ctx)
    {
        ++g_extra.indirect_native;
        return false;
    }
    DrawIndexedIndirectAttribs a;
    a.IndexType = VT_UINT16; // индексы движка - 16 бит
    a.pAttribsBuffer = static_cast<IBuffer*>(o);
    a.DrawArgsOffset = args_offset;
    a.DrawCount = 1;
    a.Flags = DRAW_FLAG_NONE;
    a.AttribsBufferStateTransitionMode = use_tm(tl.ctx);
    if (own_states(tl.ctx)) // net866
        list_use(tl.ctx, a.pAttribsBuffer, false, RESOURCE_STATE_INDIRECT_ARGUMENT);
    tl.ctx->DrawIndexedIndirect(a);
    ++g_extra.indirect;
    ++g_draw_stats.dg_draws;
    return true;
}


bool multi_draw_supported() { return !api_d3d11() && draw_on(); }

// net891 (GD3): корзина отбора на GPU - DrawIndexedIndirect по аргументам args[first..first+max) с числом вызовов из
// counts[count_offset] (пишет cs_gd3_cull); буферы уже в INDIRECT_ARGUMENT (gd3_cull). Только немедленный контекст
bool pso_draw_indexed_count(IDeviceContext* ctx, IBuffer* args, unsigned first, unsigned max_draws, IBuffer* counts,
    unsigned count_offset)
{
    if (!args || !counts || !max_draws || api_d3d11())
        return false;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    IDeviceContext* dctx = tl.ctx;
    if (!dctx || tl.ctx11)
        return false;
    // net896 (GD4): и отложенные контексты (каскады солнца) - буферы уже в INDIRECT_ARGUMENT (отбор на немедленном до
    // исполнения списка), список только заявляет состояние
    RESOURCE_STATE_TRANSITION_MODE m = RESOURCE_STATE_TRANSITION_MODE_VERIFY;
    if (own_states(dctx))
    {
        list_use(dctx, args, false, RESOURCE_STATE_INDIRECT_ARGUMENT);
        list_use(dctx, counts, false, RESOURCE_STATE_INDIRECT_ARGUMENT);
        m = RESOURCE_STATE_TRANSITION_MODE_NONE;
    }
    else if (dctx->GetDesc().IsDeferred)
        m = RESOURCE_STATE_TRANSITION_MODE_NONE;
    DrawIndexedIndirectAttribs a;
    a.IndexType = VT_UINT16;
    a.pAttribsBuffer = args;
    a.DrawArgsOffset = Uint64(first) * 20;
    a.DrawCount = max_draws;
    a.DrawArgsStride = 20;
    a.pCounterBuffer = counts;
    a.CounterOffset = count_offset;
    a.Flags = DRAW_FLAG_NONE;
    a.AttribsBufferStateTransitionMode = m;
    a.CounterBufferStateTransitionMode = m;
    dctx->DrawIndexedIndirect(a);
    g_multi_calls.fetch_add(1, std::memory_order_relaxed);
    ++g_draw_stats.dg_draws;
    return true;
}

bool pso_draw_indexed_multi(IDeviceContext* ctx, const void* args, unsigned count)
{
    if (!count || !args || api_d3d11())
        return false;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    IDeviceContext* dctx = tl.ctx;
    if (!dctx || tl.ctx11 || dctx->GetDesc().IsDeferred) // кольцо - одно на кадр, пишет только немедленный
        return false;
    if (!g_multi_args && !g_multi_failed)
    {
        BufferDesc d;
        d.Name = "dg multi-draw args";
        d.Size = kMultiArgsBytes;
        d.Usage = USAGE_DEFAULT;
        d.BindFlags = BIND_INDIRECT_DRAW_ARGS;
        diligent_device()->CreateBuffer(d, nullptr, &g_multi_args);
        g_multi_failed = !g_multi_args;
        if (g_multi_failed)
            Msg("! dg: multi-draw args buffer not created");
    }
    const Uint32 bytes = count * 20u;
    if (!g_multi_args || g_multi_offset + bytes > kMultiArgsBytes)
        return false;
    dctx->UpdateBuffer(g_multi_args, g_multi_offset, bytes, args, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawIndexedIndirectAttribs a;
    a.IndexType = VT_UINT16; // индексы движка - 16 бит
    a.pAttribsBuffer = g_multi_args;
    a.DrawArgsOffset = g_multi_offset;
    a.DrawCount = count;
    a.DrawArgsStride = 20;
    a.Flags = DRAW_FLAG_NONE;
    a.AttribsBufferStateTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    dctx->DrawIndexedIndirect(a);
    g_multi_offset += bytes;
    g_multi_calls.fetch_add(1, std::memory_order_relaxed);
    g_multi_draws.fetch_add(count, std::memory_order_relaxed);
    g_draw_stats.dg_draws += count;
    return true;
}

bool pso_compute_apply(unsigned long long key, const PsoState& s, IDeviceContext* ctx)
{
    state_foreign(); // net877
    if (!draw_on() || !ctx || !s.cs || !s.binds)
        return false;
    TlDraw& tl = tl_draw();
    const unsigned gen = g_cache_gen.load(std::memory_order_acquire);
    PsoEntry* ep = nullptr;
    if (const auto f = tl.entries.find(key); f != tl.entries.end())
        ep = f->second;
    std::unique_lock<std::mutex> lk(g_lock, std::defer_lock);
    if (!ep)
    {
        lk.lock();
        auto it = g_cache.find(key);
        if (it == g_cache.end())
        {
            build(key, s);
            it = g_cache.find(key);
        }
        ep = &it->second;
        if (g_cache_gen.load(std::memory_order_acquire) == gen)
            tl.entries[key] = ep;
    }
    PsoEntry& e = *ep;
    if (lk.owns_lock())
        lk.unlock();
    tl_context(tl, ctx);
    if (!e.pso || !e.sig || !tl.ctx || e.pso->GetDesc().PipelineType != PIPELINE_TYPE_COMPUTE)
    {
        ++g_extra.dispatch_native;
        return false;
    }
    if (tl.ctx11) // бэкенд D3D11 (net850: на других API не нужно)
    {
        static const float blend_factor[4] = {0.f, 0.f, 0.f, 0.f};
        tl.ctx11->ForgetCachedState(blend_factor, 0); // следующий вызов рисования снова забудет и поставит своё
    }
    tl.ctx->SetPipelineState(e.pso);
    if (!bind_resources(e, ctx, tl.ctx, s.binds, false))
    {
        ++g_extra.dispatch_native;
        return false;
    }
    return true;
}

void pso_dispatch(IDeviceContext* ctx, unsigned x, unsigned y, unsigned z)
{
    state_foreign(); // net877
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!tl.ctx)
        return;
    DispatchComputeAttribs a;
    a.ThreadGroupCountX = x;
    a.ThreadGroupCountY = y;
    a.ThreadGroupCountZ = z;
    tl.ctx->DispatchCompute(a);
    ++g_extra.dispatch;
}

// net851: область вывода и обрезка контекста движка - заново (после SetRenderTargets не-D3D11 и проходов DG)
void pso_raster_restore(IDeviceContext* ctx)
{
    state_foreign(); // net877
    if (!ctx)
        return;
    const int idx = diligent_context_index(ctx);
    if (idx < 0 || size_t(idx) >= kMaxCtx)
        return;
    const CtxRaster& r = g_raster[idx];
    if (r.has_vp)
        ctx->SetViewports(1, &r.vp, r.vp_w, r.vp_h);
    if (r.has_sc)
        ctx->SetScissorRects(1, &r.sc, r.sc_w, r.sc_h);
}

bool pso_set_targets(IDeviceContext* ctx, ITextureView* const* rt, unsigned count, ITextureView* zb)
{
    state_foreign(); // net877
    if (!draw_on())
        return false;
    TextureRegistry* textures = texture_registry();
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!textures || !tl.ctx)
    {
        ++g_extra.targets_native;
        return false;
    }
    ITextureView* views[8]{};
    Uint32 n = 0;
    for (unsigned i = 0; i < count && i < 8; ++i)
    {
        if (!rt[i])
            continue;
        views[i] = textures->find_view(rt[i]);
        if (!views[i])
        {
            ++g_extra.targets_native; // цепочка обмена, виды мимо реестра - движок
            return false;
        }
        n = i + 1;
    }
    ITextureView* ds = zb ? textures->find_view(zb) : nullptr;
    if (zb && !ds)
    {
        ++g_extra.targets_native;
        return false;
    }
    if (tl.ctx11)
        tl.ctx11->SetRenderTargetsKeepViewport(n, views, ds); // Diligent patch: область вывода - движка
    else
    {
        // net851 (A3.5.4.4b): D3D12/Vulkan - обычный SetRenderTargets (переходы целей - Diligent), область вывода и
        // обрезка движка - заново (Diligent сбросил их на размер цели)
        tl.ctx->SetRenderTargets(n, views, ds, target_tm(tl.ctx, views, n, ds)); // net855
        pso_raster_restore(tl.ctx);
    }
    tl.no_targets = n == 0 && !ds; // net1143
    ++g_extra.targets;
    return true;
}

// net1144: см. dg_diligent.h
void ui_bind_target(ITextureView* rt)
{
    IDeviceContext* ctx = diligent_context();
    if (!ctx || !diligent_device()->GetDeviceInfo().IsVulkanDevice())
        return;
    state_foreign();
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    TextureRegistry* textures = texture_registry();
    ITextureView* v = rt && textures ? textures->find_view(rt) : nullptr;
    RefCntAutoPtr<ITexture> bb;
    if (!v)
    {
        bb.Attach(back_buffer(0));
        v = bb ? bb->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET) : nullptr;
    }
    if (!v)
        return;
    ctx->SetRenderTargets(1, &v, nullptr, tm());
    tl.no_targets = false;
}

void pso_unbind_targets(IDeviceContext* ctx)
{
    state_foreign(); // net877
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!tl.ctx)
    {
        ++g_extra.targets_native;
        return;
    }
    if (tl.ctx11)
        tl.ctx11->SetRenderTargetsKeepViewport(0, nullptr, nullptr); // net846
    else
    {
        tl.ctx->SetRenderTargets(0, nullptr, nullptr, target_tm(tl.ctx, nullptr, 0, nullptr)); // net851/855
        pso_raster_restore(tl.ctx);
    }
    tl.no_targets = true; // net1143
    ++g_extra.targets;
}

// net848 (A3.5.4.3f): список команд отложенного контекста - средствами Diligent (на D3D11 - те же
// FinishCommandList/ExecuteCommandList без сохранения состояния); отложенный контекст снова открывается на очередь 0
// net1021: состояние ресурса из списка отложенного контекста - под SEH: после сброса устройства (vid_restart в уровне)
// запись списка указывала на неживой объект - нарушение доступа в submit_deferred (проход солнца), процесс SDK падал.
// Без объектов с деструкторами (SEH и раскрутка C++ в одной функции несовместимы)
std::atomic<u64> g_list_bad{0};
RESOURCE_STATE list_state_safe(IDeviceObject* obj, bool tex)
{
#if defined(XR_PLATFORM_WINDOWS)
    __try
    {
        return tex ? static_cast<ITexture*>(obj)->GetState() : static_cast<IBuffer*>(obj)->GetState();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        g_list_bad.fetch_add(1, std::memory_order_relaxed);
        return RESOURCE_STATE_UNKNOWN;
    }
#else
    return tex ? static_cast<ITexture*>(obj)->GetState() : static_cast<IBuffer*>(obj)->GetState();
#endif
}

void submit_deferred(IDeviceContext* deferred, IDeviceContext* immediate)
{
    state_foreign(); // net877
    if (!deferred || !immediate || deferred == immediate) // net855: контексты движка -> немедленный (без -dg_mt)
        return;
    ICommandList* list = nullptr;
    deferred->FinishCommandList(&list);
    // net855/866: ресурсы отложенного списка - в состояние первого использования в списке (свой барьер немедленного
    // контекста из отслеживаемого), потоки - в чтение; после исполнения отслеживаемое = последнее состояние в списке
    const int idx = diligent_context_index(deferred);
    ListUses* L = idx >= 0 && size_t(idx) < kMaxCtx ? &g_list_uses[idx] : nullptr;
    const bool own = tm() != RESOURCE_STATE_TRANSITION_MODE_NONE;
    auto tracked = [](const ListUse& u) { return list_state_safe(u.obj.RawPtr(), u.tex); }; // net1021
    const u64 bad0 = g_list_bad.load(std::memory_order_relaxed);
    if (own && list)
    {
        if (L)
        {
            for (const ListUse& u : L->v)
            {
                const RESOURCE_STATE cur = tracked(u);
                if (cur != RESOURCE_STATE_UNKNOWN && u.tex)
                    trace_state("submit", immediate, static_cast<ITexture*>(u.obj.RawPtr()), u.first);
                if (cur == RESOURCE_STATE_UNKNOWN)
                {
                    g_list_untracked.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                native_barrier(immediate, u.res, cur, u.first);
            }
            g_extra_pending_targets.fetch_add(L->v.size(), std::memory_order_relaxed);
        }
        std::vector<StateTransitionDesc> tr;
        for (const auto& s : g_streams)
        {
            IBuffer* b = s.load(std::memory_order_acquire);
            if (!b)
                break;
            tr.emplace_back(b, RESOURCE_STATE_UNKNOWN, stream_read_state(b), STATE_TRANSITION_FLAG_UPDATE_STATE);
        }
        if (!tr.empty())
            immediate->TransitionResourceStates(Uint32(tr.size()), tr.data());
    }
    if (list)
    {
        immediate->ExecuteCommandLists(1, &list);
        list->Release();
    }
    if (own && L)
    {
        if (list)
            for (const ListUse& u : L->v)
            {
                if (tracked(u) == RESOURCE_STATE_UNKNOWN)
                    continue;
                if (u.tex)
                    static_cast<ITexture*>(u.obj.RawPtr())->SetState(u.cur);
                else
                    static_cast<IBuffer*>(u.obj.RawPtr())->SetState(u.cur);
            }
        // net1021: были неживые записи - ссылки не отпускать (Release по мусорному указателю - то же падение), утечка
        // разовая; в лог
        if (const u64 bad = g_list_bad.load(std::memory_order_relaxed) - bad0)
        {
            for (ListUse& u : L->v)
                u.obj.Detach();
            static std::atomic<int> s_logged{0};
            if (s_logged.fetch_add(1) < 8)
                Msg("! dg: deferred list - %llu resource(s) not alive (after a device reset?) - skipped, refs dropped",
                    (unsigned long long)bad);
        }
        L->clear();
    }
    deferred->Begin(0);
}

// net848: сброс состояния контекста - InvalidateState Diligent (на D3D11 снимает шейдеры, цели, буферы, ресурсы)
void context_clear(IDeviceContext* ctx)
{
    invalidate_state(ctx);
}

// net1146: на Vulkan InvalidateState Diligent сбрасывает и текущий буфер команд (VulkanCommandBuffer::Reset) - всё записанное
// с последнего Flush пропадало (сцена рисовалась в пустоту, оставался интерфейс после последнего сброса); на D3D12 список
// команд остаётся. Перед сбросом - Flush (immediate-контексты; у отложенного Flush нет)
void invalidate_state(IDeviceContext* ctx)
{
    state_foreign(); // net877
    if (!ctx)
        return;
    // net1147: на Vulkan сброс Diligent не нужен вовсе: движок после Invalidate ставит цели, PSO и ресурсы заново, а Flush
    // перед каждым сбросом (net1146) давал десятки vkQueueSubmit за кадр и кадр 1,4 с (rp_sync упирался в r2_wait_timeout)
    if (diligent_device()->GetDeviceInfo().IsVulkanDevice())
    {
        // net1150: -dg_gpu_serial - на стыке проходов дождаться GPU; время - на имя последнего прохода DG (GpuScope)
        static const bool serial = strstr(Core.Params, "-dg_gpu_serial") != nullptr;
        if (serial && !ctx->GetDesc().IsDeferred)
        {
            extern thread_local const char* tl_gpu_scope;
            const u64 t0 = frame_census::now_ns();
            ctx->Flush();
            ctx->WaitForIdle();
            frame_census::add_time("dg_gpu_serial", tl_gpu_scope && *tl_gpu_scope ? tl_gpu_scope : "other", frame_census::now_ns() - t0);
            tl_gpu_scope = "";
        }
        return;
    }
    ctx->InvalidateState();
}

// net848: метки GPU - группы отладки Diligent (на D3D11 - ID3DUserDefinedAnnotation, на D3D12/Vulkan - свои)
void annotations_release() {}

void gpu_mark_begin(IDeviceContext* ctx, const wchar_t* name)
{
    if (!ctx || !name)
        return;
    char buf[128];
    unsigned i = 0;
    for (; name[i] && i + 1 < sizeof(buf); ++i)
        buf[i] = (name[i] < 128) ? char(name[i]) : '?';
    buf[i] = 0;
    ctx->BeginDebugGroup(buf);
}

void gpu_mark_end(IDeviceContext* ctx)
{
    if (ctx)
        ctx->EndDebugGroup();
}

namespace
{
// net847: родные виды объектов Diligent - бэкенд D3D11
template <class N, class V>
void natives_of(V* const* v, unsigned n, N** out)
{
    for (unsigned i = 0; i < n && i < 16; ++i)
    {
        out[i] = nullptr;
        if (v && v[i])
        {
            if constexpr (std::is_same_v<V, ITextureView>)
            {
                RefCntAutoPtr<ITextureViewD3D11> d(v[i], IID_TextureViewD3D11);
                out[i] = d ? static_cast<N*>(d->GetD3D11View()) : nullptr;
            }
            else
            {
                RefCntAutoPtr<IBufferViewD3D11> d(v[i], IID_BufferViewD3D11);
                out[i] = d ? static_cast<N*>(d->GetD3D11View()) : nullptr;
            }
        }
    }
}

void hazard_srv_native(ID3D11DeviceContext* ctx, unsigned stage, unsigned start, unsigned n,
    ID3D11ShaderResourceView* const* srv)
{
    switch (stage)
    {
    case 0: ctx->VSSetShaderResources(start, n, srv); break;
    case 1: ctx->PSSetShaderResources(start, n, srv); break;
    case 2: ctx->GSSetShaderResources(start, n, srv); break;
    case 3: ctx->HSSetShaderResources(start, n, srv); break;
    case 4: ctx->DSSetShaderResources(start, n, srv); break;
    default: ctx->CSSetShaderResources(start, n, srv); break;
    }
}
} // namespace

void hazard_cs_uav(IDeviceContext* dctx, unsigned start, unsigned n, ITextureView* const* uav,
    const unsigned* counts)
{
    ID3D11DeviceContext* ctx = native_context(dctx); // net848: бэкенд D3D11; иначе - барьеры Diligent
    if (!ctx || n > 16) // бэкенд D3D11: перепривязка снимает опасность (Diligent со своими UAV сам не снимает)
        return;
    ID3D11UnorderedAccessView* native[16]{};
    natives_of<ID3D11UnorderedAccessView>(uav, n, native);
    ctx->CSSetUnorderedAccessViews(start, n, native, counts);
}

void hazard_buffer_srv(IDeviceContext* dctx, unsigned stage, unsigned start, unsigned n, IBufferView* const* srv)
{
    ID3D11DeviceContext* ctx = native_context(dctx); // net848: бэкенд D3D11; иначе - барьеры Diligent
    if (!ctx || n > 16)
        return;
    ID3D11ShaderResourceView* native[16]{};
    natives_of<ID3D11ShaderResourceView>(srv, n, native);
    hazard_srv_native(ctx, stage, start, n, native);
}

void hazard_srv(IDeviceContext* dctx, unsigned stage, unsigned start, unsigned n, ITextureView* const* view)
{
    ID3D11DeviceContext* ctx = native_context(dctx); // net848: бэкенд D3D11; иначе - барьеры Diligent
    if (!ctx || n > 16)
        return;
    ID3D11ShaderResourceView* srv[16]{};
    natives_of<ID3D11ShaderResourceView>(view, n, srv);
    switch (stage)
    {
    case 0: ctx->VSSetShaderResources(start, n, srv); break;
    case 1: ctx->PSSetShaderResources(start, n, srv); break;
    case 2: ctx->GSSetShaderResources(start, n, srv); break;
    case 3: ctx->HSSetShaderResources(start, n, srv); break;
    case 4: ctx->DSSetShaderResources(start, n, srv); break;
    default: ctx->CSSetShaderResources(start, n, srv); break;
    }
}

bool pso_clear_rt(IDeviceContext* ctx, ITextureView* rt, const float* rgba)
{
    state_foreign(); // net877
    if (!draw_on() || !rt)
        return false;
    TextureRegistry* textures = texture_registry();
    ITextureView* v = textures ? textures->find_view(rt) : nullptr;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!v || !tl.ctx)
    {
        ++g_extra.clears_native;
        return false;
    }
    tl.ctx->ClearRenderTarget(v, rgba, target_tm(tl.ctx, &v, 1, nullptr)); // net855
    ++g_extra.clears;
    return true;
}

bool pso_clear_zb(IDeviceContext* ctx, ITextureView* zb, bool depth, bool stencil, float z,
    unsigned char st)
{
    state_foreign(); // net877
    if (!draw_on() || !zb)
        return false;
    TextureRegistry* textures = texture_registry();
    ITextureView* v = textures ? textures->find_view(zb) : nullptr;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!v || !tl.ctx)
    {
        ++g_extra.clears_native;
        return false;
    }
    CLEAR_DEPTH_STENCIL_FLAGS flags = CLEAR_DEPTH_FLAG_NONE;
    if (depth)
        flags |= CLEAR_DEPTH_FLAG;
    if (stencil)
        flags |= CLEAR_STENCIL_FLAG;
    tl.ctx->ClearDepthStencil(v, flags, z, Uint8(st), target_tm(tl.ctx, nullptr, 0, v)); // net855
    ++g_extra.clears;
    return true;
}

namespace
{
// net824: текстуры копии из реестра и контекст Diligent; false - копирует движок
bool copy_prepare(IDeviceContext* ctx, ITexture* dst, ITexture* src, ITexture*& d, ITexture*& s,
    IDeviceContext*& dctx)
{
    if (!draw_on() || !dst || !src)
        return false;
    TextureRegistry* textures = texture_registry();
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    d = textures ? textures->find(dst) : nullptr;
    s = textures ? textures->find(src) : nullptr;
    dctx = tl.ctx;
    if (!d || !s || !dctx)
    {
        ++g_extra.copies_native;
        return false;
    }
    return true;
}
} // namespace

bool pso_copy_resource(IDeviceContext* ctx, ITexture* dst, ITexture* src)
{
    state_foreign(); // net877
    ITexture* d = nullptr;
    ITexture* s = nullptr;
    IDeviceContext* dctx = nullptr;
    if (!copy_prepare(ctx, dst, src, d, s, dctx))
        return false;
    const TextureDesc& sd = s->GetDesc();
    const TextureDesc& dd = d->GetDesc();
    const bool vol = sd.Type == RESOURCE_DIM_TEX_3D;
    const Uint32 slices = vol ? 1 : sd.ArraySize;
    if (sd.Type != dd.Type || sd.MipLevels != dd.MipLevels || (!vol && sd.ArraySize != dd.ArraySize) ||
        sd.SampleCount != dd.SampleCount)
    {
        ++g_extra.copies_native;
        return false;
    }
    for (Uint32 slice = 0; slice < slices; ++slice)
        for (Uint32 mip = 0; mip < sd.MipLevels; ++mip)
        {
            CopyTextureAttribs a;
            a.pSrcTexture = s;
            a.SrcMipLevel = mip;
            a.SrcSlice = slice;
            a.pDstTexture = d;
            a.DstMipLevel = mip;
            a.DstSlice = slice;
            a.SrcTextureTransitionMode = a.DstTextureTransitionMode = use_tm(dctx); // net851/866
            if (own_states(dctx))
            {
                list_use(dctx, s, true, RESOURCE_STATE_COPY_SOURCE);
                list_use(dctx, d, true, RESOURCE_STATE_COPY_DEST);
            }
            dctx->CopyTexture(a);
        }
    ++g_extra.copies;
    return true;
}

bool pso_copy_region(IDeviceContext* ctx, ITexture* dst, unsigned dst_sub, unsigned x, unsigned y,
    unsigned z, ITexture* src, unsigned src_sub, const rhi::Box* box) // net858
{
    state_foreign(); // net877
    ITexture* d = nullptr;
    ITexture* s = nullptr;
    IDeviceContext* dctx = nullptr;
    if (!copy_prepare(ctx, dst, src, d, s, dctx))
        return false;
    const Uint32 smips = std::max<Uint32>(1, s->GetDesc().MipLevels);
    const Uint32 dmips = std::max<Uint32>(1, d->GetDesc().MipLevels);
    Box b;
    CopyTextureAttribs a;
    a.pSrcTexture = s;
    a.SrcMipLevel = src_sub % smips;
    a.SrcSlice = src_sub / smips;
    if (box)
    {
        b.MinX = box->left, b.MaxX = box->right;
        b.MinY = box->top, b.MaxY = box->bottom;
        b.MinZ = box->front, b.MaxZ = box->back;
        a.pSrcBox = &b;
    }
    a.pDstTexture = d;
    a.DstMipLevel = dst_sub % dmips;
    a.DstSlice = dst_sub / dmips;
    a.DstX = x;
    a.DstY = y;
    a.DstZ = z;
    a.SrcTextureTransitionMode = a.DstTextureTransitionMode = use_tm(dctx); // net851/866
    if (own_states(dctx))
    {
        list_use(dctx, s, true, RESOURCE_STATE_COPY_SOURCE);
        list_use(dctx, d, true, RESOURCE_STATE_COPY_DEST);
    }
    dctx->CopyTexture(a);
    ++g_extra.copies;
    return true;
}

bool pso_resolve(IDeviceContext* ctx, ITexture* dst, unsigned dst_sub, ITexture* src,
    unsigned src_sub, int dxgi_format)
{
    state_foreign(); // net877
    ITexture* d = nullptr;
    ITexture* s = nullptr;
    IDeviceContext* dctx = nullptr;
    if (!copy_prepare(ctx, dst, src, d, s, dctx))
        return false;
    const auto fmt = static_cast<TEXTURE_FORMAT>(tex_format_from_dxgi(dxgi_format));
    if (dxgi_format && fmt == TEX_FORMAT_UNKNOWN)
    {
        ++g_extra.copies_native;
        return false;
    }
    const Uint32 smips = std::max<Uint32>(1, s->GetDesc().MipLevels);
    const Uint32 dmips = std::max<Uint32>(1, d->GetDesc().MipLevels);
    ResolveTextureSubresourceAttribs a;
    a.SrcMipLevel = src_sub % smips;
    a.SrcSlice = src_sub / smips;
    a.DstMipLevel = dst_sub % dmips;
    a.DstSlice = dst_sub / dmips;
    a.Format = fmt;
    a.SrcTextureTransitionMode = a.DstTextureTransitionMode = use_tm(dctx); // net851/866
    if (own_states(dctx))
    {
        list_use(dctx, s, true, RESOURCE_STATE_RESOLVE_SOURCE);
        list_use(dctx, d, true, RESOURCE_STATE_RESOLVE_DEST);
    }
    dctx->ResolveTextureSubresource(s, d, a);
    ++g_extra.copies;
    return true;
}

// net836 (A3.5.3.5f) -----------------------------------------------------------------------------------------------
int format_support(int dxgi_format, unsigned bits)
{
    IRenderDevice* dev = diligent_device();
    if (!dev)
        return -1;
    // net860: биты - rhi::FORMAT_SUPPORT_* (TYPED_UNORDERED_ACCESS_VIEW был 0x40000000 - это VIDEO_ENCODER D3D11;
    // запрос UAV уходил в родную проверку)
    constexpr unsigned kTex2D = rhi::FORMAT_SUPPORT_TEXTURE2D, kSample = rhi::FORMAT_SUPPORT_SHADER_SAMPLE,
                       kRT = rhi::FORMAT_SUPPORT_RENDER_TARGET, kDS = rhi::FORMAT_SUPPORT_DEPTH_STENCIL,
                       kMSRT = rhi::FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET,
                       kTypedUAV = rhi::FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW;
    if (bits & ~(kTex2D | kSample | kRT | kDS | kMSRT | kTypedUAV))
        return -1; // DISPLAY и прочее - не по сведениям Diligent
    const auto fmt = static_cast<TEXTURE_FORMAT>(tex_format_from_dxgi(dxgi_format));
    if (fmt == TEX_FORMAT_UNKNOWN)
        return -1;
    const TextureFormatInfoExt& fi = dev->GetTextureFormatInfoExt(fmt);
    // net838: Diligent только подтверждает. Его отказ не окончателен: typeless-глубина (R24G8/R32/R16_TYPELESS)
    // не несёт BIND_DEPTH_STENCIL в его сведениях, а прежняя проверка D3D11 - "любой из битов". Иначе
    // CRT::create молча не создавал rt_smap_depth / rt_MSAADepth -> вылет в phase_smap_direct
    if (!fi.Supported)
        return -1;
    if ((bits & kTex2D) && !(fi.Dimensions & RESOURCE_DIMENSION_SUPPORT_TEX_2D))
        return -1;
    if ((bits & kSample) && !(fi.BindFlags & BIND_SHADER_RESOURCE))
        return -1;
    if ((bits & kRT) && !(fi.BindFlags & BIND_RENDER_TARGET))
        return -1;
    if ((bits & kDS) && !(fi.BindFlags & BIND_DEPTH_STENCIL))
        return -1;
    if ((bits & kTypedUAV) && !(fi.BindFlags & BIND_UNORDERED_ACCESS))
        return -1;
    if ((bits & kMSRT) && !((fi.BindFlags & BIND_RENDER_TARGET) && (fi.SampleCounts & ~SAMPLE_COUNT_1)))
        return -1;
    return 1;
}

// net849 (A3.5.4.4a): окончательный ответ для CHW::CheckFormatSupport - Diligent подтверждает, остальное (DISPLAY,
// отказ Diligent по typeless-глубине) - родная проверка бэкенда D3D11; без неё (D3D12/Vulkan, позже) - что знает Diligent
bool format_supported(int dxgi_format, unsigned bits)
{
    if (format_support(dxgi_format, bits) > 0)
        return true;
    if (ID3D11Device* d = native_device())
    {
        UINT supports = 0;
        return SUCCEEDED(d->CheckFormatSupport(DXGI_FORMAT(dxgi_format), &supports)) && (supports & bits);
    }
    if (ID3D12Device* d12 = native_device12()) // net852: биты D3D12_FORMAT_SUPPORT1 - те же, что у D3D11
    {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT fs{DXGI_FORMAT(dxgi_format)};
        return SUCCEEDED(d12->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &fs, sizeof(fs))) &&
            (unsigned(fs.Support1) & bits);
    }
    IRenderDevice* dev = diligent_device();
    const auto fmt = static_cast<TEXTURE_FORMAT>(tex_format_from_dxgi(dxgi_format));
    return dev && fmt != TEX_FORMAT_UNKNOWN && dev->GetTextureFormatInfoExt(fmt).Supported;
}

void* map_texture(IDeviceContext* ctx, ITexture* texture, bool read, unsigned& row_pitch)
{
    state_foreign(); // net877
    if (!draw_on() || !texture)
        return nullptr;
    TextureRegistry* textures = texture_registry();
    ITexture* t = textures ? textures->find(texture) : nullptr;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!t || !tl.ctx)
        return nullptr;
    // net851 (A3.5.4.4b): чтение на D3D12/Vulkan - сначала дождаться GPU (D3D11 ждёт в Map сам); только немедленный
    if (read && !tl.ctx11 && !tl.ctx->GetDesc().IsDeferred)
    {
        tl.ctx->WaitForIdle();
        dred_check("map_texture"); // net1048
    }
    MappedTextureSubresource m;
    tl.ctx->MapTextureSubresource(t, 0, 0, read ? MAP_READ : MAP_WRITE, read ? MAP_FLAG_NONE : MAP_FLAG_DISCARD,
        nullptr, m);
    row_pitch = unsigned(m.Stride);
    return m.pData;
}

void* map_texture_ready(IDeviceContext* ctx, ITexture* texture, unsigned& row_pitch) // net928
{
    state_foreign();
    if (!draw_on() || !texture)
        return nullptr;
    TextureRegistry* textures = texture_registry();
    ITexture* t = textures ? textures->find(texture) : nullptr;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!t || !tl.ctx)
        return nullptr;
    MappedTextureSubresource m;
    // DO_NOT_WAIT: копия по забору готова (D3D11 без него ждал бы сам; D3D12/Vulkan с ним не пишут предупреждение)
    tl.ctx->MapTextureSubresource(t, 0, 0, MAP_READ, MAP_FLAG_DO_NOT_WAIT, nullptr, m);
    row_pitch = unsigned(m.Stride);
    return m.pData;
}

void unmap_texture(IDeviceContext* ctx, ITexture* texture)
{
    state_foreign(); // net877
    TextureRegistry* textures = texture_registry();
    ITexture* t = textures ? textures->find(texture) : nullptr;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (t && tl.ctx)
        tl.ctx->UnmapTextureSubresource(t, 0, 0);
}

// net831 (A3.5.3.5): область вывода и обрезка - контекстом Diligent
bool pso_set_viewport(IDeviceContext* ctx, float x, float y, float w, float h, float zmin, float zmax)
{
    if (!draw_on())
        return false;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!tl.ctx)
        return false;
    Viewport vp;
    vp.TopLeftX = x;
    vp.TopLeftY = y;
    vp.Width = w;
    vp.Height = h;
    vp.MinDepth = zmin;
    vp.MaxDepth = zmax;
    tl.ctx->SetViewports(1, &vp, Uint32(x + w), Uint32(y + h));
    if (const int idx = diligent_context_index(tl.ctx); idx >= 0 && size_t(idx) < kMaxCtx) // net851
    {
        CtxRaster& r = g_raster[idx];
        r.vp = vp;
        r.vp_w = Uint32(x + w);
        r.vp_h = Uint32(y + h);
        r.has_vp = true;
    }
    return true;
}

bool pso_set_scissor(IDeviceContext* ctx, int l, int t, int r, int b)
{
    if (!draw_on())
        return false;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!tl.ctx)
        return false;
    Rect rc{l, t, r, b};
    tl.ctx->SetScissorRects(1, &rc, Uint32(r > 0 ? r : 1), Uint32(b > 0 ? b : 1));
    if (const int idx = diligent_context_index(tl.ctx); idx >= 0 && size_t(idx) < kMaxCtx) // net851
    {
        CtxRaster& cr = g_raster[idx];
        cr.sc = rc;
        cr.sc_w = Uint32(r > 0 ? r : 1);
        cr.sc_h = Uint32(b > 0 ? b : 1);
        cr.has_sc = true;
    }
    return true;
}

// net828 (A3.5.3.3): запись в буферы движка (константы, потоковые вершины/индексы) - MapBuffer контекста Diligent
void* buffer_handle(IBuffer* buffer) { return buffer; } // net845

void* map_buffer(IDeviceContext* ctx, void* handle, bool discard)
{
    if (!handle || !draw_on())
        return nullptr;
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!tl.ctx)
    {
        g_extra.maps_native.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    if (static_cast<IBuffer*>(handle)->GetDesc().BindFlags & (BIND_VERTEX_BUFFER | BIND_INDEX_BUFFER))
        state_foreign(); // net877: буфер вершин / индексов - новый адрес после DISCARD
    PVoid p = nullptr;
    tl.ctx->MapBuffer(static_cast<IBuffer*>(handle), MAP_WRITE, discard ? MAP_FLAG_DISCARD : MAP_FLAG_NO_OVERWRITE, p);
    if (!p)
    {
        g_extra.maps_native.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    g_extra.maps.fetch_add(1, std::memory_order_relaxed);
    return p;
}

void unmap_buffer(IDeviceContext* ctx, void* handle)
{
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (tl.ctx && handle)
        tl.ctx->UnmapBuffer(static_cast<IBuffer*>(handle), MAP_WRITE);
}

// net852 (A3.5.4.4c) ------------------------------------------------------------------------------------------------
void* map_stream(IDeviceContext* ctx, void* handle, unsigned offset, unsigned size, bool discard)
{
    IBuffer* b = static_cast<IBuffer*>(handle);
    if (!b || !draw_on())
        return nullptr;
    if (b->GetDesc().Usage == USAGE_DYNAMIC) // D3D11: как раньше
    {
        void* p = map_buffer(ctx, handle, discard);
        return p ? static_cast<unsigned char*>(p) + offset : nullptr;
    }
    if (!size || offset + size > b->GetDesc().Size)
        return nullptr;
    std::lock_guard guard(g_stream_lock);
    stream_register(b); // net855
    std::vector<unsigned char>& mem = g_stream_mem[b];
    if (mem.size() < size)
        mem.resize(size);
    g_extra.maps.fetch_add(1, std::memory_order_relaxed);
    return mem.data();
}

void unmap_stream(IDeviceContext* ctx, void* handle, unsigned offset, unsigned size)
{
    state_foreign(); // net877
    IBuffer* b = static_cast<IBuffer*>(handle);
    if (!b)
        return;
    if (b->GetDesc().Usage == USAGE_DYNAMIC)
    {
        unmap_buffer(ctx, handle);
        return;
    }
    TlDraw& tl = tl_draw();
    tl_context(tl, ctx);
    if (!tl.ctx || !size)
        return;
    std::lock_guard guard(g_stream_lock);
    const auto it = g_stream_mem.find(b);
    if (it == g_stream_mem.end() || it->second.size() < size)
        return;
    tl.ctx->UpdateBuffer(b, offset, size, it->second.data(), tm());
    if (tl.ctx->GetDesc().IsDeferred)
    {
        g_stream_deferred_unmap.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    // net855: обратно в чтение - в submit_deferred, один раз перед исполнением отложенных списков (переход после
    // каждой записи давал пары барьеров "в чтение / в копию" в одной пачке - слой: kind 1008)
}

// net1022: тихий вылет после RESET - в g_streams оставался сырой указатель уничтоженного потока, submit_deferred
// (проход солнца) читал его GetDesc(). Поток снимается при уничтожении; список уплотняется (обход - до первого пустого)
void stream_forget(void* handle)
{
    IBuffer* b = static_cast<IBuffer*>(handle);
    if (!b)
        return;
    std::lock_guard guard(g_stream_lock);
    g_stream_mem.erase(b);
    size_t i = 0;
    for (; i < kMaxStreams; ++i)
    {
        IBuffer* v = g_streams[i].load(std::memory_order_relaxed);
        if (!v)
            return;
        if (v == b)
            break;
    }
    if (i == kMaxStreams)
        return;
    for (; i + 1 < kMaxStreams; ++i)
        g_streams[i].store(g_streams[i + 1].load(std::memory_order_relaxed), std::memory_order_release);
    g_streams[kMaxStreams - 1].store(nullptr, std::memory_order_release);
}

} // namespace xray::render::dg
