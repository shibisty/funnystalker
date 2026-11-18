#include "stdafx.h"
#include "Core/xrCore/frame_census.h" // net875
#include "IGame_Level.h"
#include "IGame_Persistent.h"

#include "CustomHUD.h"
#include "Render.h"
#include "GameFont.h"
#include "Core/xrCore/common/LevelStructure.hpp"
#include "CameraManager.h"
#include "SdkCamera.h" // net1411
#include "xr_object.h"
#include "Feel_Sound.h"
#include "Engine/xrEngine/api/engine/ai_sounds.h" // net195: SOUND_TYPE_*
#include "Engine/xrEngine/materials/GameMtlLib.h" // net394: прозрачные для среды звука материалы
#include "Core/xrCore/CrashReport.h" // net755

ENGINE_API IGame_Level* g_pGameLevel = NULL;
extern bool g_bLoaded;

IGame_Level::IGame_Level()
    : ObjectSpace(&g_pGamePersistent->SpatialSpace)
{
    ZoneScoped;

    m_pCameras = xr_new<CCameraManager>(true);
    g_pGameLevel = this;
    pLevel = NULL;
    bReady = false;
    pCurrentEntity = NULL;
    pCurrentViewEntity = NULL;
    Sound = GEnv.Sound->create_scene();
    if (GEnv.Sound) GEnv.Sound->set_default_scene(Sound); // net1175
#ifndef MASTER_GOLD
    GEnv.Render->ResourcesDumpMemoryUsage();
#endif
}

IGame_Level::~IGame_Level()
{
    ZoneScoped;

    if (strstr(Core.Params, "-nes_texture_storing"))
        GEnv.Render->ResourcesStoreNecessaryTextures();
    xr_delete(pLevel);

    // Render-level unload
    GEnv.Render->level_Unload();
    xr_delete(m_pCameras);
    // Unregister
    Device.seqRender.Remove(this);
    Device.seqFrame.Remove(this);
    CCameraManager::ResetPP();
    ///////////////////////////////////////////
    if (GEnv.Sound) GEnv.Sound->set_default_scene(g_pGamePersistent->m_pSound); // net1175
    GEnv.Sound->destroy_scene(Sound);
#ifndef MASTER_GOLD
    GEnv.Render->ResourcesDumpMemoryUsage();
#endif

    u32 m_base = 0, c_base = 0, m_lmaps = 0, c_lmaps = 0;
    if (GEnv.Render)
        GEnv.Render->ResourcesGetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);

    Msg("* [ D3D ]: textures[%d K]", (m_base + m_lmaps) / 1024);
}

void IGame_Level::net_Stop()
{
    ZoneScoped;

    // XXX: why update 6 times?
    for (int i = 0; i < 6; i++)
        Objects.Update(false);
    // Destroy all objects
    Objects.Unload();
    IR_Release();

    bReady = false;
}

//-------------------------------------------------------------------------------------------
// extern CStatTimer tscreate;

namespace
{
void build_callback(Fvector* V, u32 Vcnt, CDB::TRI* T, u32 Tcnt, void* params)
{
    g_pGameLevel->Load_GameSpecific_CFORM(T, Tcnt);
}

void serialize_callback(IWriter& writer)
{
    g_pGameLevel->Load_GameSpecific_CFORM_Serialize(writer);
}

bool deserialize_callback(IReader& reader)
{
    return g_pGameLevel->Load_GameSpecific_CFORM_Deserialize(reader);
}

void remapping_materials_callback(CDB::TRI* T, u32 Tcnt, xr_map<u16, shared_str>& gameMtls)
{
    g_pGameLevel->Load_GameSpecific_CFORM_SetMaterials(T, Tcnt, gameMtls);
}
} // namespace

