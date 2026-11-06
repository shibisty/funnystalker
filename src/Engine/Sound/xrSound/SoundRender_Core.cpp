#include "stdafx.h"

#include "Core/xrCore/xrAPI.h"
#include "Core/xrCore/common/LevelStructure.hpp"
#include "SoundRender_Core.h"
#include "SoundRender_Source.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Target.h" // net201
#include "Engine/xrEngine/api/sound/SoundProbe.h"  // net203
#include "SoundRender_Reverb.h" // net206: энергия хвоста по замеру OpenAL Soft

// XXX: old SDK functionality
//#if defined(XR_PLATFORM_WINDOWS)
//#define OPENAL
//#include <eax/eax.h>
//#endif

XRSOUND_API Flags32 psSoundFlags =
{
    ss_EFX | ss_UseFloat32
};

XRSOUND_API int psSoundVoices = 0; // net198: 0 - авто
XRSOUND_API int psSoundEnvProbe = 1; // net203
XRSOUND_API float psSoundEnvGain = 0.f; // net203b, дБ
XRSOUND_API float psSoundEchoGain = 0.f; // net210, дБ
XRSOUND_API float psSoundDeafness = 1.f; // net211
XRSOUND_API int psSoundPropagation = 1;  // net211
XRSOUND_API float psSoundAirAbsorption = 1.f; // net367

static SoundAirProvider s_air_provider{}; // net370
static SoundWindProvider s_wind_provider{}; // net375
XRSOUND_API float psSoundWindShadow = 1.f; // net375

void sound_set_air_provider(SoundAirProvider provider) { s_air_provider = provider; }
void sound_set_wind_provider(SoundWindProvider provider) { s_wind_provider = provider; }

Fvector CSoundRender_Core::wind_at(const Fvector& P) const
{
    Fvector w{};
    if (s_wind_provider)
        s_wind_provider(P, w);
    return w;
}

sound_air::Conditions CSoundRender_Core::air_conditions(const Fvector& P) const
{
    sound_air::Conditions c;
    if (s_air_provider)
        s_air_provider(P, c.temperature_c, c.humidity);
    return c;
}
XRSOUND_API int psSoundOutputChannels = 0; // net219

static xr_string s_env_force; // net203b: snd_env_force

bool sound_env_force(pcstr name)
{
    if (!name || !name[0] || 0 == xr_stricmp(name, "off"))
    {
        s_env_force.clear();
        Msg("* SOUND: snd_env_force off");
        return true;
    }
    SoundEnvironment_LIB* library = SoundRender ? SoundRender->Parent.get_env_library() : nullptr;
    if (library && library->Get(name))
    {
        s_env_force = name;
        Msg("* SOUND: snd_env_force %s", name);
        return true;
    }
    string1024 names = "";
    if (library)
        for (const CSoundRender_Environment* e : library->Library())
        {
            xr_strcat(names, " ");
            xr_strcat(names, e->name.c_str());
        }
    Msg("~ SOUND: no environment [%s]; available:%s, off", name, names);
    return false;
}
XRSOUND_API u32 psSoundBackend = snd_backend_miniaudio; // net198; net223: по умолчанию miniaudio
XRSOUND_API float psSoundOcclusionScale = 0.5f;
XRSOUND_API float psSoundTimeFactor = 1.0f;
XRSOUND_API float psSoundCull = 0.01f;
XRSOUND_API float psSoundRolloff = 0.75f;
XRSOUND_API float psSoundVEffects = 1.0f;
XRSOUND_API float psSoundVFactor = 1.0f;

XRSOUND_API float psSoundVMusic = 1.f;

CSoundRender_Core* SoundRender = nullptr;

CSoundRender_Core::CSoundRender_Core(CSoundManager& p)
    : Parent(p)
{
    bPresent = false;
    s_emitters_u = 0;
    e_current.set_identity();
    e_target.set_identity();
    e_listener.set_identity();
    bReady = false;
    isLocked = false;
    fTimer_Value = Timer.GetElapsed_sec();
    fTimer_Delta = 0.0f;
    fTimerPersistent_Value = TimerPersistent.GetElapsed_sec();
    fTimerPersistent_Delta = 0.0f;
}

