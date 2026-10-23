#include "stdafx.h"
#include "xrAnimation/SkeletonPose.h" // net406

#include "D3DXRenderBase.h"
#include "DeviceObjectCounters.h"
#include "RenderHolderCounters.h"
#include "RendererRebuildable.h" // net855: release_at_exit
#include "D3DUtils.h"
#include "dxUIRender.h"
#include "Include/xrEngine/IGameFont.hpp"
#include "Include/xrEngine/IPerformanceAlert.hpp"
#include "xrCore/frame_census.h" // net335: время GPU по маркерам
#if defined(USE_DX11) && defined(XR_RENDER_DG)
#include "Layers/xrRenderPC_DG/dg_diligent.h" // net829: метки времени - IQuery Diligent
#endif

// net332: загрузка RenderDoc перенесена в xrEngine (RenderDocCapture.cpp) - общая для всех рендеров

namespace xray::render
{
u32 g_device_objects[dok_count] = {};

int g_render_holders[rhk_count] = {};
const char* g_render_holder_names[rhk_count] = {
    "visual", "dm", "ros", "light", "glow",
    "ui_shader", "ui_video", "stat_graph", "wm_array", "flare",
    "tbolt", "tbolt_desc", "rain", "lens_flare", "imgui",
    "environment", "env_desc", "font", "obj_space", "rml",
};
}

