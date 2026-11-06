#include "stdafx.h"

#include "Core/xrCore/common/LevelStructure.hpp"
#include "Core/xrCore/cdb/Intersect.hpp"

#include "SoundRender_Core.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h" // net200
#include "Engine/xrEngine/api/sound/SoundProbe.h"  // net203
#include "Engine/xrEngine/api/engine/ai_sounds.h" // net215

#include <array>

CSoundRender_Scene::~CSoundRender_Scene()
{
    ZoneScoped;

    stop_emitters();

    set_geometry_occ(nullptr, {});
    set_geometry_som(nullptr);
    set_geometry_env(nullptr);

    // remove emitters
    for (auto& emit : s_emitters)
        xr_delete(emit);
    s_emitters.clear();

    xr_delete(geom_ENV);
    xr_delete(geom_SOM);
}

void CSoundRender_Scene::stop_emitters() const
{
    for (const auto& emit : s_emitters)
        emit->stop(false);
}

int CSoundRender_Scene::pause_emitters(bool pauseState)
{
    m_iPauseCounter += pauseState ? +1 : -1;
    VERIFY(m_iPauseCounter >= 0);

    for (const auto& emit : s_emitters)
        emit->pause(pauseState, pauseState ? m_iPauseCounter : m_iPauseCounter + 1);

    return m_iPauseCounter;
}

void CSoundRender_Scene::set_handler(sound_event* E) { sound_event_handler = E; }

void CSoundRender_Scene::set_geometry_occ(CDB::MODEL* M, const Fbox& /*aabb*/)
{
    geom_MODEL = M;
    ++m_geometry_generation; // net207: кэш сред источников - заново
}

void CSoundRender_Scene::set_probe_transparent_materials(xr_vector<u8> transparent)
{
    m_probe_transparent = std::move(transparent);
    ++m_geometry_generation; // кэш сред источников - заново
}

bool CSoundRender_Scene::nearest_solid(const Fvector& P, const Fvector& dir, float range, float& distance)
{
    if (m_probe_transparent.empty())
    {
        geom_DB.ray_query(CDB::OPT_ONLYNEAREST, geom_MODEL, P, dir, range);
        if (!geom_DB.r_count())
            return false;
        distance = geom_DB.r_begin()->range;
        return true;
    }
    // все попадания - ближайшее непрозрачное (в кусте лучи упирались в листву в полуметре: «ящик» 1.5 м)
    geom_DB.ray_query(0, geom_MODEL, P, dir, range);
    const size_t count = geom_DB.r_count();
    if (!count)
        return false;
    const CDB::TRI* tris = geom_MODEL->get_tris();
    const CDB::RESULT* results = geom_DB.r_begin();
    bool found = false;
    for (size_t k = 0; k < count; ++k)
    {
        const CDB::RESULT* r = results + k;
        const u32 m = tris[r->id].material;
        if (m < m_probe_transparent.size() && m_probe_transparent[m])
            continue;
        if (!found || r->range < distance)
            distance = r->range;
        found = true;
    }
    return found;
}

void CSoundRender_Scene::set_geometry_som(IReader* I)
{
    ZoneScoped;

    xr_delete(geom_SOM);
    if (nullptr == I)
        return;

    // check version
    R_ASSERT(I->find_chunk(0));
    [[maybe_unused]] const u32 version = I->r_u32();
    VERIFY2(version == 0, "Invalid SOM version");

    struct SOM_poly
    {
        Fvector3 v1;
        Fvector3 v2;
        Fvector3 v3;
        u32 b2sided;
        float occ;
    };

    CDB::Collector CL;
    {
        // load geometry
        IReader* geom = I->open_chunk(1);
        VERIFY2(geom, "Corrupted SOM file");
        if (!geom)
            return;

        // Load tris and merge them
        const auto begin = static_cast<SOM_poly*>(geom->pointer());
        const auto end = static_cast<SOM_poly*>(geom->end());
        for (SOM_poly* poly = begin; poly != end; ++poly)
        {
            CL.add_face_packed_D(poly->v1, poly->v2, poly->v3, *(u32*)&poly->occ, 0.01f);
            if (poly->b2sided)
                CL.add_face_packed_D(poly->v3, poly->v2, poly->v1, *(u32*)&poly->occ, 0.01f);
        }
        geom->close();
    }

    // Create AABB-tree
    geom_SOM = xr_new<CDB::MODEL>();
    geom_SOM->build(CL.getV(), CL.getVS(), CL.getT(), CL.getTS());
}