void CSoundRender_Core::_initialize()
{
    Timer.Start();
    TimerPersistent.Start();

    bPresent = true;

    bReady = true;
}

void CSoundRender_Core::_clear()
{
    bReady = false;
    async_wait_all(true); // net930; net935 - ссылки отложенных play бросаем

    // remove sources
    for (auto& kv : s_sources)
    {
        xr_delete(kv.second);
    }
    s_sources.clear();
}

ISoundScene* CSoundRender_Core::create_scene()
{
    return m_scenes.emplace_back(xr_new<CSoundRender_Scene>());
}

void CSoundRender_Core::destroy_scene(ISoundScene*& sound_scene)
{
    async_drop_scene(sound_scene); // net935
    m_scenes.erase(std::remove(m_scenes.begin(), m_scenes.end(), sound_scene), m_scenes.end());
    xr_delete(sound_scene);
}

void CSoundRender_Core::stop_emitters()
{
    for (const auto& scene : m_scenes)
        scene->stop_emitters();
}

int CSoundRender_Core::pause_emitters(bool pauseState)
{
    int cnt = 0;
    for (const auto& scene : m_scenes)
        cnt += scene->pause_emitters(pauseState);
    return cnt;
}

void CSoundRender_Core::_restart()
{
    env_apply();
}

// net201: голоса - прочь, эмиттеры симулируются (время идёт, событие для ИИ
// тоже); голос у нового бэкенда они получат сами, с позиции по времени.
void CSoundRender_Core::release_voices()
{
    for (CSoundRender_Target* T : s_targets)
        if (CSoundRender_Emitter* E = T->get_emitter())
            E->detach_target();
}

// net201: всё, что не зависит от устройства, переходит новому бэкенду.
void CSoundRender_Core::adopt(CSoundRender_Core& old)
{
    old.async_wait_all(); // net930: фон пишет в источники прежнего бэкенда
    m_scenes = std::move(old.m_scenes);
    old.m_scenes.clear();
    {
        ScopeLock theirs(&old.s_sources_lock);
        ScopeLock ours(&s_sources_lock);
        s_sources = std::move(old.s_sources);
        old.s_sources.clear();
    }
    s_emitters_u = old.s_emitters_u;
    Timer = old.Timer;
    TimerPersistent = old.TimerPersistent;
    fTimer_Value = old.fTimer_Value;
    fTimer_Delta = old.fTimer_Delta;
    fTimerPersistent_Value = old.fTimerPersistent_Value;
    fTimerPersistent_Delta = old.fTimerPersistent_Delta;
    Listener = old.Listener;
    e_current = old.e_current;
    e_target = old.e_target;
    e_listener = old.e_listener;
    bListenerMoved = true;
}

CSound* CSoundRender_Core::create(pcstr fName, esound_type sound_type, u32 game_type)
{
    SoundCensus& census = sound_census(); // net195
    ++census.create;
    if (!bPresent)
    {
        ++census.create_no_device;
        return nullptr;
    }

    string_path fn;
    xr_strcpy(fn, fName);
    if (strext(fn))
        *strext(fn) = 0;

    CSoundRender_Source* handle = i_create_source_async(fn); // net930: в кадре - заготовка, файл на фоне
    if (!handle)
    {
        ++census.create_no_source;
        return nullptr;
    }

    auto* snd = xr_new<CSound>(handle);

    snd->g_type = game_type;
    snd->s_type = sound_type;
    if (source_ready(handle))
    {
        if (game_type == sg_SourceType)
            snd->g_type = snd->handle->game_type();
        snd->dwBytesTotal = snd->handle->bytes_total();
        snd->fTimeTotal = snd->handle->length_sec();
    }
    else
    {
        ++census.async_created; // длина, байты и тип (sg_SourceType) - async_refresh при play
        snd->g_type = int(game_type);
    }

    return snd;
}