bool IGame_Level::Load(u32 dwNum)
{
    ZoneScoped;

    // Initialize level data
    g_pGamePersistent->Level_Set(dwNum);
    string_path temp;
    if (!FS.exist(temp, "$level$", "level.ltx"))
        xrDebug::Fatal(DEBUG_INFO, "Can't find level configuration file '%s'.", temp);
    pLevel = xr_new<CInifile>(temp);
    if (const auto* level_path = FS.get_path("$level$")) // net755: уровень - в отчёт о падении
    {
        xray::crash::SetTag("level", level_path->m_Add);
        xray::crash::Breadcrumb("level", level_path->m_Add);
    }

    // Open
    g_pGamePersistent->LoadTitle("st_opening_stream");
    IReader* LL_Stream = FS.r_open("$level$", "level");
    IReader& fs = *LL_Stream;

    // Header
    hdrLEVEL H;
    fs.r_chunk_safe(fsL_HEADER, &H, sizeof(H));
    R_ASSERT2(XRCL_PRODUCTION_VERSION == H.XRLC_version, "Incompatible level version.");

    // CForms
    g_pGamePersistent->LoadTitle("st_loading_cform");

    ObjectSpace.Load(build_callback, serialize_callback, deserialize_callback, remapping_materials_callback);
    // Уровень сменили посреди прогрева (хост попросил jump_to_level, пока шли
    // кадры precache): свет прогрева сидит в дереве ПРОШЛОГО уровня, а
    // initialize() ниже это дерево сносит. Его destroy на последнем кадре
    // прогрева - уже в загрузочном экране нового уровня - шёл по мёртвому узлу:
    // ACCESS_VIOLATION в ISpatial_DB::_remove из RenderEnd. Прогрев отменяем,
    // пока дерево живо.
    Device.PreCacheAbort();
    g_pGamePersistent->SpatialSpace.initialize(ObjectSpace.GetBoundingVolume());
    g_pGamePersistent->SpatialSpacePhysic.initialize(ObjectSpace.GetBoundingVolume());

    Sound->set_geometry_occ(ObjectSpace.GetStaticModel(), ObjectSpace.GetBoundingVolume());
    {
        // net394: лучи среды и эха проходят сквозь то, что звук почти не глушит (gamemtl
        // fSndOcclusionFactor >= 0.85: кусты, сетка рабица, невидимые лестницы и стены) - иначе куст
        // или забор у слушателя - «тесная комната» и громкий реверб.
        xr_vector<u8> transparent(GMLib.CountMaterial(), 0);
        u32 count = 0;
        for (u16 i = 0; i < transparent.size(); ++i)
            if (const SGameMtl* m = GMLib.GetMaterialByIdx(i); m && m->fSndOcclusionFactor >= 0.85f)
            {
                transparent[i] = 1;
                ++count;
            }
        Msg("* [sound] probe: %u of %u materials transparent for environment rays", count, u32(transparent.size()));
        Sound->set_probe_transparent_materials(std::move(transparent));
    }
    Sound->set_handler([](const ref_sound& S, float range)
    {
        if (g_pGameLevel && S && S->feedback)
            g_pGameLevel->SoundEvent_Register(S, range);
    });

    // Render-level Load
    GEnv.Render->level_Load(LL_Stream);
    // tscreate.FrameEnd ();
    // Msg ("* S-CREATE: %f ms, %d times",tscreate.result,tscreate.count);

    // Objects
    g_pGamePersistent->Environment().mods_load();
    R_ASSERT(Load_GameSpecific_Before());
    Objects.Load();
    //. ANDY R_ASSERT (Load_GameSpecific_After ());

    // Done
    FS.r_close(LL_Stream);
    bReady = true;

    if (!GEnv.isDedicatedServer && !g_headless) // net142: ни ввода, ни рендера
    {
        IR_Capture();
        Device.seqRender.Add(this);
    }

    Device.seqFrame.Add(this);
    return true;
}

int psNET_DedicatedSleep = 5;
void IGame_Level::OnRender()
{
    ZoneScoped;

    if (GEnv.isDedicatedServer)
    {
        Sleep(psNET_DedicatedSleep);
        return;
    }

    // if (_abs(Device.fTimeDelta)<EPS_S) return;

    // Level render, only when no client output required
    {
        RenderMarkerScope marker(GEnv.Render, "scene"); // net333: отсечение + сцена до постобработки
        {
            frame_census::Scope census_calc_("render", "level_calculate"); // net875
            GEnv.Render->Calculate();
        }
        {
            frame_census::Scope census_render_("render", "level_render"); // net875: граф фаз (rphase) и вне его
            GEnv.Render->Render();
        }
    }

    // Font
    // pApp->pFontSystem->SetSizeI(0.023f);
    // pApp->pFontSystem->OnRender();
}

