#pragma once

// IRender: the renderer-side contract of the engine (architecture step 2b.4).
// Lives in Include/ so the renderer can implement it without xrEngine headers.
#include "Core/xrCore/xrAPI.h" // GEnv (ScopedContext, resource destruction)
#include <imgui.h>               // ImTextureID (xrImTextureData)

#include "Engine/xrEngine/api/render/RenderConfig.h" // R__NUM_*
#include "Core/xrCore/cdb/Frustum.h"
#include "Core/xrCore/cdb/ISpatial.h"
#include "Engine/xrEngine/api/engine/vis_common.h"
#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Core/xrCore/xr_resource.h"

class IUIShader;
typedef FactoryPtr<IUIShader> wm_shader;
// refs
class IRenderable;
struct FSlideWindowItem;

// fwd. decl.
struct SDL_Window;
struct SPPInfo;
class IRenderVisual;
class IKinematics;
class IGameFont;
class IPerformanceAlert;
struct Fbox2;
struct Fcolor;
class IReader;
class CMemoryWriter;

//////////////////////////////////////////////////////////////////////////
// definition (Dynamic Light)
class IRender_Light : public xr_resource
{
public:
    enum LT
    {
        DIRECT = 0,
        POINT = 1,
        SPOT = 2,
        OMNIPART = 3,
        REFLECTED = 4,
    };

public:
    virtual void set_type(LT type) = 0;
    virtual void set_active(bool) = 0;
    virtual bool get_active() = 0;
    virtual void set_shadow(bool) = 0;
    virtual void set_volumetric(bool) = 0;
    virtual void set_volumetric_quality(float) = 0;
    virtual void set_volumetric_intensity(float) = 0;
    virtual void set_volumetric_distance(float) = 0;
    virtual void set_indirect(bool){};
    virtual void set_position(const Fvector& P) = 0;
    virtual void set_rotation(const Fvector& D, const Fvector& R) = 0;
    virtual void set_cone(float angle) = 0;
    virtual void set_range(float R) = 0;
    virtual void set_virtual_size(float R) = 0;
    virtual void set_texture(pcstr name) = 0;
    virtual void set_color(const Fcolor& C) = 0;
    virtual void set_color(float r, float g, float b) = 0;
    virtual void set_hud_mode(bool b) = 0;
    virtual bool get_hud_mode() = 0;
    virtual ~IRender_Light();
};
struct resptrcode_light : public resptr_base<IRender_Light>
{
    void destroy() { _set(NULL); }
};
typedef resptr_core<IRender_Light, resptrcode_light> ref_light;

//////////////////////////////////////////////////////////////////////////
// definition (Dynamic Glow)
class IRender_Glow : public xr_resource
{
public:
    virtual void set_active(bool) = 0;
    virtual bool get_active() = 0;
    virtual void set_position(const Fvector& P) = 0;
    virtual void set_direction(const Fvector& P) = 0;
    virtual void set_radius(float R) = 0;
    virtual void set_texture(pcstr name) = 0;
    virtual void set_color(const Fcolor& C) = 0;
    virtual void set_color(float r, float g, float b) = 0;
    virtual ~IRender_Glow();
};
struct resptrcode_glow : public resptr_base<IRender_Glow>
{
    void destroy() { _set(NULL); }
};
typedef resptr_core<IRender_Glow, resptrcode_glow> ref_glow;

//////////////////////////////////////////////////////////////////////////
// definition (Per-object render-specific data)
class IRender_ObjectSpecific
{
public:
    enum mode
    {
        TRACE_LIGHTS = (1 << 0),
        TRACE_SUN = (1 << 1),
        TRACE_HEMI = (1 << 2),
        TRACE_ALL = (TRACE_LIGHTS | TRACE_SUN | TRACE_HEMI),
    };

public:
    virtual void force_mode(u32 mode) = 0;
    virtual float get_luminocity() = 0;
    virtual float get_luminocity_hemi() = 0;
    virtual float* get_luminocity_hemi_cube() = 0;
    // net536: освещённость от окружения (небо по видимости неба, солнце по лучу, часть ambient) - без источников
    // света, в т.ч. своего фонаря; 0..~1.5 (яркость). Для решений ИИ «темно ли здесь»
    virtual float get_luminocity_env() { return 0.f; }