void CSoundRender_Core::prefetch(pcstr fName)
{
    if (!bPresent || !fName || !fName[0])
        return;

    string_path fn;
    xr_strcpy(fn, fName);
    if (strext(fn))
        *strext(fn) = 0;

    // The source stays owned by the cache; nothing to release here.
    i_create_source(fn);
}

void CSoundRender_Core::attach_tail(CSound& snd, pcstr fName)
{
    if (!bPresent)
        return;
    string_path fn;
    xr_strcpy(fn, fName);
    if (strext(fn))
        *strext(fn) = 0;
    if (!snd.fn_attached[0].empty() && !snd.fn_attached[1].empty())
    {
#ifndef MASTER_GOLD
        Msg("! 2 file already in queue [%s][%s]", snd.fn_attached[0].c_str(), snd.fn_attached[1].c_str());
#endif
        return;
    }

    const u32 idx = snd.fn_attached[0].empty() ? 0 : 1;

    snd.fn_attached[idx] = fn;

    CSoundRender_Source* s = i_create_source(fn);
    snd.dwBytesTotal += s->bytes_total();
    snd.fTimeTotal += s->length_sec();
    if (snd.feedback)
        ((CSoundRender_Emitter*)snd.feedback)->fTimeToStop += s->length_sec();

    i_destroy_source(s);
}

void CSoundRender_Core::destroy(CSound& S)
{
    if (auto* emitter = (CSoundRender_Emitter*)S.feedback)
    {
        emitter->stop(false);
        VERIFY(S.feedback == nullptr);
    }
    i_destroy_source((CSoundRender_Source*)S.handle);
    S.handle = nullptr;
}

void CSoundRender_Core::env_apply()
{
    /*
    // Force all sounds to change their environment
    // (set their positions to signal changes in environment)
    for (u32 it = 0; it < s_emitters.size(); it++)
    {
        CSoundRender_Emitter* pEmitter = s_emitters[it];
        const CSound_params* pParams = pEmitter->get_params();
        pEmitter->set_position(pParams->position);
    }
    */
    bListenerMoved = true;
}

void CSoundRender_Core::update_listener(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R, float dt)
{
    if (!Listener.position.similar(P))
    {
        Listener.position = P;
        bListenerMoved = true;
    }
    Listener.orientation[0] = D;
    Listener.orientation[1] = N;
    Listener.orientation[2] = R;

    if (!psSoundFlags.test(ss_EFX))
        return;

    // net203: среда считается и без EAX - её берёт и miniaudio.
    update_environment(P);

    if (!m_effects)
        return;
    m_effects->set_listener(e_listener); // net203b: с поправкой snd_env_gain
    m_effects->commit();
}

// Громче реверб среды на db дБ: Room (общий уровень) не выше 0 мБ, остаток -
// в уровни отражений и хвоста. identity (Room -10000) не трогается.
void sound_env_add_gain(CSoundRender_Environment& env, float db)
{
    if (db == 0.f || env.Room <= -9000.f)
        return;
    env.Room += db * 100.f;
    if (env.Room > 0.f)
    {
        env.Reflections += env.Room;
        env.Reverb += env.Room;
        env.Room = 0.f;
    }
    env.clamp();
}