void IGame_Level::OnFrame()
{
    ZoneScoped;

    SoundEvent_Dispatch();

    // Log ("- level:on-frame: ",u32(Device.dwFrame));
    // if (_abs(Device.fTimeDelta)<EPS_S) return;

    // Update all objects
    VERIFY(bReady);
    Objects.Update(false);
    SdkCameraDriveIdle(); // net1411: актёра нет - свободная камера SDK ведёт камеру уровня сама
    pHUD->OnFrame();

    // Ambience
    if (Sounds_Random.size() && (Device.dwTimeGlobal > Sounds_Random_dwNextTime))
    {
        Sounds_Random_dwNextTime = Device.dwTimeGlobal + ::Random.randI(10000, 20000);
        Fvector pos;
        pos.random_dir().normalize().mul(::Random.randF(30, 100)).add(Device.vCameraPosition);
        int id = ::Random.randI(Sounds_Random.size());
        if (Sounds_Random_Enabled)
        {
            Sounds_Random[id].play_at_pos(0, pos, 0);
            Sounds_Random[id].set_volume(1.f);
            Sounds_Random[id].set_range(10, 200);
        }
    }
}

void IGame_Level::DumpStatistics(IGameFont& font, IPerformanceAlert* alert) { Objects.DumpStatistics(font, alert); }
// ==================================================================================================

void CServerInfo::AddItem(pcstr name_, pcstr value_, u32 color_)
{
    shared_str s_name(name_);
    AddItem(s_name, value_, color_);
}

void CServerInfo::AddItem(shared_str& name_, pcstr value_, u32 color_)
{
    SItem_ServerInfo it;
    // shared_str s_name = CStringTable().translate( name_ );

    // xr_strcpy( it.name, s_name.c_str() );
    xr_strcpy(it.name, name_.c_str());
    xr_strcat(it.name, " = ");
    xr_strcat(it.name, value_);
    it.color = color_;

    if (data.size() < max_item)
    {
        data.push_back(it);
    }
}

void IGame_Level::SetEntity(IGameObject* O)
{
    if (pCurrentEntity)
        pCurrentEntity->On_LostEntity();

    if (O)
        O->On_SetEntity();

    pCurrentEntity = pCurrentViewEntity = O;
}

void IGame_Level::SetViewEntity(IGameObject* O)
{
    if (pCurrentViewEntity)
        pCurrentViewEntity->On_LostEntity();

    if (O)
        O->On_SetEntity();

    pCurrentViewEntity = O;
}

// net195 (S0, doc/sound_plan.md): перепись событий звука для ИИ на уровне -
// сколько событий пришло из звука (по классу источника), сколько адресатов
// (Feel::Sound) их получило. Строка "~ snd.census" раз в 5 с при -snd_diag,
// вместе со счётчиками xrSound (sound_census()).
namespace
{
struct LevelSoundCensus
{
    u32 registered{}, weapon{}, monster{}, item{}, world{}, anomaly{}, other{};
    u32 delegates{}, dispatched{};
    u32 last_report{};
};
LevelSoundCensus s_level_census;

void count_event_class(u32 g_type)
{
    LevelSoundCensus& c = s_level_census;
    ++c.registered;
    if (g_type & SOUND_TYPE_WEAPON)
        ++c.weapon;
    else if (g_type & SOUND_TYPE_MONSTER)
        ++c.monster;
    else if (g_type & SOUND_TYPE_ITEM)
        ++c.item;
    else if (g_type & SOUND_TYPE_WORLD)
        ++c.world;
    else if (g_type & SOUND_TYPE_ANOMALY)
        ++c.anomaly;
    else
        ++c.other;
}

void report_sound_census()
{
    if (!GEnv.Sound || !GEnv.Sound->census_enabled()) // net1175: через интерфейс
        return;
    LevelSoundCensus& c = s_level_census;
    if (Device.dwTimeGlobal - c.last_report < 5000)
        return;
    c.last_report = Device.dwTimeGlobal;
    const SoundCensus& s = *GEnv.Sound->census();
    DiagMsg("~ snd.census: create=%u (no_device=%u no_source=%u) play=%u (no_device=%u no_handle=%u) "
        "target=%u steal=%u events=%u | level: registered=%u [weapon=%u monster=%u item=%u world=%u anomaly=%u "
        "other=%u] delegates=%u dispatched=%u | targets=%u busy_max=%u emitters_max=%u update_avg=%.3f "
        "update_max=%.3f ms",
        s.create, s.create_no_device,
        s.create_no_source, s.play, s.play_no_device, s.play_no_handle, s.to_target, s.steals, s.events,
        c.registered, c.weapon, c.monster, c.item, c.world, c.anomaly, c.other, c.delegates, c.dispatched,
        s.targets, s.targets_busy_max, s.emitters_max, s.updates ? float(s.update_us) / s.updates / 1000.f : 0.f,
        float(s.update_us_max) / 1000.f);
    if (s.async_created || s.async_waiting)
        DiagMsg("~ snd.async: created=%u play_waiting=%u played_late=%u dropped_late=%u", s.async_created,
            s.async_waiting, s.async_played, s.async_late); // net930
}
} // namespace