namespace xray::render::RENDER_NAMESPACE
{
// net335 (B2.4, doc/render_plan.md): время GPU по маркерам кадра. Вокруг каждого
// MarkerBegin/MarkerEnd (фазы движка и фазы рендера rp_*) - пара меток времени на
// непосредственном контексте; результат читается без ожидания через несколько кадров и
// идёт в перепись: семья gpu (кадр целиком и маркеры движка) и gpu_rp (фазы rp_*), мс GPU
// за кадр. Работает только при -frame_diag. Оговорка: работа, записанная в отложенные
// контексты (r2_mt_render), попадает во время той фазы, где список команд исполнен.
namespace gpu_timer
{
#if XR_DIAG // net750: метки времени GPU - только Debug/Mixed
constexpr u32 frames_in_flight = 5;
constexpr u32 max_spans = 320; // net347: было 64 - основной проход по шейдерам даёт ~150 отрезков
constexpr u32 max_marks = max_spans * 2;
constexpr u32 max_depth = 16;
constexpr u16 no_span = u16(-1);

struct Frame
{
#if defined(USE_DX11)
#ifndef XR_RENDER_DG
    rhi::Query* disjoint{}; // net842: в модуле DG непрерывность меток - у Diligent (частота метки 0)
#endif
    rhi::Query* stamps[max_marks]{};
#elif defined(USE_OGL)
    GLuint stamps[max_marks]{};
    bool created{};
#endif
    pcstr names[max_spans]{};
    u16 begin_mark[max_spans]{};
    u16 end_mark[max_spans]{};
    u32 marks{};
    u32 spans{};
    bool pending{};
};

Frame frames[frames_in_flight];
u32 current = 0;
bool active = false;
u16 stack[max_depth]{};
u32 depth = 0;
u32 dropped = 0; // кадров, чьи метки не успели прочитаться до повторного использования

u16 stamp(Frame& f)
{
    if (f.marks >= max_marks)
        return no_span;
    const u32 i = f.marks++;
#if defined(USE_DX11)
    if (!f.stamps[i])
    {
#ifdef XR_RENDER_DG
        f.stamps[i] = xray::render::dg::create_query(D3D_QUERY_TIMESTAMP); // net829/842: метка - IQuery Diligent
        if (!f.stamps[i])
            return no_span;
#else
        D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP, 0};
        if (FAILED(HW.pDevice->CreateQuery(&desc, &f.stamps[i])))
            return no_span;
#endif
    }
#ifdef XR_RENDER_DG
    (void)xray::render::dg::query_end(f.stamps[i]);
#else
    HW.get_context(CHW::IMM_CTX_ID)->End(f.stamps[i]);
#endif
#elif defined(USE_OGL)
    glQueryCounter(f.stamps[i], GL_TIMESTAMP);
#endif
    return u16(i);
}

void begin_span(pcstr name)
{
    if (!active)
        return;
    Frame& f = frames[current];
    u16 span = no_span;
    if (f.spans < max_spans)
    {
        const u16 mark = stamp(f);
        if (mark != no_span)
        {
            span = u16(f.spans++);
            f.names[span] = name ? name : "marker";
            f.begin_mark[span] = mark;
            f.end_mark[span] = no_span;
        }
    }
    if (depth < max_depth)
        stack[depth] = span;
    ++depth;
}

void end_span()
{
    if (!active || depth == 0)
        return;
    --depth;
    const u16 span = depth < max_depth ? stack[depth] : no_span;
    if (span == no_span)
        return;
    Frame& f = frames[current];
    f.end_mark[span] = stamp(f);
}

// Результат кадра в перепись; false - GPU ещё не дошёл, читать позже
bool collect(Frame& f)
{
    double to_ns = 1.0;
#if defined(USE_DX11)
#ifndef XR_RENDER_DG
    rhi::Context* ctx = HW.get_context(CHW::IMM_CTX_ID);
#endif
    // net829: метки Diligent - частота у каждой метки (непрерывность - запрос DISJOINT Diligent, кончается в
    // FinishFrame); свой DISJOINT - только для родных меток
    bool dg_stamps = false;
#ifdef XR_RENDER_DG
    if (f.marks)
    {
        unsigned long long freq = 0;
        u64 v0 = 0;
        const int r = xray::render::dg::query_get(f.stamps[0], &v0, sizeof(v0), &freq);
        if (r != 1)
            return false; // net842: 0 - не готов; -1 - метки нет (не бывает)
        // r == 1
        {
            dg_stamps = true;
            if (!freq)
            {
                f.pending = false;
                return true;
            }
            to_ns = 1e9 / double(freq);
        }
    }
#endif
#ifndef XR_RENDER_DG
    if (!dg_stamps)
    {
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
    if (ctx->GetData(f.disjoint, &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
        return false;
    if (dj.Disjoint || !dj.Frequency)
    {
        f.pending = false; // частота менялась - кадр не в счёт
        return true;
    }
    to_ns = 1e9 / double(dj.Frequency);
    }
#endif
#endif
    u64 value[max_marks];
    for (u32 i = 0; i < f.marks; ++i)
    {
#if defined(USE_DX11)
#ifdef XR_RENDER_DG
        if (dg_stamps)
        {
            if (xray::render::dg::query_get(f.stamps[i], &value[i], sizeof(u64)) != 1)
                return false;
            continue;
        }
        return false;
#else
        if (ctx->GetData(f.stamps[i], &value[i], sizeof(u64), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
            return false;
#endif
#elif defined(USE_OGL)
        GLint ready = 0;
        glGetQueryObjectiv(f.stamps[i], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (!ready)
            return false;
        GLuint64 v = 0;
        glGetQueryObjectui64v(f.stamps[i], GL_QUERY_RESULT, &v);
        value[i] = v;
#endif
    }
    for (u32 s = 0; s < f.spans; ++s)
    {
        if (f.end_mark[s] == no_span)
            continue;
        const u64 a = value[f.begin_mark[s]], b = value[f.end_mark[s]];
        const u64 ns = b > a ? u64(double(b - a) * to_ns) : 0;
        const pcstr name = f.names[s];
        const bool phase = name[0] == 'r' && name[1] == 'p' && name[2] == '_';
        const bool gb = name[0] == 'g' && name[1] == 'b' && name[2] == ':'; // net347
        const bool cb = name[0] == 'c' && name[1] == 'b' && name[2] == '_'; // net350: подфазы combine
        const bool sn = name[0] == 's' && name[1] == 'n' && name[2] == ':'; // net453: каскады солнца
        frame_census::add_time(phase ? "gpu_rp" : gb ? "gpu_gb" : cb ? "gpu_cb" : sn ? "gpu_sun" : "gpu", name, ns);
    }
    f.pending = false;
    return true;
}

void frame_begin()
{
    active = frame_census::enabled();
    depth = 0;
    if (!active)
        return;
    Frame& f = frames[current];
    if (f.pending && !collect(f))
    {
        f.pending = false;
        ++dropped;
    }
#if defined(USE_DX11) && !defined(XR_RENDER_DG)
    if (!f.disjoint)
    {
        D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        if (FAILED(HW.pDevice->CreateQuery(&desc, &f.disjoint)))
        {
            active = false;
            return;
        }
    }
    HW.get_context(CHW::IMM_CTX_ID)->Begin(f.disjoint);
#elif defined(USE_OGL)
    if (!f.created)
    {
        glGenQueries(max_marks, f.stamps);
        f.created = true;
    }
#endif
    f.marks = 0;
    f.spans = 0;
    begin_span("frame");
}

void frame_end()
{
    if (!active)
        return;
    while (depth > 1) // незакрытые маркеры - закрыть, чтобы кадр читался
        end_span();
    end_span(); // "frame"
    Frame& f = frames[current];
#if defined(USE_DX11) && !defined(XR_RENDER_DG)
    HW.get_context(CHW::IMM_CTX_ID)->End(f.disjoint);
#endif
    f.pending = true;
    current = (current + 1) % frames_in_flight;
    active = false;
    // один кадр в перепись за кадр - самый старый готовый (иначе два кадра сложились бы в одно окно)
    for (u32 k = 0; k < frames_in_flight; ++k)
    {
        Frame& old = frames[(current + k) % frames_in_flight];
        if (old.pending)
        {
            collect(old);
            break;
        }
    }
}

void release()
{
    for (Frame& f : frames)
    {
#if defined(USE_DX11)
#ifdef XR_RENDER_DG
        for (rhi::Query*& q : f.stamps)
        {
            xray::render::dg::release_query(q); // net842: ссылка движка на IQuery
            q = nullptr;
        }
#else
        _RELEASE(f.disjoint);
        for (rhi::Query*& q : f.stamps)
            _RELEASE(q);
#endif
#elif defined(USE_OGL)
        if (f.created)
            glDeleteQueries(max_marks, f.stamps);
        f.created = false;
#endif
        f.pending = false;
        f.marks = f.spans = 0;
    }
    active = false;
    depth = 0;
}
#else
inline void begin_span(pcstr) {}
inline void end_span() {}
inline void frame_begin() {}
inline void frame_end() {}
inline void release() {}
#endif // XR_DIAG
} // namespace gpu_timer

void D3DXRenderBase::setGamma(float fGamma)
{
    m_Gamma.Gamma(fGamma);
}

void D3DXRenderBase::setBrightness(float fGamma)
{
    m_Gamma.Brightness(fGamma);
}

void D3DXRenderBase::setContrast(float fGamma)
{
    m_Gamma.Contrast(fGamma);
}

void D3DXRenderBase::updateGamma()
{
    m_Gamma.Update();
}

void D3DXRenderBase::OnDeviceDestroy(bool bKeepTextures)
{
    log_device_refs_named("OnDeviceDestroy entry");
    gpu_timer::release(); // net335: запросы времени - до сноса устройства
    if (!GEnv.isDedicatedServer)
    {
        UIRenderImpl.DestroyUIGeom();
        DUImpl.OnDeviceDestroy();
        m_PortalFadeGeom.destroy();
        m_PortalFadeShader.destroy();
        m_SelectionShader.destroy();
        m_WireShader.destroy();
    }
    log_device_refs_named("after engine geom");
    destroy();
    log_device_refs_named("after CRender::destroy");

    Resources->OnDeviceDestroy(bKeepTextures);
    log_device_refs_named("after Resources->ODD");
#if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.OnDeviceDestroy();
    }
#else
    RCache.OnDeviceDestroy();
#endif

    log_device_refs_named("after cmd lists");

    // Quad
    QuadIB.Release();

    // streams
    Index.Destroy();
    Vertex.Destroy();

    log_device_refs_named("OnDeviceDestroy exit");
}

// Опись держателей печатается безусловно в момент сноса рендера: это тот самый
// список объектов, которые после свопа будут принадлежать мёртвому модулю, и
// он нужен в логе независимо от того, включил ли кто-нибудь наблюдение.
void D3DXRenderBase::log_render_holders(pcstr when)
{
    using namespace xray::render;

    string512 line;
    line[0] = 0;
    int total = 0;
    for (int k = 0; k < rhk_count; ++k)
    {
        if (g_render_holders[k] == 0)
            continue;
        total += g_render_holders[k];
        string64 one;
        xr_sprintf(one, " %s=%d", g_render_holder_names[k], g_render_holders[k]);
        xr_strcat(line, one);
    }
    DiagMsg("~ render holders (%s): total=%d%s", when, total, line[0] ? line : " (none)");
}

void D3DXRenderBase::Destroy()
{
    log_render_holders("renderer teardown");
    renderer_rebuildable::release_at_exit(); // net855: ui_actor_pda и т.п. - до ~CResourceManager
    log_device_refs_named("Destroy entry");
    FlushLog();
    xr_delete(Resources);
    log_device_refs_named("after ~CResourceManager");
    FlushLog();
    HW.DestroyDevice();
}

// Долг по сбросу устройства: движок переживает примерно половину рестартов,
// дальше CreateTexture2D возвращает "Not enough memory resources" на пустой
// сцене при 8 ГБ на карте. Путь сброса при этом корректен - цель удаляется до
// HW.Reset() и создаётся после, - значит ресурсы предыдущего устройства кто-то
// держит.
//
// Приборы для ответа в коде были, но не работали, и по разным причинам:
//   * _SHOW_REF компилируется в Release (MASTER_GOLD выключен), но оба вызова
//     здесь стояли под "#if defined(DEBUG)" - то есть в Release их не было;
//   * Resources->Dump(true) как раз печатался, но только ПОСЛЕ сброса. Пары
//     "до/после" не получалось, а без неё цифра ничего не значит: в логе
//     8 сентября два дампа отличаются втрое просто потому, что второй снят
//     после загрузки уровня, а первый - до.
//
// Здесь снимается именно пара, с номером сброса, чтобы её можно было
// сопоставить. Растущее число живых ссылок между парами и есть ответ.
// Первый замер ответил на вопрос «растёт ли»: за десять сбросов ссылки на
// устройство выросли с 11201 до 12751, то есть примерно на 257 за цикл, при
// том что опись ресурсного менеджера стоит на месте (textures 1227 -> 1228,
// rtargets 27 -> 27, ps 213 -> 213). Значит держит не CResourceManager, а
// что-то, что он не учитывает.
//
// Второй вопрос - в какой фазе. Отсюда промежуточные отметки: одна цифра до и
// после сброса говорит, что утечка есть, но не говорит где, а перебирать
// кандидатов чтением кода - ровно тот способ, который правило 6 запрещает.
u32 D3DXRenderBase::log_device_refs(pcstr stage, u32 index)
{
    u32 refs = 0;

#ifdef USE_DX11
    if (HW.pDevice)
    {
        HW.pDevice->AddRef();
        refs = u32(HW.pDevice->Release());
    }
#endif

    DiagMsg("~ reset #%u %-22s pDevice=%u", index, stage, refs);
    return refs;
}

u32 D3DXRenderBase::log_device_refs_named(pcstr stage)
{
    u32 refs = 0;

#ifdef USE_DX11
    if (HW.pDevice)
    {
        HW.pDevice->AddRef();
        refs = u32(HW.pDevice->Release());
    }
#endif

    DiagMsg("~ device refs [%-24s] pDevice=%u", stage, refs);
    return refs;
}

void D3DXRenderBase::log_reset_state(pcstr when, u32 index)
{
    DiagMsg("~ render reset #%u %s", index, when);

#ifdef USE_DX11
    _SHOW_REF("~   refCount:pDevice", HW.pDevice);
#ifndef XR_RENDER_DG // net861: в модуле DG цепочка и адаптер - у бэкенда
    _SHOW_REF("~   refCount:m_pSwapChain", HW.m_pSwapChain);
    _SHOW_REF("~   refCount:m_pAdapter", HW.m_pAdapter);
#endif
#endif

    if (Resources)
        Resources->Dump(true);
}

void D3DXRenderBase::Reset(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
{
    ZoneScoped;

    static u32 s_reset_index = 0;
    ++s_reset_index;

    log_reset_state("before", s_reset_index);
    log_device_refs("entry", s_reset_index);

    reset_begin();
    log_device_refs("after reset_begin", s_reset_index);

    Memory.mem_compact();

    HW.Reset();
    log_device_refs("after HW.Reset", s_reset_index);

    std::tie(dwWidth, dwHeight) = HW.GetSurfaceSize();
    fWidth_2 = float(dwWidth / 2);
    fHeight_2 = float(dwHeight / 2);

    Resources->reset_end();
    log_device_refs("after Resources", s_reset_index);

    // create everything, renderer may use
    reset_end();
    log_device_refs("after reset_end", s_reset_index);

    log_reset_state("after", s_reset_index);
}

void D3DXRenderBase::ObtainRequiredWindowFlags(u32& windowFlags)
{
    HW.SetPrimaryAttributes(windowFlags);
}

void D3DXRenderBase::SetupStates()
{
    HW.Caps.Update();
#if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.SetupStates();
    }
#else
    RCache.SetupStates();
#endif
}

void D3DXRenderBase::OnDeviceCreate(const char* shName)
{
    ZoneScoped;

    // Signal everyone - device created

    // streams
    Vertex.Create();
    Index.Create();

    CreateQuadIB();

#if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.context_id = id;
        contexts_pool[id].cmd_list.OnDeviceCreate();
    }
#else
    RCache.OnDeviceCreate();
#endif
    m_Gamma.Update();
    Resources->OnDeviceCreate(shName);
    Resources->CompatibilityCheck();
    create();
    if (!GEnv.isDedicatedServer)
    {
        m_WireShader.create("editor" DELIMITER "wire");
        m_SelectionShader.create("editor" DELIMITER "selection");
        m_PortalFadeShader.create("portal");
        m_PortalFadeGeom.create(FVF::F_L, RImplementation.Vertex.Buffer(), 0);
        DUImpl.OnDeviceCreate();
        UIRenderImpl.CreateUIGeom();
    }
}

void D3DXRenderBase::Create(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
{
    ZoneScoped;

    HW.CreateDevice(hWnd);

    std::tie(dwWidth, dwHeight) = HW.GetSurfaceSize();

    fWidth_2 = float(dwWidth / 2);
    fHeight_2 = float(dwHeight / 2);
    Resources = xr_new<CResourceManager>();
}

void D3DXRenderBase::overdrawBegin()
{
    RCache.dbg_OverdrawBegin();
}

void D3DXRenderBase::overdrawEnd()
{
    RCache.dbg_OverdrawEnd();
}

void D3DXRenderBase::DeferredLoad(bool E)
{
    Resources->DeferredLoad(E);
}
void D3DXRenderBase::ResourcesDeferredUpload()
{
    Resources->DeferredUpload();
}
void D3DXRenderBase::ResourcesDeferredUnload()
{
    Resources->DeferredUnload();
}
void D3DXRenderBase::ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps)
{
    if (Resources)
        Resources->_GetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);
}

void D3DXRenderBase::ResourcesStoreNecessaryTextures()
{
    Resources->StoreNecessaryTextures();
}
void D3DXRenderBase::ResourcesDumpMemoryUsage()
{
    Resources->_DumpMemoryUsage();
}
DeviceState D3DXRenderBase::GetDeviceState()
{
    return HW.GetDeviceState();
}

bool D3DXRenderBase::GetForceGPU_REF()
{
    return HW.Caps.bForceGPU_REF;
}
u32 D3DXRenderBase::GetCacheStatPolys()
{
    return RCache.stat.render.polys;
}
void D3DXRenderBase::Begin()
{
    HW.BeginScene();
#if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.OnFrameBegin();
        contexts_pool[id].cmd_list.set_CullMode(CULL_CW);
        contexts_pool[id].cmd_list.set_CullMode(CULL_CCW);
    }
#else
    RCache.OnFrameBegin();
    RCache.set_CullMode(CULL_CW);
    RCache.set_CullMode(CULL_CCW);
#endif
    Vertex.Flush();
    Index.Flush();
    if (HW.Caps.SceneMode)
        overdrawBegin();
    gpu_timer::frame_begin(); // net335
}

void D3DXRenderBase::Clear()
{
    RCache.ClearZB(RCache.get_ZB(), 1.0f, 0);
    if (RHost().DeviceFlags().test(rsClearBB))
    {
        RCache.ClearRT(RCache.get_RT(), {}); // black
    }
}

void D3DXRenderBase::End()
{
    if (HW.Caps.SceneMode)
        overdrawEnd();
 #if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.OnFrameEnd();
    }
#else
    RCache.OnFrameEnd();
#endif