namespace
{
void add_reverb_gain(CSoundRender_Environment& env, float db) { sound_env_add_gain(env, db); }

// net206: среда помещения из его акустики (SoundRender_Probe.h) в поля EAX.
// Уровни: хвост - так, чтобы энергия хвоста реверба (по замеру OpenAL Soft,
// sound_reverb::late_energy_db) была a.wet_db; отражения - a.early_db
// (у OpenAL Soft отражения при единичном уровне дают -1.96 дБ).
void room_from_acoustics(CSoundRender_Environment& env, const sound_probe::Acoustics& a,
    const CSoundRender_Environment& base)
{
    env = base; // имя, версия, поля, которых нет в акустике
    env.name = "probe_room";
    env.Room = 0.f;
    env.RoomHF = -200.f;
    env.RoomRolloffFactor = 0.f;
    env.DecayTime = a.decay;
    env.DecayHFRatio = a.hf_ratio;
    env.Reflections = std::clamp((a.early_db + 1.96f) * 100.f, -10000.f, 1000.f);
    env.ReflectionsDelay = a.reflections_delay;
    env.Reverb = std::clamp((a.wet_db - sound_reverb::late_energy_db(a.decay)) * 100.f, -10000.f, 2000.f);
    env.ReverbDelay = a.late_delay;
    env.EnvironmentSize = std::clamp(a.mean_free_path, 1.f, 100.f);
    env.EnvironmentDiffusion = 1.f;
    env.clamp();
}

// Смесь пресетов с весами (сумма весов - 1): поля EAX складываются линейно,
// как в CSoundRender_Environment::lerp.
void mix_environment(CSoundRender_Environment& out, const CSoundRender_Environment* const* presets, const float* w,
    unsigned count, unsigned dominant)
{
    out = *presets[dominant];
    out.Room = out.RoomHF = out.RoomRolloffFactor = out.DecayTime = out.DecayHFRatio = 0.f;
    out.Reflections = out.ReflectionsDelay = out.Reverb = out.ReverbDelay = 0.f;
    out.EnvironmentSize = out.EnvironmentDiffusion = out.AirAbsorptionHF = 0.f;
    for (unsigned i = 0; i < count; ++i)
    {
        const CSoundRender_Environment& p = *presets[i];
        const float k = w[i];
        out.Room += k * p.Room;
        out.RoomHF += k * p.RoomHF;
        out.RoomRolloffFactor += k * p.RoomRolloffFactor;
        out.DecayTime += k * p.DecayTime;
        out.DecayHFRatio += k * p.DecayHFRatio;
        out.Reflections += k * p.Reflections;
        out.ReflectionsDelay += k * p.ReflectionsDelay;
        out.Reverb += k * p.Reverb;
        out.ReverbDelay += k * p.ReverbDelay;
        out.EnvironmentSize += k * p.EnvironmentSize;
        out.EnvironmentDiffusion += k * p.EnvironmentDiffusion;
        out.AirAbsorptionHF += k * p.AirAbsorptionHF;
    }
    out.clamp();
}
} // namespace

// net207: среда в точке P по probe - для слушателя и для источников звука.
// Снаружи - пресеты open_space / yard (+10 дБ, net204), посыл затухает с
// расстоянием как прямой звук (net205); внутри - акустика ящика (net206).
bool CSoundRender_Core::environment_at(CSoundRender_Scene& scene, const Fvector& P, CSoundRender_Environment& out,
    ProbeReport* report)
{
    SoundEnvironment_LIB* library = Parent.get_env_library();
    const CSoundRender_Environment* presets[sound_probe::preset_count]{};
    if (!library)
        return false;
    for (unsigned i = 0; i < sound_probe::preset_count; ++i)
        if (!(presets[i] = library->Get(sound_probe::preset_names[i])))
            return false;

    float distance[sound_probe::ray_count];
    bool outward[sound_probe::ray_count];
    if (!scene.probe(P, distance, outward))
        return false;

    const sound_probe::Estimate estimate = sound_probe::estimate(distance, outward); // net222: с проёмами
    const sound_probe::Weights weights = sound_probe::classify(estimate);
    const float outside = sound_probe::outside(weights);

    CSoundRender_Environment street;
    if (outside > 0.001f)
    {
        sound_probe::Weights w{};
        w[sound_probe::open_space] = weights[sound_probe::open_space] / outside;
        w[sound_probe::yard] = weights[sound_probe::yard] / outside;
        mix_environment(street, presets, w.data(), sound_probe::preset_count,
            w[sound_probe::yard] > w[sound_probe::open_space] ? sound_probe::yard : sound_probe::open_space);
        add_reverb_gain(street, w[sound_probe::open_space] * sound_probe::preset_gain_db[sound_probe::open_space] +
            w[sound_probe::yard] * sound_probe::preset_gain_db[sound_probe::yard]);
        street.RoomRolloffFactor = psSoundRolloff;
    }
    sound_probe::Acoustics acoustics{};
    CSoundRender_Environment inside_env;
    if (outside < 0.999f)
    {
        acoustics = sound_probe::acoustics(estimate);
        room_from_acoustics(inside_env, acoustics, *presets[sound_probe::room]);
    }
    if (outside >= 0.999f)
        out = street;
    else if (outside <= 0.001f)
        out = inside_env;
    else
        out.lerp(street, inside_env, 1.f - outside);

    if (report)
    {
        report->estimate = estimate;
        report->weights = weights;
        report->acoustics = acoustics;
    }
    return true;
}

