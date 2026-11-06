// net359 (B2.5, шаг 3; doc/render_plan.md): null-рендер - вторая реализация контракта рендера
// после R4/GL, без устройства, окна и геометрии уровня. Для бесголового сервера (-headless,
// -dedicated) по ключу -rnull: серверу от рендера нужны только модели (визуалы, скелеты, меш
// на ЦП для попаданий - NullModels.*), а всё остальное - пустые объекты с правильным поведением
// для тех, кто их зовёт (свет, свечения, ROS, изделия фабрики, интерфейс).
//
// Что не пусто и почему:
//  - свет, свечение, ROS - настоящие объекты: игра держит их ссылками и разыменовывает без
//    проверки (ROS - в GamePersistent и дожде);
//  - частицы - визуал с GetTimeLimit() = 1 с, как CParticlesObject на -dedicated;
//  - ImGui - бэкенд "с текстурами", принимающий запросы вхолостую: движок зовёт ImGui::NewFrame
//    каждый кадр, а без бэкенда текстур он требует собранного атласа шрифтов.
#include "stdafx.h"

#include "NullModels.h"

#include "Engine/xrEngine/api/render/xrRender.h"
#include "Engine/xrEngine/api/render/ParticleCustom.h"
#include "Engine/xrEngine/api/render/UIShader.h"
#include "Engine/xrEngine/api/render/UIRender.h"
#include "Engine/xrEngine/api/render/UISequenceVideoItem.h"
#include "Engine/xrEngine/api/render/StatGraphRender.h"
#include "Engine/xrEngine/api/render/WallMarkArray.h"
#include "Engine/xrEngine/api/render/EnvironmentRender.h"
#include "Engine/xrEngine/api/render/RainRender.h"
#include "Engine/xrEngine/api/render/LensFlareRender.h"
#include "Engine/xrEngine/api/render/ImGuiRender.h"
#include "Engine/xrEngine/api/render/RmlRender.h" // net965
#include "Engine/xrEngine/api/render/ThunderboltRender.h"
#include "Engine/xrEngine/api/render/ThunderboltDescRender.h"
#include "Engine/xrEngine/api/render/FontRender.h"
#include "Engine/xrEngine/api/render/particles_systems_library_interface.hpp"
#ifdef DEBUG
#include "Engine/xrEngine/api/render/DebugRender.h"
#include "Engine/xrEngine/api/render/ObjectSpaceRender.h"
#endif

#include "Core/xrCore/FMesh.hpp"
#include "Engine/xrEngine/materials/GameMtlLib.h"

#include <imgui.h>

namespace xray::render::render_null
{
constexpr pcstr RENDERER_NULL_MODE = "renderer_null"; // id 7 (R4: 1-5, GL: 6)

//////////////////////////////////////////////////////////////////////////
// Окружение моделей в игре: FS, GMLib, время кадра (как CModelPool / CKinematics)
//////////////////////////////////////////////////////////////////////////
class NullModelEnvGame final : public NullModelEnv
{
public:
    u32 TimeGlobal() override { return RHost().Frame().dwTimeGlobal; }
    u32 Frame() override { return RHost().Frame().dwFrame; }
    pcstr HudSection() override { return RHost().PlayerHudSection(); }

    IReader* OpenModel(pcstr N) override
    {
        // как CModelPool::Instance_Load
        string_path name, fn;
        if (nullptr == strext(N))
            strconcat(sizeof(name), name, N, ".ogf");
        else
            xr_strcpy(name, N);
        if (FS.exist(N))
            xr_strcpy(fn, N);
        else if (!FS.exist(fn, "$level$", name) && !FS.exist(fn, "$game_meshes$", name))
            return nullptr;
        return FS.r_open(fn);
    }
    void CloseModel(IReader* reader) override { FS.r_close(reader); }