    // we're done with rendering
    cleanup_contexts();
    gpu_timer::frame_end(); // net335: до Present - метки кадра в очередь

    HW.EndScene();
    HW.Present();

    // Промежуточный замер сузил утечку до неожиданного места. По фазам сброса
    // видно, что сам сброс работает: teardown отпускает одно и то же число
    // ссылок каждый раз (6480), а восстановление добавляет одно и то же (6470).
    // Растёт не сброс, а ОСТАТОК после него - и ровно на столько, сколько
    // прибавилось между сбросами во время обычной игры:
    //
    //   после reset_end #2  11172 -> вход в #3  11409   (+237 наиграно)
    //   остаток после reset_begin: 4700 -> 4929         (+229 осталось)
    //
    // То есть ссылки утекают в обычной игре, а сброс их не создаёт и не чистит,
    // он лишь делает утечку видимой. Значит и запись долга сформулирована
    // неверно: дело не в том, что сброс не переживает повторов.
    //
    // Эта строка проверяет вывод напрямую: если счётчик растёт без единого
    // сброса - утечка в кадре, и искать надо там.
    if (ps_r__common_flags.test(RFLAG_RESET_REFS_WATCH))
    {
        static u32 s_frame = 0;
        if ((++s_frame % 300) == 0)
        {
            u32 refs = 0;
#ifdef USE_DX11
            if (HW.pDevice)
            {
                HW.pDevice->AddRef();
                refs = u32(HW.pDevice->Release());
            }
#endif
            using namespace xray::render;
            // begin-get и есть число брошенных запросов: каждый из них держит
            // один объект устройства и никогда его не отпускает.
            const u32 begun = g_device_objects[dok_query_begin];
            const u32 got = g_device_objects[dok_query_get];

            DiagMsg("~ device refs: frame=%u pDevice=%u | query=%u layout=%u buffer=%u state=%u tex=%u view=%u"
                " | occq begin=%u get=%u cancel=%u abandoned=%d",
                s_frame, refs, g_device_objects[dok_query], g_device_objects[dok_input_layout],
                g_device_objects[dok_buffer], g_device_objects[dok_state], g_device_objects[dok_texture],
                g_device_objects[dok_view], begun, got, g_device_objects[dok_query_cancel],
                int(begun) - int(got));

            // Опись держателей: остаток по каждому семейству.
            log_render_holders("watch");
        }
    }
}