void IGame_Level::SoundEvent_Register(const ref_sound& S, float range)
{
    if (!g_bLoaded)
        return;
    if (!S)
        return;
    if (S->g_object && S->g_object->getDestroy())
    {
        S->g_object = 0;
        return;
    }
    if (0 == S->feedback)
        return;

    count_event_class(S->g_type); // net195

    clamp(range, 0.1f, 500.f);

    const CSound_params* p = S->feedback->get_params();
    Fvector snd_position = p->position;
    if (S->feedback->is_2D())
    {
        snd_position.add(GEnv.Sound->listener_position());
    }

    VERIFY(p && _valid(range));
    range = std::min(range, p->max_ai_distance);
    VERIFY(_valid(snd_position));
    VERIFY(_valid(p->max_ai_distance));
    VERIFY(_valid(p->volume));

    // Query objects
    Fvector bb_size = {range, range, range};
    g_pGamePersistent->SpatialSpace.q_box(snd_ER, 0, STYPE_REACTTOSOUND, snd_position, bb_size);

    // Iterate
    for (auto& it : snd_ER)
    {
        Feel::Sound* L = it->dcast_FeelSound();
        if (0 == L)
            continue;
        IGameObject* CO = it->dcast_GameObject();
        VERIFY(CO);
        if (CO->getDestroy())
            continue;

        // Energy and signal
        VERIFY(_valid(it->GetSpatialData().sphere.P));
        const float dist = snd_position.distance_to(it->GetSpatialData().sphere.P);
        if (dist > p->max_ai_distance)
            continue;
        VERIFY(_valid(dist));
        VERIFY2(!fis_zero(p->max_ai_distance), S->handle->file_name());
        float Power = (1.f - dist / p->max_ai_distance) * p->volume;
        VERIFY(_valid(Power));
        if (Power > EPS_S)
        {
            const float occ = Sound->get_occlusion_to(it->GetSpatialData().sphere.P, snd_position);
            VERIFY(_valid(occ));
            Power *= occ;
            if (Power > EPS_S)
            {
                _esound_delegate D = {L, S, Power};
                snd_Events.push_back(D);
                ++s_level_census.delegates; // net195
            }
        }
    }
    snd_ER.clear();
}

void IGame_Level::SoundEvent_Dispatch()
{
    ZoneScoped;
    report_sound_census(); // net195
    while (!snd_Events.empty())
    {
        _esound_delegate& D = snd_Events.back();
        VERIFY(D.dest && D.source);
        if (D.source->feedback)
        {
            ++s_level_census.dispatched; // net195
            D.dest->feel_sound_new(D.source->g_object, D.source->g_type, D.source->g_userdata,

                D.source->feedback->is_2D() ? Device.vCameraPosition : D.source->feedback->get_params()->position,
                D.power);
        }
        snd_Events.pop_back();
    }
}

// Lain: added
void IGame_Level::SoundEvent_OnDestDestroy(Feel::Sound* obj)
{
    struct rem_pred
    {
        rem_pred(Feel::Sound* obj) : m_obj(obj) {}
        bool operator()(const _esound_delegate& d) { return d.dest == m_obj; }
    private:
        Feel::Sound* m_obj;
    };

    snd_Events.erase(std::remove_if(snd_Events.begin(), snd_Events.end(), rem_pred(obj)), snd_Events.end());
}