    u16 MaterialIdx(pcstr game_mtl_name) override
    {
        const u16 def_idx = GMLib.GetMaterialIdx("default_object");
        if (!game_mtl_name || !game_mtl_name[0])
            return def_idx;
        const u16 idx = GMLib.GetMaterialIdx(game_mtl_name);
        R_ASSERT2(GMLib.GetMaterialByIdx(idx)->Flags.is(SGameMtl::flDynamic), "Required dynamic game material");
        return idx;
    }
} static s_model_env;

//////////////////////////////////////////////////////////////////////////
// Свет, свечения, ROS
//////////////////////////////////////////////////////////////////////////
class NullLight final : public IRender_Light
{
    bool m_active{};
    bool m_hud{};

public:
    void set_type(LT) override {}
    void set_active(bool b) override { m_active = b; }
    bool get_active() override { return m_active; }
    void set_shadow(bool) override {}
    void set_volumetric(bool) override {}
    void set_volumetric_quality(float) override {}
    void set_volumetric_intensity(float) override {}
    void set_volumetric_distance(float) override {}
    void set_position(const Fvector&) override {}
    void set_rotation(const Fvector&, const Fvector&) override {}
    void set_cone(float) override {}
    void set_range(float) override {}
    void set_virtual_size(float) override {}
    void set_texture(pcstr) override {}
    void set_color(const Fcolor&) override {}
    void set_color(float, float, float) override {}
    void set_hud_mode(bool b) override { m_hud = b; }
    bool get_hud_mode() override { return m_hud; }
};

class NullGlow final : public IRender_Glow
{
    bool m_active{};

public:
    void set_active(bool b) override { m_active = b; }
    bool get_active() override { return m_active; }
    void set_position(const Fvector&) override {}
    void set_direction(const Fvector&) override {}
    void set_radius(float) override {}
    void set_texture(pcstr) override {}
    void set_color(const Fcolor&) override {}
    void set_color(float, float, float) override {}
};

// Освещённость объекта: полная - на сервере её никто не видит, а ИИ считает свою (net191)
class NullROS final : public IRender_ObjectSpecific
{
    float m_hemi_cube[6]{1.f, 1.f, 1.f, 1.f, 1.f, 1.f};

public:
    void force_mode(u32) override {}
    float get_luminocity() override { return 1.f; }
    float get_luminocity_hemi() override { return 1.f; }
    float* get_luminocity_hemi_cube() override { return m_hemi_cube; }
};

//////////////////////////////////////////////////////////////////////////
// Частицы: визуал без частиц
//////////////////////////////////////////////////////////////////////////
class NullParticles final : public NullVisual, public IParticleCustom
{
    shared_str m_name;
    Fmatrix m_parent{Fidentity};
    BOOL m_xform{};
    BOOL m_playing{};
    BOOL m_hud{};

public:
    NullParticles(NullModelPool& pool, pcstr name) : NullVisual(pool), m_name(name) { Type = MT_PARTICLE_EFFECT; }

    IParticleCustom* dcast_ParticleCustom() override { return this; }