void D3DXRenderBase::ResourcesDestroyNecessaryTextures()
{
    Resources->DestroyNecessaryTextures();
}
void D3DXRenderBase::ClearTarget()
{
    RCache.ClearRT(RCache.get_RT(), {}); // black
}

void D3DXRenderBase::SetCacheXform(Fmatrix& mView, Fmatrix& mProject)
{
#if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.set_xform_view(mView);
        contexts_pool[id].cmd_list.set_xform_project(mProject);
    }
#else
    RCache.set_xform_view(mView);
    RCache.set_xform_project(mProject);
#endif
}

bool D3DXRenderBase::HWSupportsShaderYUV2RGB()
{
    u32 v_dev = CAP_VERSION(HW.Caps.raster_major, HW.Caps.raster_minor);
    u32 v_need = CAP_VERSION(2, 0);
    return v_dev >= v_need;
}

void D3DXRenderBase::OnAssetsChanged()
{
    ZoneScoped;
    Resources->m_textures_description.UnLoad();
    Resources->m_textures_description.Load();
}

xrImTextureData D3DXRenderBase::GetImGuiTextureId(pcstr texture_name)
{
    const auto texture = Resources->_CreateTexture(texture_name);
    return
    {
        texture->GetImTextureID(),
        {
            (float)texture->get_Width(),
            (float)texture->get_Height()
        }
    };
}