void CSoundRender_Scene::set_geometry_env(IReader* I)
{
    ZoneScoped;

    xr_delete(geom_ENV);
    if (nullptr == I)
        return;
    const auto envLib = SoundRender->Parent.get_env_library();
    if (!envLib)
        return;

    // Associate names
    xr_vector<u16> ids;
    IReader* names = I->open_chunk(0);
    while (!names->eof())
    {
        string256 n;
        names->r_stringZ(n, sizeof(n));
        const int id = envLib->GetID(n);
        R_ASSERT(id >= 0);
        ids.push_back((u16)id);
    }
    names->close();

    // Load geometry
    IReader* geom_ch = I->open_chunk(1);

    u8* _data = (u8*)xr_malloc(geom_ch->length());

    memcpy(_data, geom_ch->pointer(), geom_ch->length());

    IReader* geom = xr_new<IReader>(_data, geom_ch->length(), 0);

    hdrCFORM H;
    geom->r(&H, sizeof(hdrCFORM));
    Fvector* verts = (Fvector*)geom->pointer();
    CDB::TRI* tris = (CDB::TRI*)(verts + H.vertcount);
    for (u32 it = 0; it < H.facecount; it++)
    {
        CDB::TRI* T = tris + it;
        const u16 id_front = (u16)((T->dummy & 0x0000ffff) >> 0); //	front face
        const u16 id_back = (u16)((T->dummy & 0xffff0000) >> 16); //	back face
        R_ASSERT(id_front < (u16)ids.size());
        R_ASSERT(id_back < (u16)ids.size());
        T->dummy = u32(ids[id_back] << 16) | u32(ids[id_front]);
    }
    geom_ENV = xr_new<CDB::MODEL>();
    geom_ENV->build(verts, H.vertcount, tris, H.facecount);
#ifdef _EDITOR // XXX: may be we are interested in applying env in the game build too?
    env_apply();
#endif
    geom_ch->close();
    geom->close();
    xr_free(_data);
}

// net195: перепись - просьба сыграть и почему не сыграли (нет устройства,
// нет файла). true - играть.
// net213: -snd_diag - какие звуки запускают чаще всего (раз в 5 с - топ в
// лог, CSoundRender_Core::report_top_sounds). Прогон 26.09: 230 запусков
// в секунду, все 128 голосов заняты, звуки «как зациклены».
static xr_unordered_map<const CSound_source*, std::array<u32, 2>> s_play_top; // запуски, перезапуски (rewind)

void sound_play_top(xr_vector<std::pair<const CSound_source*, std::pair<u32, u32>>>& out)
{
    out.clear();
    for (const auto& [src, c] : s_play_top)
        out.emplace_back(src, std::make_pair(c[0], c[1]));
    s_play_top.clear();
}

// net215: предохранитель - один и тот же тихий файл не чаще 40 запусков в
// секунду (выстрелы и взрывы - без ограничения; net220: только для
// play_no_feedback). Шторм шагов по рабице
// (~220 в секунду на 4 файла) занимал все голоса; лишнее отбрасывается.
struct PlayRate
{
    u32 window{};
    u32 count{};
};
static xr_unordered_map<const CSound_source*, PlayRate> s_play_rate;
static u32 s_play_dropped{};

u32 sound_play_dropped()
{
    const u32 n = s_play_dropped;
    s_play_dropped = 0;
    return n;
}

static bool play_rate_ok(const ref_sound& S)
{
    if (!S._handle() || (u32(S->g_type) & (SOUND_TYPE_SHOOTING | SOUND_TYPE_OBJECT_EXPLODING)))
        return true;
    const u32 now = u32(SoundRender->TimerPersistent.GetElapsed_ms());
    PlayRate& r = s_play_rate[S._handle()];
    if (now - r.window >= 1000)
    {
        r.window = now;
        r.count = 0;
    }
    if (++r.count <= 40)
        return true;
    ++s_play_dropped;
    return false;
}