    void OnDeviceCreate() override {}
    void OnDeviceDestroy() override {}
    void UpdateParent(const Fmatrix& m, const Fvector&, BOOL bXFORM) override
    {
        m_parent = m;
        m_xform = bXFORM;
    }
    void OnFrame(u32) override {}
    void Play() override { m_playing = TRUE; }
    void Stop(BOOL) override { m_playing = FALSE; }
    BOOL IsPlaying() override { return m_playing; }
    u32 ParticlesCount() override { return 0; }
    // как CParticlesObject на -dedicated: не петля, живёт секунду
    float GetTimeLimit() override { return 1.f; }
    const shared_str Name() override { return m_name; }
    void SetHudMode(BOOL b) override { m_hud = b; }
    BOOL GetHudMode() override { return m_hud; }
    void GetParent(Fmatrix& m, BOOL& bXFORM) const override
    {
        m = m_parent;
        bXFORM = m_xform;
    }
};

//////////////////////////////////////////////////////////////////////////
// Изделия фабрики
//////////////////////////////////////////////////////////////////////////
class NullUIShader final : public IUIShader
{
    bool m_inited{};

public:
    void Copy(IUIShader& in) override { m_inited = static_cast<NullUIShader&>(in).m_inited; }
    void create(LPCSTR, LPCSTR) override { m_inited = true; }
    bool inited() override { return m_inited; }
    void destroy() override { m_inited = false; }
    bool operator==(const IUIShader& other) const override { return this == &other; }
    bool GetBaseTextureResolution(Fvector2& res) override
    {
        res.set(0.f, 0.f);
        return false;
    }
    xrImTextureData GetImGuiTextureId() override { return {}; }
};

class NullUISequenceVideoItem final : public IUISequenceVideoItem
{
public:
    void Copy(IUISequenceVideoItem&) override {}
    bool HasTexture() override { return false; }
    void CaptureTexture() override {}
    void ResetTexture() override {}
    BOOL video_IsPlaying() override { return FALSE; }
    void video_Sync(u32) override {}
    void video_Play(BOOL, u32) override {}
    void video_Stop() override {}
};

class NullStatGraphRender final : public IStatGraphRender
{
public:
    void Copy(IStatGraphRender&) override {}
    void OnDeviceCreate() override {}
    void OnDeviceDestroy() override {}
    void OnRender(StatGraphData&) override {}
};

class NullWallMarkArray final : public IWallMarkArray
{
    u32 m_marks{};

public:
    void Copy(IWallMarkArray& in) override { m_marks = static_cast<NullWallMarkArray&>(in).m_marks; }
    void AppendMark(LPCSTR) override { ++m_marks; }
    void clear() override { m_marks = 0; }
    bool empty() override { return m_marks == 0; }
    wm_shader GenerateWallmark() override { return {}; }
};

class NullEnvDescriptorRender final : public IEnvDescriptorRender
{
public:
    void Copy(IEnvDescriptorRender&) override {}
    void OnDeviceCreate(EnvDescriptorData&) override {}
    void OnDeviceDestroy() override {}
};

// Библиотека систем частиц погоды - пустая
class NullParticlesLibrary final : public particles_systems::library_interface
{
public:
    PS::CPGDef const* const* particles_group_begin() const override { return nullptr; }
    PS::CPGDef const* const* particles_group_end() const override { return nullptr; }
    void particles_group_next(PS::CPGDef const* const*&) const override {}
    shared_str const& particles_group_id(PS::CPGDef const&) const override
    {
        static const shared_str empty;
        return empty;
    }
} static s_particles_library;

class NullEnvironmentRender final : public IEnvironmentRender
{
public:
    void Copy(IEnvironmentRender&) override {}
    void RenderSky(IEnvironmentState&) override {}
    void RenderClouds(IEnvironmentState&) override {}
    void OnDeviceCreate() override {}
    void OnDeviceDestroy() override {}
    void Clear() override {}
    void lerp(EnvDescriptorData&, IEnvDescriptorRender*, IEnvDescriptorRender*) override {}
    particles_systems::library_interface const& particles_systems_library() override { return s_particles_library; }
};

class NullRainRender final : public IRainRender
{
    Fsphere m_bounds{};

public:
    void Copy(IRainRender&) override {}
    void Render(IRainSim&) override {}
    const Fsphere& GetDropBounds() const override { return m_bounds; }
};

class NullLensFlareRender final : public ILensFlareRender
{
public:
    void Copy(ILensFlareRender&) override {}
    void Render(LensFlareData&, BOOL, BOOL, BOOL) override {}
    void OnDeviceCreate() override {}
    void OnDeviceDestroy() override {}
};

class NullFlareRender final : public IFlareRender
{
public:
    void Copy(IFlareRender&) override {}
    void CreateShader(LPCSTR, LPCSTR) override {}
    void DestroyShader() override {}
};

class NullImGuiRender final : public IImGuiRender
{
public:
    void Copy(IImGuiRender&) override {}
    // net359: движок зовёт ImGui::NewFrame каждый кадр. Бэкенд без текстур (1.92) там требует
    // собранного атласа, а старый способ его собрать (GetTexDataAs*) в сборке выключен
    // (IMGUI_DISABLE_OBSOLETE_FUNCTIONS). Поэтому - бэкенд "с текстурами", который принимает
    // запросы ImGui (создать, обновить, удалить) и ничего не делает: как ImGui_ImplOpenGL3_UpdateTexture.
    void Frame() override
    {
        for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
        {
            if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates)
            {
                tex->SetTexID(ImTextureID(1)); // не пустой: ImGui проверяет, что текстура создана
                tex->SetStatus(ImTextureStatus_OK);
            }
            else if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0)
            {
                tex->SetTexID(ImTextureID_Invalid);
                tex->SetStatus(ImTextureStatus_Destroyed);
            }
        }
    }
    void Render(ImDrawData*) override {}
    void OnDeviceCreate(ImGuiContext* context) override
    {
        // как dxImGuiRender: своя копия ImGui в модуле - те же аллокаторы и контекст движка
        ImGui::SetAllocatorFunctions([](size_t size, void*) { return xr_malloc(size); },
            [](void* ptr, void*) { xr_free(ptr); });
        ImGui::SetCurrentContext(context);
        ImGuiIO& io = ImGui::GetIO();
        io.BackendRendererName = "xrRender_Null";
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    }
    void OnDeviceDestroy() override {}
    void OnDeviceResetBegin() override {}
    void OnDeviceResetEnd() override {}
};

class NullThunderboltRender final : public IThunderboltRender
{
public:
    void Copy(IThunderboltRender&) override {}
    void Render(ThunderboltData&) override {}
};