    virtual ~IRender_ObjectSpecific(){};
};

struct xrImTextureData
{
    ImTextureID texture{};
    Fvector2 size{};
};

enum class DeviceState
{
    Normal = 0,
    Lost,
    NeedReset
};

class IRender
{
public:
    enum GenerationLevel : u32
    {
        GENERATION_R1 = 1,
        GENERATION_R2 = 2,
    };

    enum class BackendAPI : u32
    {
        D3D9,
        D3D10,
        D3D11,
        OpenGL
    };

    enum ScreenshotMode : u32
    {
        SM_NORMAL = 0, // jpeg, name ignored
        SM_FOR_CUBEMAP = 1, // tga, name used as postfix
        SM_FOR_GAMESAVE = 2, // dds/dxt1,name used as full-path
        SM_FOR_LEVELMAP = 3, // tga, name used as postfix (level_name)

        // Подложка для смены рендера: несжатый dds по полному пути, name -
        // полный путь. Кадр уменьшается вдвое - подложка живёт полторы секунды
        // и разглядывать её никто не будет, а запись вчетверо короче.
        //
        // Значение добавлено В КОНЕЦ: перечисление расширяется без сдвига чего
        // бы то ни было, а сам Screenshot() уже есть в интерфейсе, так что
        // таблица виртуальных методов не меняется (правило 17).
        SM_FOR_BACKDROP = 4,

        // net1173 (F5.2, xrFrame): кадр целиком в PNG по полному пути (name). В конец, как и SM_FOR_BACKDROP.
        SM_PNG_FILE = 5,
    };

    enum RenderContext
    {
        NoContext = -1,
        PrimaryContext,
        HelperContext
    };

    class ScopedContext
    {
        RenderContext previousContext;

    public:
        ScopedContext(RenderContext context)
        {
            previousContext = GEnv.Render->GetCurrentContext();
            GEnv.Render->MakeContextCurrent(context);
        }
        ~ScopedContext() { GEnv.Render->MakeContextCurrent(previousContext); }
    };

    struct RenderStatistics
    {
        CStatTimer Culling; // portal traversal, frustum culling, entities "renderable_Render"
        CStatTimer Animation; // skeleton calculation
        CStatTimer Primitives; // actual primitive rendering
        CStatTimer Wait; // ...waiting something back (queries results, etc.)
        CStatTimer WaitS; // ...frame-limit sync
        CStatTimer RenderTargets; // ...render-targets
        CStatTimer Skinning; // ...skinning
        CStatTimer DetailVisibility; // ...details visibility detection
        CStatTimer DetailRender; // ...details rendering
        CStatTimer DetailCache; // ...details slot cache access
        u32 DetailCount; // ...number of DT-elements
        CStatTimer Wallmarks; // ...wallmark sorting, rendering
        u32 StaticWMCount; // ...number of static wallmark
        u32 DynamicWMCount; // ...number of dynamic wallmark
        u32 WMTriCount; // ...number of wallmark tri
        CStatTimer HUD; // ...hud rendering
        CStatTimer Glows; // ...glows vis-testing,sorting,render
        CStatTimer Lights; // ...d-lights building/rendering
        CStatTimer Projectors; // ...projectors building
        CStatTimer ShadowsCalc; // ...shadows building
        CStatTimer ShadowsRender; // ...shadows render
        u32 OcclusionQueries;
        u32 OcclusionCulled;

        void FrameStart()
        {
            Culling.FrameStart();
            Animation.FrameStart();
            Primitives.FrameStart();
            Wait.FrameStart();
            WaitS.FrameStart();
            RenderTargets.FrameStart();
            Skinning.FrameStart();
            DetailVisibility.FrameStart();
            DetailRender.FrameStart();
            DetailCache.FrameStart();
            DetailCount = 0;
            Wallmarks.FrameStart();
            StaticWMCount = 0;
            DynamicWMCount = 0;
            WMTriCount = 0;
            HUD.FrameStart();
            Glows.FrameStart();
            Lights.FrameStart();
            Projectors.FrameStart();
            ShadowsCalc.FrameStart();
            ShadowsRender.FrameStart();
            OcclusionQueries = 0;
            OcclusionCulled = 0;
        }