static bool census_play(const ref_sound& S, bool rate_guard = false)
{
    SoundCensus& census = sound_census();
    ++census.play;
    // net220: только «выстрелил и забыл» (play_no_feedback: шаги, удары,
    // попадания). Петли и звуки с обратной связью (аномалии, эмбиент) на
    // загрузке уровня стартуют сотнями за секунду - прогон 26.09: 61-89
    // петель buzz_idle отброшено, эти аномалии остались бы немыми.
    if (rate_guard && !play_rate_ok(S))
        return false;
    if (sound_census_enabled() && S._handle())
    {
        auto& c = s_play_top[S._handle()];
        ++c[0];
        if (S._feedback())
            ++c[1];
    }
    if (!SoundRender->bPresent)
    {
        ++census.play_no_device;
        return false;
    }
    if (!S._handle())
    {
        ++census.play_no_handle;
        return false;
    }
    return true;
}

// net200: 2D по флагу или если звук не моно.
// net202: многоканальный звук, который просили в 3D у объекта (НПС, предмет),
// сводится в моно и звучит из мира: стерео-файл перезарядки у НПС больше
// не играет «в ухо». Без объекта многоканальный звук - 2D-подложка, как было:
// так играют фоны погоды (ambient\background\*, стерео, play_at_pos без
// объекта). Раз на файл - строка в лог разработчика.
static void choose_space(ref_sound& S, IGameObject* O, u32 flags)
{
    auto* emitter = static_cast<CSoundRender_Emitter*>(S._feedback());
    const u16 channels = S._handle()->channels_num();
    if ((flags & sm_2D) || channels == 1)
    {
        if (flags & sm_2D)
            emitter->switch_to_2D();
        return;
    }
    const bool downmix = O != nullptr;
#ifndef MASTER_GOLD
    auto* source = static_cast<CSoundRender_Source*>(S._handle());
    if (!source->m_warned_3d)
    {
        source->m_warned_3d = true;
        if (downmix)
            Msg("~ sound: %s: %u channels at an object in 3D - downmixed to mono", source->file_name(), channels);
        else if (channels > 2)
            Msg("~ sound: %s: %u channels requested as 3D - played as 2D", source->file_name(), channels);
    }
#endif
    if (!emitter->target) // голос уже звучит в своём формате - не менять на ходу
        emitter->bDownmix = downmix;
    if (!emitter->bDownmix)
        emitter->switch_to_2D();
}

// net930: источник ещё грузится на фоне - запомнить play (CSoundRender_Core::async_pump сыграет, когда готов);
// готов - досчитать длину/байты/тип у CSound, созданного для заготовки
static bool async_defer(ISoundScene* scene, ref_sound& S, CSoundRender_Core::PendingKind kind, u32 flags,
    float delay, const Fvector* pos, const float* vol, const float* freq)
{
    if (!S._get() || !S._handle() || !SoundRender->bPresent)
        return false;
    if (SoundRender->source_ready(S._handle()))
    {
        CSoundRender_Core::async_refresh(*S);
        return false;
    }
    CSoundRender_Core::PendingPlay p;
    p.sound = S;
    p.scene = scene;
    p.kind = kind;
    p.flags = flags;
    p.delay = delay;
    if (pos)
    {
        p.pos = *pos;
        p.has_pos = true;
    }
    if (vol)
    {
        p.vol = *vol;
        p.has_vol = true;
    }
    if (freq)
    {
        p.freq = *freq;
        p.has_freq = true;
    }
    ++sound_census().async_waiting;
    SoundRender->async_play_pending(std::move(p));
    return true;
}

void CSoundRender_Scene::play(ref_sound& S, IGameObject* O, u32 flags, float delay)
{
    if (async_defer(this, S, CSoundRender_Core::PendingKind::play, flags, delay, nullptr, nullptr, nullptr)) // net930
        return;
    if (!census_play(S)) // net195
        return;
    S->g_object = O;
    if (S._feedback())
        ((CSoundRender_Emitter*)S._feedback())->rewind();
    else
        i_play(S, flags, delay);

    choose_space(S, O, flags); // net200, net202

    S._feedback()->set_ignore_time_factor(flags & sm_IgnoreTimeFactor);
}