class NullThunderboltDescRender final : public IThunderboltDescRender
{
public:
    void Copy(IThunderboltDescRender&) override {}
    void CreateModel(LPCSTR) override {}
    void DestroyModel() override {}
};

class NullFontRender final : public IFontRender
{
public:
    void Initialize(cpcstr, cpcstr) override {}
    void OnRender(IGameFont&, GameFontData&) override {}
};

#ifdef DEBUG
class NullObjectSpaceRender final : public IObjectSpaceRender
{
public:
    void Copy(IObjectSpaceRender&) override {}
    void dbgRender() override {}
    void dbgAddSphere(const Fsphere&, u32) override {}
    void dbgReserveSphere(size_t) override {}
    void SetShader() override {}
};

class NullDebugRender final : public IDebugRender
{
public:
    void Render() override {}
    void add_lines(Fvector const*, u32 const&, u16 const*, u32 const&, u32 const&) override {}
    void NextSceneMode() override {}
    void ZEnable(bool) override {}
    void OnFrameEnd() override {}
    void SetShader(const debug_shader&) override {}
    void CacheSetXformWorld(const Fmatrix&) override {}
    void CacheSetCullMode(CullMode) override {}
    void SetAmbient(u32) override {}
    void SetDebugShader(dbgShaderHandle) override {}
    void DestroyDebugShader(dbgShaderHandle) override {}
    void dbg_DrawTRI(Fmatrix&, Fvector&, Fvector&, Fvector&, u32) override {}
} static s_debug_render;
#endif

// net965 (U2): сервер интерфейс не рисует
class NullRmlRender final : public IRmlRender
{
public:
    bool Available() override { return false; }
    u64 CreateGeometry(const RmlVertex*, u32, const int*, u32) override { return 0; }
    void ReleaseGeometry(u64) override {}
    u64 LoadTexture(pcstr, int& w, int& h) override { w = h = 0; return 0; }
    u64 CreateTexture(const u8*, int, int) override { return 0; }
    void ReleaseTexture(u64) override {}
    void BeginFrame(int, int) override {}
    void SetTransform(const float*) override {}
    void SetScissor(bool, int, int, int, int) override {}
    void Draw(u64, float, float, u64) override {}
    void EndFrame() override {}
};

#define NULL_FACTORY(Class)\
    I##Class* Create##Class() override { return xr_new<Null##Class>(); }\
    void Destroy##Class(I##Class* pObject) override { xr_delete(pObject); }

class NullRenderFactory final : public IRenderFactory
{
public:
    NULL_FACTORY(UISequenceVideoItem)
    NULL_FACTORY(UIShader)
    NULL_FACTORY(StatGraphRender)
#ifdef DEBUG
    NULL_FACTORY(ObjectSpaceRender)
#endif
    NULL_FACTORY(WallMarkArray)
    NULL_FACTORY(EnvironmentRender)
    NULL_FACTORY(EnvDescriptorRender)
    NULL_FACTORY(RainRender)
    NULL_FACTORY(LensFlareRender)
    NULL_FACTORY(ImGuiRender)
    NULL_FACTORY(ThunderboltRender)
    NULL_FACTORY(ThunderboltDescRender)
    NULL_FACTORY(FlareRender)
    NULL_FACTORY(FontRender)
    NULL_FACTORY(RmlRender) // net965
} static s_factory;
#undef NULL_FACTORY

class NullUIRender final : public IUIRender
{
public:
    void CreateUIGeom() override {}
    void DestroyUIGeom() override {}
    void SetShader(IUIShader&) override {}
    void SetAlphaRef(int) override {}
    void SetScissor(Irect*) override {}
    void PushPoint(float, float, float, u32, float, float) override {}
    void StartPrimitive(u32, ePrimitiveType, ePointType) override {}
    void FlushPrimitive() override {}
    LPCSTR UpdateShaderName(LPCSTR, LPCSTR sh_name) override { return sh_name; }
    void CacheSetXformWorld(const Fmatrix&) override {}
    void CacheSetCullMode(CullMode) override {}
} static s_ui_render;

//////////////////////////////////////////////////////////////////////////
// Рендер
//////////////////////////////////////////////////////////////////////////
class NullRender final : public IRender
{
    std::unique_ptr<NullModelPool> m_models;