        void FrameEnd()
        {
            Culling.FrameEnd();
            Animation.FrameEnd();
            Primitives.FrameEnd();
            Wait.FrameEnd();
            WaitS.FrameEnd();
            RenderTargets.FrameEnd();
            Skinning.FrameEnd();
            DetailVisibility.FrameEnd();
            DetailRender.FrameEnd();
            DetailCache.FrameEnd();
            Wallmarks.FrameEnd();
            HUD.FrameEnd();
            Glows.FrameEnd();
            Lights.FrameEnd();
            Projectors.FrameEnd();
            ShadowsCalc.FrameEnd();
            ShadowsRender.FrameEnd();
        }
    };

public:
    // options
    bool m_hq_skinning;
    s32 m_skinning;
    s32 m_MSAASample;
    u32 m_SMAPSize;

    // data
    CFrustum ViewBase;

public:
    // feature level
    virtual GenerationLevel GetGeneration() const = 0;
    bool GenerationIsR1() const { return GetGeneration() == GENERATION_R1; }
    bool GenerationIsR2() const { return GetGeneration() == GENERATION_R2; }
    bool GenerationIsR2OrHigher() const { return GetGeneration() >= GENERATION_R2; }

    virtual BackendAPI GetBackendAPI() const = 0;

    virtual bool is_sun_static() = 0;
    virtual u32 get_dx_level() = 0;

    // Loading / Unloading
    virtual void create() = 0;
    virtual void destroy() = 0;
    virtual void reset_begin() = 0;
    virtual void reset_end() = 0;

    virtual void level_Load(IReader* fs) = 0;
    virtual void level_Unload() = 0;


    void shader_option_skinning(s32 mode) { m_skinning = mode; }
    virtual HRESULT shader_compile(pcstr name, IReader* fs, pcstr pFunctionName, pcstr pTarget, u32 Flags,
        void*& result) = 0;

    // Information
    virtual void DumpStatistics(IGameFont& font, IPerformanceAlert* alert) = 0;

    virtual pcstr getShaderPath() = 0;
    // virtual ref_shader getShader (int id) = 0;
    virtual IRenderVisual* getVisual(int id) = 0;

    virtual xrImTextureData GetImGuiTextureId(pcstr texture_name) = 0;