void D3DXRenderBase::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    BasicStats.FrameEnd();
    auto renderTotal = RHost().GetStats().RenderTotal.result;
#define PPP(a) (100.f * float(a) / renderTotal)
    font.OutNext("*** RENDER:   %2.2fms", renderTotal);
    font.OutNext("Calc:         %2.2fms, %2.1f%%", BasicStats.Culling.result, PPP(BasicStats.Culling.result));
    font.OutNext("Skeletons:    %2.2fms, %d", BasicStats.Animation.result, BasicStats.Animation.count);
    font.OutNext("Primitives:   %2.2fms, %2.1f%%", BasicStats.Primitives.result, PPP(BasicStats.Primitives.result));
    font.OutNext("Wait-L:       %2.2fms, %2.1f%%", BasicStats.Wait.result, PPP(BasicStats.Wait.result));
    font.OutNext("Wait-S:       %2.2fms, %2.1f%%", BasicStats.WaitS.result, PPP(BasicStats.WaitS.result));
    font.OutNext("Skinning:     %2.2fms", BasicStats.Skinning.result);
    font.OutNext("DT_Vis/Cnt:   %2.2fms/%d", BasicStats.DetailVisibility.result, BasicStats.DetailCount);
    font.OutNext("DT_Render:    %2.2fms", BasicStats.DetailRender.result);
    font.OutNext("DT_Cache:     %2.2fms", BasicStats.DetailCache.result);
    font.OutNext("Wallmarks:    %2.2fms, %d/%d - %d", BasicStats.Wallmarks.result, BasicStats.StaticWMCount,
        BasicStats.DynamicWMCount, BasicStats.WMTriCount);
    font.OutNext("Glows:        %2.2fms", BasicStats.Glows.result);
    font.OutNext("Lights:       %2.2fms, %d", BasicStats.Lights.result, BasicStats.Lights.count);
    font.OutNext("RT:           %2.2fms, %d", BasicStats.RenderTargets.result, BasicStats.RenderTargets.count);
    font.OutNext("HUD:          %2.2fms", BasicStats.HUD.result);
    font.OutNext("P_calc:       %2.2fms", BasicStats.Projectors.result);
    font.OutNext("S_calc:       %2.2fms", BasicStats.ShadowsCalc.result);
    font.OutNext("S_render:     %2.2fms, %d", BasicStats.ShadowsRender.result, BasicStats.ShadowsRender.count);
    u32 occQs = BasicStats.OcclusionQueries ? BasicStats.OcclusionQueries : 1;
    font.OutNext("Occ-query:    %03.1f", 100.f * f32(BasicStats.OcclusionCulled) / occQs);
    font.OutNext("- queries:    %u", BasicStats.OcclusionQueries);
    font.OutNext("- culled:     %u", BasicStats.OcclusionCulled);