    NullModelPool& models()
    {
        if (!m_models)
            m_models = std::make_unique<NullModelPool>(s_model_env);
        return *m_models;
    }

public:
    NullRender()
    {
        m_hq_skinning = false;
        m_skinning = -1;
        m_MSAASample = 0;
        m_SMAPSize = 0;
    }

    GenerationLevel GetGeneration() const override { return GENERATION_R2; }
    BackendAPI GetBackendAPI() const override { return BackendAPI::D3D11; } // ветвлений по нему в игре нет
    bool is_sun_static() override { return false; }
    u32 get_dx_level() override { return 0x000A0001; } // как у R4 на DX10.1+ (скрипты: level.get_dx_level)

    void create() override {}
    // net406 (T3): стадия poses - у сервера тоже (кости для попаданий считает логика, а позы - заранее)
    u32 CalculatePoses() override { return xray::anim::SkeletonPose::CalculateWantedPoses(); }
    void destroy() override { m_models.reset(); }
    void reset_begin() override {}
    void reset_end() override {}

    // Геометрии уровня нет: столкновения (level.cform) грузит движок, секторы серверу не нужны
    void level_Load(IReader*) override { Msg("* [null render] level geometry is not loaded"); }
    void level_Unload() override {}

    HRESULT shader_compile(pcstr, IReader*, pcstr, pcstr, u32, void*& result) override
    {
        result = nullptr;
        return E_FAIL;
    }
    void DumpStatistics(IGameFont&, IPerformanceAlert*) override {}
    pcstr getShaderPath() override { return "null" DELIMITER; }
    IRenderVisual* getVisual(int) override { return nullptr; }
    xrImTextureData GetImGuiTextureId(pcstr) override { return {}; }

    void add_Visual(u32, IRenderable*, IRenderVisual*, Fmatrix&) override {}
    void add_StaticWallmark(const wm_shader&, const Fvector&, float, CDB::TRI*, Fvector*) override {}
    void add_StaticWallmark(IWallMarkArray*, const Fvector&, float, CDB::TRI*, Fvector*) override {}
    void clear_static_wallmarks() override {}
    void add_SkeletonWallmark(const Fmatrix*, IKinematics*, IWallMarkArray*, const Fvector&, const Fvector&, float) override {}

    IRender_ObjectSpecific* ros_create(IRenderable*) override { return xr_new<NullROS>(); }
    void ros_destroy(IRender_ObjectSpecific*& p) override { xr_delete(p); }
    IRender_Light* light_create() override { return xr_new<NullLight>(); }
    IRender_Glow* glow_create() override { return xr_new<NullGlow>(); }

    IRenderVisual* model_CreateParticles(pcstr name) override { return xr_new<NullParticles>(models(), name); }
    IRenderVisual* model_Create(pcstr name, IReader* data) override { return models().Create(name, data); }
    IRenderVisual* model_CreateChild(pcstr name, IReader* data) override { return models().CreateChild(name, data); }
    IRenderVisual* model_Duplicate(IRenderVisual* V) override { return models().Duplicate(V); }
    void model_Delete(IRenderVisual*& V, bool bDiscard) override { models().Delete(V, bDiscard); }
    void model_Logging(bool bEnable) override { models().Logging(bEnable); }
    void models_Prefetch() override
    {
        // как CModelPool::Prefetch
        models().Logging(false);
        string256 section;
        strconcat(sizeof(section), section, "prefetch_visuals_", RHost().GameType());
        if (pSettings->section_exist(section))
        {
            for (const CInifile::Item& item : pSettings->r_section(section).Data)
            {
                IRenderVisual* V = models().Create(item.first.c_str());
                models().Delete(V);
            }
        }
        models().Logging(true);
    }
    void models_Clear(bool b_complete) override { models().ClearPool(b_complete); }

    bool occ_visible(vis_data&) override { return true; }
    bool occ_visible(Fbox&) override { return true; }
    bool occ_visible(sPoly&) override { return true; }

    void Calculate() override {}
    void Render() override {}
    void RenderMenu() override {}
    void BeforeWorldRender() override {}
    void AfterWorldRender() override {}
    void Screenshot(ScreenshotMode, pcstr) override {}
    void SetPostProcessParams(const SPPInfo&) override {}

    void setGamma(float) override {}
    void setBrightness(float) override {}
    void setContrast(float) override {}
    void updateGamma() override {}

    void OnDeviceDestroy(bool) override {}
    void Destroy() override { m_models.reset(); }
    void Reset(SDL_Window*, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2) override
    {
        set_frame_size(dwWidth, dwHeight, fWidth_2, fHeight_2);
    }