void CSoundRender_Scene::play_no_feedback(
    ref_sound& S, IGameObject* O, u32 flags, float delay, Fvector* pos, float* vol, float* freq, Fvector2* range)
{
    if (async_defer(this, S, CSoundRender_Core::PendingKind::no_feedback, flags, delay, pos, vol, freq)) // net930
        return;
    if (!census_play(S, true)) // net195, net220
        return;
    const ref_sound orig = S;
    S._set(xr_new<CSound>(orig->handle));
    S->g_type = orig->g_type;
    S->g_object = O;
    S->dwBytesTotal = orig->dwBytesTotal;
    S->fTimeTotal = orig->fTimeTotal;
    S->fn_attached[0] = orig->fn_attached[0];
    S->fn_attached[1] = orig->fn_attached[1];

    i_play(S, flags, delay);

    choose_space(S, O, flags); // net200, net202

    if (pos)
        S._feedback()->set_position(*pos);
    if (freq)
        S._feedback()->set_frequency(*freq);
    if (range)
        S._feedback()->set_range((*range)[0], (*range)[1]);
    if (vol)
        S._feedback()->set_volume(*vol);
    S = orig;
}

void CSoundRender_Scene::play_at_pos(ref_sound& S, IGameObject* O, const Fvector& pos, u32 flags, float delay)
{
    if (async_defer(this, S, CSoundRender_Core::PendingKind::at_pos, flags, delay, &pos, nullptr, nullptr)) // net930
        return;
    if (!census_play(S)) // net195
        return;
    S->g_object = O;
    if (S._feedback())
        ((CSoundRender_Emitter*)S._feedback())->rewind();
    else
        i_play(S, flags, delay);

    choose_space(S, O, flags); // net200, net202: до позиции - сведённому в моно она нужна
    S._feedback()->set_position(pos);

    S._feedback()->set_ignore_time_factor(flags & sm_IgnoreTimeFactor);
}

CSoundRender_Emitter* CSoundRender_Scene::i_play(ref_sound& S, u32 flags, float delay)
{
    VERIFY(!S->feedback);
    CSoundRender_Emitter* E = s_emitters.emplace_back(xr_new<CSoundRender_Emitter>(this));
    S->feedback = E;
    E->start(S, flags, delay);
    return E;
}

void CSoundRender_Scene::update()
{
    ZoneScoped;

    s_events_prev_count = s_events.size();

    for (auto& [sound, range] : s_events)
        sound_event_handler(sound, range);

    s_events.clear();
}

void CSoundRender_Scene::object_relcase(IGameObject* obj)
{
    ZoneScoped;

    if (obj)
    {
        for (const auto& emit : s_emitters)
        {
            if (emit)
                if (emit->owner_data)
                    if (obj == emit->owner_data->g_object)
                        emit->owner_data->g_object = 0;
        }
    }
}

bool CSoundRender_Scene::probe(const Fvector& P, float* distance, bool* outward)
{
    ZoneScoped;

    if (!geom_MODEL)
        return false;
    const auto dirs = sound_probe::directions();
    const Fvector up = { 0.f, 1.f, 0.f };
    for (unsigned i = 0; i < sound_probe::ray_count; ++i)
    {
        const Fvector dir = { dirs[i].x, dirs[i].y, dirs[i].z };
        if (!nearest_solid(P, dir, sound_probe::max_range, distance[i])) // net394: без кустов и сеток
            distance[i] = sound_probe::max_range;
        if (!outward)
            continue;
        // net222: навес, мост, выбитые окна - луч упёрся во что-то снаружи.
        // Лучи вверх (60° и выше) - это крыша, их не проверяем.
        bool out = distance[i] >= sound_probe::max_range;
        if (!out && dirs[i].y < 0.8f && distance[i] > 6.f)
        {
            Fvector q;
            q.mad(P, dir, distance[i] - 0.3f);
            float above;
            out = !nearest_solid(q, up, 30.f, above);
        }
        outward[i] = out;
    }
    return true;
}