#undef PPP
    font.OutSkip();
    const auto& rcstats = RCache.stat;
    font.OutNext("Vertices:     %d/%d", rcstats.render.verts, rcstats.render.calls ? rcstats.render.verts / rcstats.render.calls : 0);
    font.OutNext("Polygons:     %d/%d", rcstats.render.polys, rcstats.render.calls ? rcstats.render.polys / rcstats.render.calls : 0);
    font.OutNext("DIP/DP:       %d", rcstats.render.calls);
    font.OutNext("Compute:      %d", rcstats.compute.calls);
    font.OutNext("- Groups:     %d/%d/%d", rcstats.compute.groups_x, rcstats.compute.groups_y, rcstats.compute.groups_z);
    font.OutNext("S/T/M/C:      %d/%d/%d/%d", rcstats.states, rcstats.textures, rcstats.matrices, rcstats.constants);
    font.OutNext("RT/ZB/PP:     %d/%d/%d", rcstats.target_rt, rcstats.target_zb, rcstats.pp);
    font.OutNext("PS/VS/GS:     %d/%d/%d", rcstats.ps, rcstats.vs, rcstats.gs);
    font.OutNext("HS/DS/CS:     %d/%d/%d", rcstats.hs, rcstats.ds, rcstats.cs);
    font.OutNext("DECL/VB/IB:   %d/%d/%d", rcstats.decl, rcstats.vb, rcstats.ib);
    font.OutNext("XForms:       %d", rcstats.xforms);
    font.OutNext("Static:       %3.1f/%d", rcstats.r.s_static.verts / 1024.f, rcstats.r.s_static.dips);
    font.OutNext("Flora:        %3.1f/%d", rcstats.r.s_flora.verts / 1024.f, rcstats.r.s_flora.dips);
    font.OutNext("- lods:       %3.1f/%d", rcstats.r.s_flora_lods.verts / 1024.f, rcstats.r.s_flora_lods.dips);
    font.OutNext("Dynamic:      %3.1f/%d", rcstats.r.s_dynamic.verts / 1024.f, rcstats.r.s_dynamic.dips);
    font.OutNext("- sw:         %3.1f/%d", rcstats.r.s_dynamic_sw.verts / 1024.f, rcstats.r.s_dynamic_sw.dips);
    font.OutNext("- inst:       %3.1f/%d", rcstats.r.s_dynamic_inst.verts / 1024.f, rcstats.r.s_dynamic_inst.dips);
    font.OutNext("- 1B:         %3.1f/%d", rcstats.r.s_dynamic_1B.verts / 1024.f, rcstats.r.s_dynamic_1B.dips);
    font.OutNext("- 2B:         %3.1f/%d", rcstats.r.s_dynamic_2B.verts / 1024.f, rcstats.r.s_dynamic_2B.dips);
    font.OutNext("- 3B:         %3.1f/%d", rcstats.r.s_dynamic_3B.verts / 1024.f, rcstats.r.s_dynamic_3B.dips);
    font.OutNext("- 4B:         %3.1f/%d", rcstats.r.s_dynamic_4B.verts / 1024.f, rcstats.r.s_dynamic_4B.dips);
    font.OutNext("Details:      %3.1f/%d", rcstats.r.s_details.verts / 1024.f, rcstats.r.s_details.dips);
    if (alert)
    {
        if (rcstats.render.verts > 500000)
            alert->Print(font, "Verts     > 500k: %d", rcstats.render.verts);
        if (rcstats.render.calls > 1000)
            alert->Print(font, "DIP/DP    > 1k:   %d", rcstats.render.calls);
        if (BasicStats.DetailCount > 1000)
            alert->Print(font, "DT_count  > 1000: %u", BasicStats.DetailCount);
    }
    BasicStats.FrameStart();
}