    void ObtainRequiredWindowFlags(u32&) override {}
    void SetupStates() override {}
    void OnDeviceCreate(pcstr) override {}
    void Create(SDL_Window*, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2) override
    {
        set_frame_size(dwWidth, dwHeight, fWidth_2, fHeight_2);
        Msg("* [null render] no device: models on CPU, level geometry and textures are not loaded (frame %ux%u)",
            dwWidth, dwHeight);
    }

    // net362: половины размеров кадра выставляет рендер (у R4 - по поверхности устройства). Без
    // них Device.fWidth_2/fHeight_2 = 0, аспект камеры 0/0 (CCameraManager::Update), бокс
    // столкновения камеры актёра - NaN: cam_Update стоил 75-95 мс на кадр сервера (net361).
    static void set_frame_size(u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
    {
        if (!dwWidth || !dwHeight)
        {
            dwWidth = 640;
            dwHeight = 480;
        }
        fWidth_2 = float(dwWidth / 2);
        fHeight_2 = float(dwHeight / 2);
    }

    void overdrawBegin() override {}
    void overdrawEnd() override {}

    void DeferredLoad(bool) override {}
    void ResourcesDeferredUpload() override {}
    void ResourcesDeferredUnload() override {}
    void ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps) override
    {
        m_base = c_base = m_lmaps = c_lmaps = 0;
    }
    void ResourcesDestroyNecessaryTextures() override {}
    void ResourcesStoreNecessaryTextures() override {}
    void ResourcesDumpMemoryUsage() override {}

    bool HWSupportsShaderYUV2RGB() override { return false; }

    DeviceState GetDeviceState() override { return DeviceState::Normal; }
    bool GetForceGPU_REF() override { return false; }
    u32 GetCacheStatPolys() override { return 0; }
    void OnCameraUpdated() override {}
    void Begin() override {}
    void Clear() override {}
    void End() override {}
    void ClearTarget() override {}
    void SetCacheXform(Fmatrix&, Fmatrix&) override {}
    void OnAssetsChanged() override {}

    RenderContext GetCurrentContext() const override { return PrimaryContext; }
    void MakeContextCurrent(RenderContext) override {}
} static s_render;

//////////////////////////////////////////////////////////////////////////
// Консоль: переменные рендера, которые читает игра по имени
//////////////////////////////////////////////////////////////////////////
// net360: CGamePersistent в конструкторе берёт Console->GetFVectorPtr("r2_dof") и разыменовывает -
// без этой переменной сервер падал на старте. Остальные r2_*/r3_* из user.ltx null-рендеру не
// нужны (в логе - "Unknown command"). Значение и границы - как у R4 (xrRender_console.cpp).
Fvector3 s_dof = Fvector3().set(-1.25f, 1.4f, 600.f);
const RenderCVar s_cvars[] = {
    RenderCVar::V3("r2_dof", &s_dof, Fvector3().set(-10000.f, -10000.f, 0.f), Fvector3().set(10000.f, 10000.f, 10000.f)).NoSave(),
};

//////////////////////////////////////////////////////////////////////////
// Модуль
//////////////////////////////////////////////////////////////////////////
class NullRendererModule final : public RendererModule
{
    xr_vector<std::pair<pcstr, int>> modes;

public:
    // без проверки железа: устройства нет
    const xr_vector<std::pair<pcstr, int>>& ObtainSupportedModes() override
    {
        if (modes.empty())
            modes.emplace_back(RENDERER_NULL_MODE, 7);
        return modes;
    }
    bool CheckGameRequirements() override { return true; }

    void SetupEnv(pcstr) override
    {
        GEnv.Render = &s_render;
        GEnv.RenderFactory = &s_factory;
        GEnv.DU = nullptr; // отладочная отрисовка: движок и игра проверяют на nullptr
        GEnv.UIRender = &s_ui_render;
#ifdef DEBUG
        GEnv.DRender = &s_debug_render;
#endif
        RHost().BindConsoleVars(s_cvars, std::size(s_cvars));
    }

    void ClearEnv() override
    {
        modes.clear();
        if (GEnv.Render == &s_render)
        {
            GEnv.Render = nullptr;
            GEnv.RenderFactory = nullptr;
            GEnv.DU = nullptr;
            GEnv.UIRender = nullptr;
            GEnv.DRender = nullptr;
        }
    }

    bool IsNull() const override { return true; }
} static s_null_module;

RendererModule* GetRendererModule() { return &s_null_module; }
} // namespace xray::render::render_null