    // Main
    virtual void add_Visual(u32 context_id, IRenderable* root, IRenderVisual* V, Fmatrix& m) = 0; // add visual leaf (no culling performed at all)
    // virtual void add_StaticWallmark (ref_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* V)=0;
    virtual void add_StaticWallmark(const wm_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* V) = 0;
    // Prefer this function when possible
    virtual void add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T, Fvector* V) = 0;
    virtual void clear_static_wallmarks() = 0;
    // virtual void add_SkeletonWallmark (intrusive_ptr<CSkeletonWallmark> wm) = 0;
    // virtual void add_SkeletonWallmark (const Fmatrix* xf, CKinematics* obj, ref_shader& sh, const Fvector& start,
    // const Fvector& dir, float size)=0;
    // Prefer this function when possible
    virtual void add_SkeletonWallmark(const Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray, const Fvector& start,
        const Fvector& dir, float size) = 0;
    // net724: попадание пули - GPU-частицы DG (осколки, пыль, искры, щепки); axis - ось разлёта (от поверхности),
    // size - размер следа. true - рендер рисует сам (частицы F3 для этого попадания не нужны)
    virtual bool impact_particles(const Fvector& /*point*/, const Fvector& /*axis*/, float /*size*/, u16 /*material*/)
    {
        return false;
    }
    // net726 (A1): постоянный источник GPU-частиц DG на этот кадр - вид из configs\fx\gpu_particles.ltx ([kind_<имя>]),
    // частота - частиц в секунду (звать каждый кадр, пока источник жив). true - рендер рисует сам
    virtual bool particles_stream(const Fvector& /*pos*/, const Fvector& /*dir*/, pcstr /*kind*/, float /*rate*/)
    {
        return false;
    }
    // net727 (A2): силовое поле для GPU-частиц на этот кадр: type 0 - отталкивает, 1 - притягивает, 2 - воронка,
    // 3 - тело (капсула от pos высотой height: раздвигает, тянет со скоростью vel); strength - м/с²
    virtual void force_field(const Fvector& /*pos*/, float /*radius*/, const Fvector& /*vel*/, float /*strength*/,
        int /*type*/, float /*height*/)
    {
    }

    // virtual IBlender* blender_create (CLASS_ID cls) = 0;
    // virtual void blender_destroy (IBlender* &) = 0;

    virtual IRender_ObjectSpecific* ros_create(IRenderable* parent) = 0;
    virtual void ros_destroy(IRender_ObjectSpecific*&) = 0;

    // Lighting/glowing
    virtual IRender_Light* light_create() = 0;
    virtual void light_destroy(IRender_Light* p_){};
    virtual IRender_Glow* glow_create() = 0;
    virtual void glow_destroy(IRender_Glow* p_){};

    // Models
    virtual IRenderVisual* model_CreateParticles(pcstr name) = 0;
    // net628: есть ли эффект/группа частиц (model_CreateParticles на несуществующем - R_ASSERT)
    virtual bool model_ParticlesExist(pcstr /*name*/) { return true; }
    // net934 (RS4.1): заказать сборку базовой модели на фоне; true - уже готова (model_Create только скопирует),
    // false - собирается. Рендеры без фоновой сборки - всегда true (модель соберётся в model_Create, как было).
    virtual bool model_AsyncReady(pcstr /*name*/) { return true; }
    // virtual IRender_DetailModel* model_CreateDM (IReader* F) = 0;
    // virtual IRenderDetailModel* model_CreateDM (IReader* F) = 0;
    // virtual IRenderVisual* model_Create (pcstr name, IReader* data=0) = 0;
    virtual IRenderVisual* model_Create(pcstr name, IReader* data = 0) = 0;
    virtual IRenderVisual* model_CreateChild(pcstr name, IReader* data) = 0;
    virtual IRenderVisual* model_Duplicate(IRenderVisual* V) = 0;
    // virtual void model_Delete (IRenderVisual* & V, bool bDiscard=false) = 0;
    virtual void model_Delete(IRenderVisual*& V, bool bDiscard = false) = 0;
    // virtual void model_Delete (IRender_DetailModel* & F) = 0;
    virtual void model_Logging(bool bEnable) = 0;
    virtual void models_Prefetch() = 0;
    virtual void models_Clear(bool b_complete) = 0;

    // Occlusion culling
    virtual bool occ_visible(vis_data& V) = 0;
    virtual bool occ_visible(Fbox& B) = 0;
    virtual bool occ_visible(sPoly& P) = 0;

    // Main
    virtual void Calculate() = 0;
    virtual void Render() = 0;
    virtual void RenderMenu() = 0;

    virtual void BeforeWorldRender() = 0; //--#SM+#-- Перед рендерингом мира
    virtual void AfterWorldRender() = 0; //--#SM+#-- После рендеринга мира (до UI)

    virtual void Screenshot(ScreenshotMode mode = SM_NORMAL, pcstr name = nullptr) = 0;
    virtual void SetPostProcessParams(const SPPInfo& ppi) = 0;

    // Constructor/destructor
    virtual ~IRender() {}