bool CSoundRender_Scene::ray(const Fvector& P, const Fvector& dir, float range, float& distance)
{
    if (!geom_MODEL)
        return false;
    return nearest_solid(P, dir, range, distance); // net394: эхо от кустов и сеток не отражается
}

// net631: луч загораживания с неверными данными (NaN в позиции звука/слушателя, нулевая или огромная длина) обходит
// всё дерево уровня - кадр звука стоял 15-40 с (лог 06.10 21:21: get_occlusion -> ray_query -> _prim). Такой луч не
// пускаем (загораживания нет), в лог - один раз, с позициями
static bool occ_ray_ok(const Fvector& from, const Fvector& to, const Fvector& dir, float range)
{
    if (_valid(dir) && _valid(from) && _valid(to) && range > 1e-3f && range < 3000.f)
        return true;
    static bool logged = false;
    if (!logged)
    {
        logged = true;
        Msg("! sound: occlusion ray skipped - from [%f %f %f] to [%f %f %f] range %f", from.x, from.y, from.z, to.x,
            to.y, to.z, range);
    }
    return false;
}

float CSoundRender_Scene::get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt, float dispersion)
{
    ZoneScoped;

    float occ_value = 1.f;

    if (nullptr != geom_SOM)
    {
        // Calculate RAY params
        Fvector pos, dir;
        pos.random_dir();
        pos.mul(dispersion);
        pos.add(snd_pt);
        dir.sub(pos, hear_pt);
        const float range = dir.magnitude();
        if (!occ_ray_ok(hear_pt, pos, dir, range)) // net631
            return occ_value;
        dir.div(range);

        geom_DB.ray_query(CDB::OPT_CULL, geom_SOM, hear_pt, dir, range);
        const auto r_cnt = geom_DB.r_count();
        CDB::RESULT* begin = geom_DB.r_begin();
        if (0 != r_cnt)
        {
            for (size_t k = 0; k < r_cnt; k++)
            {
                CDB::RESULT* R = begin + k;
                occ_value *= *reinterpret_cast<float*>(&R->dummy);
            }
        }
    }
    return occ_value;
}

float CSoundRender_Scene::get_occlusion(const Fvector& P, float R, Fvector* occ)
{
    ZoneScoped;

    float occ_value = 1.f;

    // Calculate RAY params
    const Fvector base = SoundRender->listener_position();
    Fvector pos, dir;
    pos.random_dir();
    pos.mul(R);
    pos.add(P);
    dir.sub(pos, base);
    const float range = dir.magnitude();
    if (!occ_ray_ok(base, pos, dir, range)) // net631
        return occ_value;
    dir.div(range);

    if (nullptr != geom_MODEL)
    {
        bool bNeedFullTest = true;
        // 1. Check cached polygon
        float u, v, test_range;
        if (CDB::TestRayTri(base, dir, occ, u, v, test_range, true))
            if (test_range > 0 && test_range < range)
            {
                occ_value = psSoundOcclusionScale;
                bNeedFullTest = false;
            }
        // 2. Polygon doesn't picked up - real database query
        if (bNeedFullTest)
        {
            CTimer slow_t; // net631: долгий луч - в лог (до 5 раз) с позициями
            slow_t.Start();
            geom_DB.ray_query(CDB::OPT_ONLYNEAREST, geom_MODEL, base, dir, range);
            if (const float ms = slow_t.GetElapsed_sec() * 1000.f; ms > 20.f)
            {
                static int slow_logged = 0;
                if (slow_logged++ < 5)
                    Msg("! sound: occlusion ray %.0f ms - listener [%.1f %.1f %.1f] sound [%.1f %.1f %.1f] range %.1f, "
                        "tris %d", ms, base.x, base.y, base.z, P.x, P.y, P.z, range, int(geom_MODEL->get_tris_count()));
            }
            if (0 != geom_DB.r_count())
            {
                // cache polygon
                const CDB::RESULT* R2 = geom_DB.r_begin();
                const CDB::TRI& T = geom_MODEL->get_tris()[R2->id];
                const Fvector* V = geom_MODEL->get_verts();
                occ[0].set(V[T.verts[0]]);
                occ[1].set(V[T.verts[1]]);
                occ[2].set(V[T.verts[2]]);
                occ_value = psSoundOcclusionScale;
            }
        }
    }
    if (nullptr != geom_SOM)
    {
        geom_DB.ray_query(CDB::OPT_CULL, geom_SOM, base, dir, range);
        const auto r_cnt = geom_DB.r_count();
        CDB::RESULT* begin = geom_DB.r_begin();
        if (0 != r_cnt)
        {
            for (size_t k = 0; k < r_cnt; k++)
            {
                CDB::RESULT* R2 = begin + k;
                occ_value *= *reinterpret_cast<float*>(&R2->dummy);
            }
        }
    }
    return occ_value;
}