// net221: доля «снаружи» в точке - та же среда, что у источников (кэш 2 м).
float CSoundRender_Core::outdoor_at(const Fvector& P)
{
    CSoundRender_Environment env;
    u32 budget = 1;
    if (!source_environment(P, env, budget) || env.Room <= -9000.f || psSoundRolloff <= 0.f)
        return -1.f;
    return std::clamp(env.RoomRolloffFactor / psSoundRolloff, 0.f, 1.f);
}

// net207: среда источника звука - probe в его точке с кэшем по клеткам 2 м.
// Промахов кэша (новых probe) - не больше budget за кадр; нет в кэше и
// бюджета нет - false (источник пока звучит в среде слушателя).
bool CSoundRender_Core::source_environment(const Fvector& P, CSoundRender_Environment& out, u32& budget)
{
    auto* scene = static_cast<CSoundRender_Scene*>(DefaultSoundScene);
    if (!scene || scene->has_env_source() || !psSoundEnvProbe || !s_env_force.empty())
        return false;
    if (m_env_cache_generation != scene->geometry_generation() || m_env_cache.size() > 2048)
    {
        m_env_cache.clear();
        m_env_cache_generation = scene->geometry_generation();
    }
    const auto cell = [](float v) { return u64(u32(s32(std::floor(v * 0.5f)) + (1 << 20)) & 0x1fffff); };
    const u64 key = (cell(P.x) << 42) | (cell(P.y) << 21) | cell(P.z);
    if (const auto it = m_env_cache.find(key); it != m_env_cache.end())
    {
        out = it->second;
        return true;
    }
    if (!budget)
        return false;
    --budget;
    CSoundRender_Environment env;
    if (!environment_at(*scene, P, env, nullptr))
        env.set_identity();
    m_env_cache.emplace(key, env);
    out = env;
    return true;
}