public:
    //	Gamma correction functions
    virtual void setGamma(float fGamma) = 0;
    virtual void setBrightness(float fGamma) = 0;
    virtual void setContrast(float fGamma) = 0;
    virtual void updateGamma() = 0;

    //	Destroy
    virtual void OnDeviceDestroy(bool bKeepTextures) = 0;
    virtual void Destroy() = 0;
    virtual void Reset(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2) = 0;

    //	Init
    virtual void ObtainRequiredWindowFlags(u32& windowFlags) = 0;
    virtual void SetupStates() = 0;
    virtual void OnDeviceCreate(pcstr shName) = 0;
    virtual void Create(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2) = 0;

    //	Overdraw
    virtual void overdrawBegin() = 0;
    virtual void overdrawEnd() = 0;

    //	Resources control
    virtual void DeferredLoad(bool E) = 0;
    virtual void ResourcesDeferredUpload() = 0;
    virtual void ResourcesDeferredUnload() = 0;
    virtual void ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps) = 0;
    virtual void ResourcesDestroyNecessaryTextures() = 0;
    virtual void ResourcesStoreNecessaryTextures() = 0;
    virtual void ResourcesDumpMemoryUsage() = 0;

    //	HWSupport
    virtual bool HWSupportsShaderYUV2RGB() = 0;

    //	Device state
    virtual DeviceState GetDeviceState() = 0;
    virtual bool GetForceGPU_REF() = 0;
    virtual u32 GetCacheStatPolys() = 0;
    virtual void OnCameraUpdated() = 0;
    virtual void Begin() = 0;
    virtual void Clear() = 0;
    virtual void End() = 0;
    virtual void ClearTarget() = 0;
    virtual void SetCacheXform(Fmatrix& mView, Fmatrix& mProject) = 0;
    virtual void OnAssetsChanged() = 0;

    virtual RenderContext GetCurrentContext() const = 0;
    virtual void MakeContextCurrent(RenderContext context) = 0;

    // ВНИМАНИЕ: новые методы добавлять ТОЛЬКО В КОНЕЦ этого класса.
    // Вставка в середину сдвигает все последующие слоты таблицы виртуальных
    // функций, а модули собираются по отдельности: xrGame, собранный до
    // вставки, вызовет по старому номеру уже другой метод. 8 сентября это
    // стоило цикла - `GEnv.Render->model_Create()` из непересобранного xrGame
    // ушёл мимо и уронил загрузку уровня в player_hud::load().
    //
    // Смена рендера на лету. Обёртки, которые держат ref_shader/ref_texture
    // (шейдеры интерфейса, шрифты, массивы следов, свет с текстурой), отпускают
    // их до сноса устройства и создают заново по имени после подъёма. Без этого
    // старое устройство не уничтожается вовсе, и второе живёт рядом с ним - что
    // и заканчивалось DXGI_ERROR_DEVICE_REMOVED посреди загрузки уровня.
    virtual void renderer_detach() {}
    virtual void renderer_attach() {}

    // Число живых ссылок на устройство с меткой фазы. Своп разбирает рендер в
    // пять шагов, и одна цифра «на выходе» говорит только «не отпустили», но не
    // говорит где. 0 - устройства нет или API его не считает.
    virtual u32 log_device_refs_named(pcstr /*stage*/) { return 0; }

    // net333 (B2.1, doc/render_plan.md): маркер фазы кадра для отладчиков GPU (RenderDoc, PIX,
    // Nsight) - DX11 user annotation / отладочная группа GL. Движок ставит их вокруг фаз, о
    // которых рендер не знает (сцена целиком, интерфейс, оверлей). name - ASCII, до 63 знаков;
    // вызовы парные. В MASTER_GOLD - пусто, как PIX_EVENT.
    virtual void MarkerBegin(pcstr /*name*/) {}
    virtual void MarkerEnd() {}

    // net406 (T3, doc/threads_plan.md): стадия кадра `poses` - позы скелетов, которые просили в прошлом кадре,
    // считаются до рендера (xray::anim::SkeletonPose::CalculateWantedPoses). Возвращает число поз.
    virtual u32 CalculatePoses() { return 0; }

    // net625: лужа в точке мира (0..1: 1 - лужа по уровню луж и рисунку, как в rain_patch_normal.ps DG). Крышу над
    // точкой не учитывает (это - лучом у вызывающего). Не DG - 0
    virtual float PuddleAt(const Fvector& /*world_pos*/) { return 0.f; }
    // net640: поверхности мира (DG): out[0] мокрость, [1] лужи, [2] роса, [3] иней (0..1); 0 - нет (не DG)
    virtual int DgSurfaceState(float* /*out4*/) { return 0; }
};

// net333: маркер на время блока; render может быть nullptr (сервер без рендера)
class RenderMarkerScope
{
    IRender* m_render;

public:
    RenderMarkerScope(IRender* render, pcstr name) : m_render(render)
    {
        if (m_render)
            m_render->MarkerBegin(name);
    }
    ~RenderMarkerScope()
    {
        if (m_render)
            m_render->MarkerEnd();
    }
    RenderMarkerScope(const RenderMarkerScope&) = delete;
    RenderMarkerScope& operator=(const RenderMarkerScope&) = delete;
};

// resources: destruction goes back to the active renderer
inline IRender_Light::~IRender_Light()
{
    if (GEnv.Render)
        GEnv.Render->light_destroy(this);
}

inline IRender_Glow::~IRender_Glow()
{
    if (GEnv.Render)
        GEnv.Render->glow_destroy(this);
}
