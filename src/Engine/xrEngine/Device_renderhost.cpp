#include "stdafx.h"

#include "device.h"
#include "IGame_Persistent.h"
#include "IGame_Level.h"
#include "CustomHUD.h"
#include "Environment.h"
#include "GameFont.h"
#include "xr_object.h"
#include "xr_level_controller.h"
#include "world/World.h" // net375

// IRenderHost: game & level queries. This is the single place where the
// renderer's questions meet the engine's globals; the renderer itself never
// names g_pGamePersistent / g_pGameLevel (architecture step 2b.2).

bool CRenderDevice::HasLevel() const { return g_pGameLevel != nullptr; }

float CRenderDevice::VisDistance() const { return psVisDistance; }

bool CRenderDevice::HUDLeftHanded() const { return psHUD_Flags.test(HUD_LEFT_HANDED); }

IGameFont* CRenderDevice::CreateFont(pcstr section) { return xr_new<CGameFont>(section); }

void CRenderDevice::DestroyFont(IGameFont*& font) { xr_delete(font); }

IEnvironmentState& CRenderDevice::Environment()
{
    VERIFY(g_pGamePersistent);
    return g_pGamePersistent->Environment();
}

ISpatial_DB& CRenderDevice::SpatialSpace()
{
    VERIFY(g_pGamePersistent);
    return g_pGamePersistent->SpatialSpace;
}

ShadersExternalData& CRenderDevice::ShaderConstants()
{
    VERIFY(g_pGamePersistent && g_pGamePersistent->m_pGShaderConstants);
    return *g_pGamePersistent->m_pGShaderConstants;
}

bool CRenderDevice::OnRenderPPUI_query()
{
    return g_pGamePersistent ? g_pGamePersistent->OnRenderPPUI_query() : false;
}

void CRenderDevice::OnRenderPPUI_main()
{
    if (g_pGamePersistent)
        g_pGamePersistent->OnRenderPPUI_main();
}

void CRenderDevice::OnRenderPPUI_PP()
{
    if (g_pGamePersistent)
        g_pGamePersistent->OnRenderPPUI_PP();
}

void CRenderDevice::GetCurrentDof(Fvector3& dof)
{
    if (g_pGamePersistent)
        g_pGamePersistent->GetCurrentDof(dof);
    else
        dof.set(-1.4f, 0.0f, 250.f); // IGame_Persistent's default
}

void CRenderDevice::SetBaseDof(const Fvector3& dof)
{
    if (g_pGamePersistent)
        g_pGamePersistent->SetBaseDof(dof);
}

bool CRenderDevice::MainMenuActiveOrLevelNotExist()
{
    return g_pGamePersistent ? g_pGamePersistent->MainMenuActiveOrLevelNotExist() : true;
}

bool CRenderDevice::MainMenuCanSkipSceneRendering()
{
    IMainMenu* menu = g_pGamePersistent ? g_pGamePersistent->m_pMainMenu : nullptr;
    return menu ? menu->CanSkipSceneRendering() : false;
}

void CRenderDevice::OnSectorChanged(IRender_Sector::sector_id_t sector)
{
    if (g_pGamePersistent)
        g_pGamePersistent->OnSectorChanged(sector);
}

pcstr CRenderDevice::GameType() const
{
    return g_pGamePersistent ? g_pGamePersistent->m_game_params.m_game_type : "";
}

void CRenderDevice::LoadBegin()
{
    if (g_pGamePersistent)
        g_pGamePersistent->LoadBegin();
}

void CRenderDevice::LoadEnd()
{
    if (g_pGamePersistent)
        g_pGamePersistent->LoadEnd();
}

void CRenderDevice::LoadTitle(pcstr title)
{
    if (g_pGamePersistent)
        g_pGamePersistent->LoadTitle(title);
}

CObjectSpace& CRenderDevice::ObjectSpace()
{
    VERIFY(g_pGameLevel);
    return g_pGameLevel->ObjectSpace;
}

IHUDRenderable* CRenderDevice::HUD() { return g_pGameLevel ? g_pGameLevel->pHUD : nullptr; }

shared_str CRenderDevice::LevelName() { return g_pGameLevel ? g_pGameLevel->name() : shared_str(""); }

IRenderable* CRenderDevice::ViewEntityRenderable()
{
    return g_pGameLevel ? g_pGameLevel->CurrentViewEntity() : nullptr;
}

ISpatial* CRenderDevice::ViewEntitySpatial()
{
    return g_pGameLevel ? g_pGameLevel->CurrentViewEntity() : nullptr;
}

const IObjectPhysicsCollision* CRenderDevice::PhysicsCollision(IGameObject* obj)
{
    return obj ? obj->physics_collision() : nullptr;
}

// ---- engine-owned globals exposed to the renderer ----
extern ENGINE_API bool g_bRendering;
extern ENGINE_API float psHUD_FOV;
extern ENGINE_API Fvector2 g_current_font_scale;
extern ENGINE_API shared_str current_player_hud_sect;

const Flags32& CRenderDevice::DeviceFlags() { return psDeviceFlags; }
const DeviceMode& CRenderDevice::DeviceModeInfo() { return psDeviceMode; }
bool CRenderDevice::IsRendering() { return g_bRendering; }
bool CRenderDevice::DebugEnabled() { return bDebug; }
float CRenderDevice::HUDFov() { return psHUD_FOV; }
const Fvector2& CRenderDevice::FontScale() { return g_current_font_scale; }
pcstr CRenderDevice::PlayerHudSection() { return current_player_hud_sect.c_str(); }
int CRenderDevice::TextureLOD() { return psTextureLOD; }
bool CRenderDevice::IsShadowOfChernobylMode() { return ShadowOfChernobylMode; }
bool CRenderDevice::IsClearSkyMode() { return ClearSkyMode; }
bool CRenderDevice::IsEnoughAddressSpaceAvailable() { return is_enough_address_space_available(); }

pcstr CRenderDevice::ActionBinding(u32 actionId)
{
    static_assert(kLASTACTION < type_max<u8>, "Modify the code to have more than 255 actions.");
    if (actionId >= kLASTACTION)
        return "";
    pcstr binding = GetActionBinding(static_cast<EGameActions>(actionId));
    return binding ? binding : "";
}

// net375 (W3): ветер мира - трава и листва (Layers/xrRender: DetailManager, FTreeVisual).
RenderWind CRenderDevice::WorldWind()
{
    RenderWind w;
    const world::World& wd = world::instance();
    if (!wd.valid())
        return w;
    const world::State& s = wd.state();
    w.dir.setHP(s.wind_direction, 0.f); // как World::conditions_at
    w.speed = s.wind_speed;
    w.mean = s.wind_mean;
    w.valid = true;
    return w;
}

// net521: «снаружи» у камеры для тумана рендера (в помещении - пыль в лучах из окон, меньше света неба);
// проба может не ответить в этом кадре (бюджет) - прежнее значение; сглаживание ~0,3 с
float CRenderDevice::WorldOutdoorAtEye()
{
    static float s_value = 1.f;
    world::World& wd = world::instance();
    if (!wd.valid())
    {
        s_value = 1.f;
        return s_value;
    }
    const float o = wd.outdoor_at(vCameraPosition);
    if (o >= 0.f)
    {
        const float k = std::clamp(fTimeDelta / 0.3f, 0.f, 1.f);
        s_value += (std::clamp(o, 0.f, 1.f) - s_value) * k;
    }
    return s_value;
}

u32 CRenderDevice::GrassBenders(const Fvector& eye, float range, Fvector4* out, u32 max)
{
    return world::instance().benders(eye, range, out, max);
}