// net203 (S5): среда слушателя. Порядок: скрипт (set_user_env) и
// level.snd_env - как было; нет их - probe по CFORM уровня (раз в 0.25 с при
// сдвиге больше 1 м, иначе раз в секунду); нет и probe - без реверба.
// Переход к новой среде - плавный (e_current -> e_target за ~1 с).
void CSoundRender_Core::update_environment(const Fvector& P)
{
    auto* scene = static_cast<CSoundRender_Scene*>(DefaultSoundScene);
    if (!scene)
        return;

    const float now = fTimerPersistent_Value;
    pcstr source = "none";
    sound_probe::Estimate estimate{};
    sound_probe::Weights weights{};
    bool probed = false;

    SoundEnvironment_LIB* forced_library = s_env_force.empty() ? nullptr : Parent.get_env_library();
    const CSoundRender_Environment* forced = forced_library ? forced_library->Get(s_env_force.c_str()) : nullptr;
    if (forced)
    {
        source = "force";
        e_target = *forced;
        bListenerMoved = false;
    }
    else if (scene->has_env_source())
    {
        source = "snd_env";
        if (bListenerMoved)
        {
            bListenerMoved = false;
            e_target = *static_cast<CSoundRender_Environment*>(scene->get_environment(P));
        }
    }
    else if (psSoundEnvProbe && has_voices())
    {
        source = "probe";
        // net211: чаще - вошёл в дверь, и среда уже другая (0.1 с при сдвиге на 0.5 м).
        const bool moved = m_probe_position.distance_to_sqr(P) > 0.25f;
        if ((moved && now - m_probe_time > 0.1f) || now - m_probe_time > 1.f || m_probe_time < 0.f)
        {
            ProbeReport report;
            if (environment_at(*scene, P, e_target, &report))
            {
                estimate = report.estimate;
                weights = report.weights;
                m_acoustics = report.acoustics;
                probed = true;
            }
            else
            {
                source = "none";
                e_target.set_identity();
            }
            m_probe_time = now;
            m_probe_position = P;
        }
        bListenerMoved = false;
    }
    else if (bListenerMoved)
    {
        bListenerMoved = false;
        e_target = *static_cast<CSoundRender_Environment*>(scene->get_environment(P)); // без реверба
    }

    // net211: стены не вырастают вокруг постепенно (прогон 26.09): переход
    // снаружи <-> внутри - сразу, прочее - за ~0.1 с (было ~1 с).
    const float outside_now = psSoundRolloff > 0.f ? e_current.RoomRolloffFactor / psSoundRolloff : 0.f;
    const float outside_next = psSoundRolloff > 0.f ? e_target.RoomRolloffFactor / psSoundRolloff : 0.f;
    const float blend = std::fabs(outside_next - outside_now) > 0.5f ? 1.f : std::min(1.f, fTimer_Delta * 10.f);
    e_current.lerp(e_current, e_target, blend);
    e_listener = e_current;
    add_reverb_gain(e_listener, psSoundEnvGain); // net203b: snd_env_gain

    // -snd_diag: раз в 5 с - откуда среда и что намерил probe.
    if (!sound_census_enabled() || now - m_env_report_time < 5.f || (!probed && std::strcmp(source, "probe") == 0))
        return;
    m_env_report_time = now;
    string512 mix = "";
    if (probed)
    {
        for (const unsigned i : { unsigned(sound_probe::open_space), unsigned(sound_probe::yard) })
        {
            if (weights[i] < 0.01f)
                continue;
            string64 one;
            xr_sprintf(one, " %s=%.2f", sound_probe::preset_names[i], weights[i]);
            xr_strcat(mix, one);
        }
        const float outside = sound_probe::outside(weights);
        string128 room = "";
        if (outside < 0.999f) // net206: помещение по размерам
            xr_sprintf(room, " | box %.1fx%.1fx%.1f a=%.2f mfp=%.1f decay=%.2f refl=%.0fms wet=%.1f early=%.1f dB",
                m_acoustics.width, m_acoustics.length, m_acoustics.height, m_acoustics.absorption,
                m_acoustics.mean_free_path, m_acoustics.decay, m_acoustics.reflections_delay * 1000.f,
                m_acoustics.wet_db, m_acoustics.early_db);
        DiagMsg("~ snd.env: probe roof=%.2f walls=%.2f open=%.2f/%.2f size=%.1f width=%.1f elong=%.1f ceil=%.1f -> "
            "outside=%.2f (%s)%s | room=%.0f decay=%.2f",
            estimate.roof, estimate.walls, estimate.open_sides, estimate.open_all, estimate.size, estimate.width,
            estimate.elongation, estimate.ceiling, outside, mix, room, e_target.Room, e_target.DecayTime);
    }
    else
        DiagMsg("~ snd.env: %s%s%s | room=%.0f decay=%.2f", source, forced ? " " : "", forced ? s_env_force.c_str() : "",
            e_target.Room, e_target.DecayTime);
}

void CSoundRender_Core::refresh_sources()
{
    stop_emitters();
    async_wait_all(); // net930

    for (const auto& kv : s_sources)
    {
        CSoundRender_Source* s = kv.second;
        s->unload();
        s->load(s->file_name());
    }
}

// net1175 (F3b): ISoundManager для движка (он не линкует xrSound)
void CSoundRender_Core::set_time_factor(float factor) { psSoundTimeFactor = factor; }
void CSoundRender_Core::set_default_scene(ISoundScene* scene) { DefaultSoundScene = scene; }
void CSoundRender_Core::set_air_provider(SoundAirProvider provider) { sound_set_air_provider(provider); }
void CSoundRender_Core::set_wind_provider(SoundWindProvider provider) { sound_set_wind_provider(provider); }
bool CSoundRender_Core::env_force(pcstr name) { return sound_env_force(name); }
bool CSoundRender_Core::census_enabled() { return sound_census_enabled(); }
const SoundCensus* CSoundRender_Core::census() { return &sound_census(); }