// net333 (B2.1): маркер фазы кадра от движка - то же, что PIX_EVENT, но с именем во время работы
void D3DXRenderBase::MarkerBegin(pcstr name)
{
#if !defined(MASTER_GOLD)
#if defined(USE_DX11)
    wchar_t wide[64];
    size_t i = 0;
    for (; name && name[i] && i < std::size(wide) - 1; ++i)
        wide[i] = wchar_t(u8(name[i]));
    wide[i] = 0;
    RCache.gpu_mark_begin(wide);
#elif defined(USE_OGL)
    HW.BeginPixEvent(name);
#endif
#endif
    gpu_timer::begin_span(name); // net335
}

void D3DXRenderBase::MarkerEnd()
{
    gpu_timer::end_span(); // net335: до конца маркера - метка внутри группы
#if !defined(MASTER_GOLD)
#if defined(USE_DX11)
    RCache.gpu_mark_end();
#elif defined(USE_OGL)
    HW.EndPixEvent();
#endif
#endif
}

// net406 (T3): позы, которые просили в прошлом кадре, - до рендера (стадия poses)
u32 D3DXRenderBase::CalculatePoses() { return xray::anim::SkeletonPose::CalculateWantedPoses(); }
} // namespace xray::render::RENDER_NAMESPACE