void CSoundRender_Scene::set_user_env(CSound_environment* E)
{
    if (0 == E && !bUserEnvironment)
        return;

    if (E)
    {
        s_user_environment = *((CSoundRender_Environment*)E);
        bUserEnvironment = true;
    }
    else
    {
        bUserEnvironment = false;
    }
    SoundRender->env_apply();
}

CSound_environment* CSoundRender_Scene::get_environment(const Fvector& P)
{
    static CSoundRender_Environment identity;

    if (bUserEnvironment)
    {
        return &s_user_environment;
    }
    if (geom_ENV)
    {
        constexpr Fvector dir = { 0, -1, 0 };
        geom_DB.ray_query(CDB::OPT_ONLYNEAREST, geom_ENV, P, dir, 1000.f);
        if (geom_DB.r_count())
        {
            const auto envLib = SoundRender->Parent.get_env_library();

            const CDB::RESULT* r = geom_DB.r_begin();
            const CDB::TRI* T = geom_ENV->get_tris() + r->id;
            const Fvector* V = geom_ENV->get_verts();
            Fvector tri_norm;
            tri_norm.mknormal(V[T->verts[0]], V[T->verts[1]], V[T->verts[2]]);
            const float dot = dir.dotproduct(tri_norm);
            if (dot < 0)
            {
                const u16 id_front = (u16)((T->dummy & 0x0000ffff) >> 0); //	front face
                return envLib->Get(id_front);
            }
            const u16 id_back = (u16)((T->dummy & 0xffff0000) >> 16); //	back face
            return envLib->Get(id_back);
        }
        identity.set_identity();
        return &identity;
    }
    identity.set_identity();
    return &identity;
}

void CSoundRender_Scene::set_environment_size(CSound_environment* src_env, CSound_environment** dst_env)
{
    // XXX: old SDK functionality
    /*if (bEAX)
    {
        CSoundRender_Environment* SE = static_cast<CSoundRender_Environment*>(src_env);
        CSoundRender_Environment* DE = static_cast<CSoundRender_Environment*>(*dst_env);
#if defined(XR_PLATFORM_WINDOWS)
        // set environment
        i_eax_set(&DSPROPSETID_EAX_ListenerProperties,
            DSPROPERTY_EAXLISTENER_IMMEDIATE | DSPROPERTY_EAXLISTENER_ENVIRONMENTSIZE, &SE->EnvironmentSize,
            sizeof(SE->EnvironmentSize));
        i_eax_listener_set(SE);
        i_eax_commit_setting();
        i_eax_set(&DSPROPSETID_EAX_ListenerProperties,
            DSPROPERTY_EAXLISTENER_IMMEDIATE | DSPROPERTY_EAXLISTENER_ENVIRONMENTSIZE, &DE->EnvironmentSize,
            sizeof(DE->EnvironmentSize));
        i_eax_listener_get(DE);
#endif
    }*/
}


void CSoundRender_Scene::set_environment(u32 id, CSound_environment** dst_env)
{
    // XXX: old SDK functionality
    /*if (bEAX)
    {
        CSoundRender_Environment* DE = static_cast<CSoundRender_Environment*>(*dst_env);
#if defined(XR_PLATFORM_WINDOWS)
        // set environment
        i_eax_set(&DSPROPSETID_EAX_ListenerProperties,
            DSPROPERTY_EAXLISTENER_IMMEDIATE | DSPROPERTY_EAXLISTENER_ENVIRONMENTSIZE, &id, sizeof(id));
        i_eax_listener_get(DE);
#endif
    }*/
}
