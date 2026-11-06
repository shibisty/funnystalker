// net201 (S4): бэкенд miniaudio - см. SoundRender_CoreM.h
#include "stdafx.h"

#include "SoundRender_CoreM.h"
#include "SoundRender_TargetM.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Scene.h" // net210
#include "SoundRender_Layout.h" // net219
#include "SoundRender_Mixer.h"
#include "SoundRender_Miniaudio.h"
#include "SoundRender_Formats.h"

#include <cstring>

CSoundRender_CoreM::~CSoundRender_CoreM() { release_device(); }

// net626: список snd_device - устройства вывода miniaudio (было - перечисление OpenAL в CoreA). Пусто - только
// «устройство по умолчанию»; звук всё равно пробует открыться (bPresent).
void CSoundRender_CoreM::_initialize_devices_list()
{
    std::vector<std::string> names;
    const bool ok = sound_mixer::list_devices(names);
    auto& devices = Parent.GetDevicesList();
    for (auto& token : devices)
    {
        pstr tokenName = const_cast<pstr>(token.name);
        xr_free(tokenName);
    }
    devices.clear();
    devices.reserve(names.size() + 1);
    for (size_t i = 0; i < names.size(); ++i)
        devices.emplace_back(xr_strdup(names[i].c_str()), int(i));
    devices.emplace_back(nullptr, -1);
    Msg("* SOUND: miniaudio: %u output device(s)%s", u32(names.size()), ok ? "" : " (no audio system)");
    for (size_t i = 0; i < names.size(); ++i)
        Msg("  %u. %s", u32(i + 1), names[i].c_str());
    if (snd_device_id >= names.size())
        snd_device_id = 0;
    bPresent = true;
}

void CSoundRender_CoreM::_initialize()
{
    ZoneScoped;

    // Устройство - то, что выбрано в snd_device (имена - из перечисления
    // OpenAL; у OpenAL Soft это «OpenAL Soft on <имя системы>»). Не нашлось -
    // устройство по умолчанию.
    string512 wanted{};
    const auto& devices = Parent.GetDevicesList();
    if (snd_device_id < devices.size() && devices[snd_device_id].name)
    {
        pcstr name = devices[snd_device_id].name;
        constexpr pcstr soft_prefix = "OpenAL Soft on ";
        if (0 == strncmp(name, soft_prefix, xr_strlen(soft_prefix)))
            name += xr_strlen(soft_prefix);
        xr_strcpy(wanted, name);
    }

    const u32 voices = psSoundVoices > 0 ? u32(psSoundVoices) : 128;
    sound_mixer::Info info;
    pcstr error = nullptr;
    // net219: каналы выхода - snd_channels (0 - как у устройства).
    sound_mixer::on_audio_thread.store(+[] { // net758: поток вывода - в реестр потоков (отчёт о падении, сторож)
        Threading::RegisterCurrentThread(Threading::ThreadRole::sound, "audio-mixer");
    });
    m_mixer = sound_mixer::open(voices, wanted[0] ? wanted : nullptr, true, 0, info, error, u32(psSoundOutputChannels));
    if (!m_mixer)
    {
        Msg("! SOUND: miniaudio: %s", error ? error : "can't open the device");
        bPresent = false;
        return;
    }

    // Голос берёт и float, и s16 - формат источников как у OpenAL, чтобы
    // смена бэкенда не требовала их перечитывать.
    supports_float_pcm = psSoundFlags.test(ss_UseFloat32);
    channel_counts = 0;
    for (u32 n = 1; n <= sound_formats::max_channels; ++n)
        if (sound_formats::supported_channels(n))
            channel_counts |= 1u << n;

    for (u32 v = 0; v < voices; ++v)
        s_targets.emplace_back(xr_new<CSoundRender_TargetM>(m_mixer, v));

    inherited::_initialize();
    m_stats_timer.Start();

    Msg("* SOUND: miniaudio %s: %s [%s], %u Hz, %s (device %u ch, snd_channels %d), %u voices%s",
        sound_miniaudio::version(), info.device, info.backend, info.sample_rate, sound_layout::name(info.channels),
        info.device_channels, psSoundOutputChannels, voices,
        wanted[0] && !info.device_matched ? " (snd_device not found - default device)" : "");
}

void CSoundRender_CoreM::_clear()
{
    inherited::_clear();
    release_device();
}

void CSoundRender_CoreM::release_device()
{
    for (auto& T : s_targets)
    {
        T->_destroy();
        xr_delete(T);
    }
    s_targets.clear();
    sound_mixer::close(m_mixer); // останавливает устройство и дожидается колбэка
    m_mixer = nullptr;
    for (Bus& bus : m_buses) // net207
        bus = Bus{};
    m_echo_sent = false; // net210
    m_echo_time = -1.f;
    m_reverb_sent = false;
    m_air_sent = -1.f; // net367: новому микшеру - заново
}

void CSoundRender_CoreM::set_master_volume(float f)
{
    if (m_mixer)
        sound_mixer::set_master(m_mixer, f);
}

static_assert(sound_reverb_buses == sound_mixer::reverb_buses);

namespace
{
// net209: доля «снаружи» у среды probe: снаружи room rolloff = rolloff,
// внутри 0, на границе - смесь (net205).
float outdoor_of(const CSoundRender_Environment& e)
{
    if (psSoundRolloff <= 0.f)
        return 0.f;
    return std::clamp(e.RoomRolloffFactor / psSoundRolloff, 0.f, 1.f);
}

sound_reverb::Params to_reverb(const CSoundRender_Environment& e, float outdoor)
{
    // net211: снаружи хвост диффузный (листва, неровности): у open_space
    // диффузия 0.27, и сеть задержек звенела - «металличность» (прогон 26.09).
    const float o = std::clamp(outdoor, 0.f, 1.f);
    const float diffusion = e.EnvironmentDiffusion + (1.f - e.EnvironmentDiffusion) * o;
    // net368: снаружи - без «бочки». Сеть задержек реверба (линии 31-71 мс) с
    // хвостом open_space 2.5 с звучит как большой закрытый зал: под открытым
    // небом диффузного поля нет. Раскат дают далёкие стены и опушки (эхо
    // net210, оно же будит этот реверб), а хвост - короткое глухое рассеяние
    // листвой и землёй: затухание до outdoor_decay, ВЧ гаснут втрое быстрее,
    // уровень -4 дБ. Вместе с короче хвостом (энергия хвоста OpenAL Soft
    // по времени затухания: 2.5 с -1.4 дБ, 1.2 с -6.4) это ~-9 дБ - почти
    // снята поправка +10 пресетов снаружи (net204), подобранная до эха.
    constexpr float outdoor_decay = 1.2f;
    constexpr float outdoor_hf_ratio = 0.35f;
    constexpr float outdoor_level_mb = -400.f;
    const float decay = e.DecayTime + (std::min(e.DecayTime, outdoor_decay) - e.DecayTime) * o;
    const float hf_ratio = e.DecayHFRatio + (std::min(e.DecayHFRatio, outdoor_hf_ratio) - e.DecayHFRatio) * o;
    const float reverb_mb = e.Reverb + outdoor_level_mb * o;
    sound_reverb::Params p = sound_reverb::from_eax(e.Room, e.RoomHF, decay, hf_ratio, e.Reflections,
        e.ReflectionsDelay, reverb_mb, e.ReverbDelay, e.EnvironmentSize, diffusion, e.RoomRolloffFactor);
    p.outdoor = outdoor;
    return p;
}
} // namespace

// net207: грубый класс среды - одинаковые классы делят шину: затухание
// через 30 %, уровень (Room + Reverb) через 4 дБ, снаружи или внутри.
CSoundRender_CoreM::EnvKey CSoundRender_CoreM::make_key(const CSoundRender_Environment& e)
{
    EnvKey k;
    k.decay = s16(std::lround(std::log(std::max(e.DecayTime, 0.1f)) / std::log(1.3f)));
    k.level = s16(std::lround((e.Room + e.Reverb) / 400.f));
    k.outside = e.RoomRolloffFactor > 0.01f;
    return k;
}

u8 CSoundRender_CoreM::acquire_bus(const EnvKey& key, const CSoundRender_Environment& env, float now)
{
    for (u8 b = 1; b < sound_mixer::reverb_buses; ++b)
        if (m_buses[b].used && m_buses[b].key == key)
        {
            m_buses[b].last_used = now;
            ++m_buses[b].voices;
            return b;
        }
    for (u8 b = 1; b < sound_mixer::reverb_buses; ++b)
        if (!m_buses[b].used)
        {
            Bus& bus = m_buses[b];
            bus.used = true;
            bus.key = key;
            bus.env = env;
            bus.outdoor = outdoor_of(env);
            // Источник в другом помещении: его реверб доходит до слушателя,
            // затухая с расстоянием как прямой звук (room rolloff = rolloff).
            bus.env.RoomRolloffFactor = psSoundRolloff;
            sound_env_add_gain(bus.env, psSoundEnvGain);
            bus.last_used = now;
            bus.voices = 1;
            sound_mixer::set_reverb(m_mixer, b, to_reverb(bus.env, bus.outdoor));
            return b;
        }
    return 0; // шины кончились - среда слушателя
}

// net207: среда каждого звучащего 3D-источника - probe в его точке (кэш,
// не больше 4 новых probe за кадр); другая, чем у слушателя, - своя шина.
// Без среды в точке (probe не удался) - среда слушателя. Ближе 4 м к
// слушателю и тот же класс «снаружи/внутри» - среда слушателя: рядом это
// одна комната. net210: снаружи и внутри - разные среды и вплотную
// (прогон 26.09: из контейнера стреляю в предмет у двери - попадание
// звучало контейнером). Шина сменилась - голосу сразу, а не следующим
// кадром: у короткого звука (попадание) первые 16 мс - это весь удар.
void CSoundRender_CoreM::assign_buses()
{
    const float now = fTimerPersistent_Value;
    for (Bus& bus : m_buses)
        bus.voices = 0;
    const bool reverb = psSoundFlags.test(ss_EFX);
    const EnvKey listener_key = make_key(listener_environment_target());
    u32 budget = 4;
    u32 occluded = 0;
    for (CSoundRender_Target* T : s_targets)
    {
        CSoundRender_Emitter* E = T->get_emitter();
        if (!E)
            continue;
        u8 bus = 0;
        CSoundRender_Environment env;
        if (reverb && !E->b2D && source_environment(E->p_source.position, env, budget) && env.Room > -9000.f)
        {
            const EnvKey key = make_key(env);
            const bool close_by = // не near: макрос windef.h
                E->p_source.position.distance_to_sqr(listener_position()) <= 16.f;
            if (!(key == listener_key) && !(close_by && key.outside == listener_key.outside))
                bus = acquire_bus(key, env, now);
        }
        if (E->reverb_bus != bus)
        {
            E->reverb_bus = bus;
            T->fill_parameters(); // net210: шину - голосу сейчас
        }
        if (!E->b2D && E->occluder_volume < 0.99f)
            ++occluded; // net209: для -snd_diag
    }
    m_occluded_max = std::max(m_occluded_max, occluded);
    for (u8 b = 1; b < sound_mixer::reverb_buses; ++b)
    {
        Bus& bus = m_buses[b];
        if (bus.used && !bus.voices && now - bus.last_used > 4.f)
        {
            bus.used = false;
            sound_mixer::set_reverb(m_mixer, b, sound_reverb::Params{}); // gain 0 - шина молчит
        }
    }
}

void CSoundRender_CoreM::update_listener(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R, float dt)
{
    inherited::update_listener(P, D, N, R, dt);
    if (!m_mixer)
        return;

    const auto listener = Listener.ToRHS(); // оси OpenAL, как у CoreA
    sound_mixer::ListenerParams params;
    params.position[0] = listener.position.x;
    params.position[1] = listener.position.y;
    params.position[2] = listener.position.z;
    params.forward[0] = listener.orientation[0].x;
    params.forward[1] = listener.orientation[0].y;
    params.forward[2] = listener.orientation[0].z;
    params.up[0] = listener.orientation[1].x;
    params.up[1] = listener.orientation[1].y;
    params.up[2] = listener.orientation[1].z;
    sound_mixer::set_listener(m_mixer, params);

    // net204 (S5): реверб среды слушателя - те же поля EAX, что у OpenAL
    // (e_listener: level.snd_env, скрипт или probe, с snd_env_gain).
    sound_reverb::Params reverb{};
    if (psSoundFlags.test(ss_EFX))
        reverb = to_reverb(e_listener, outdoor_of(e_listener));
    else
        reverb.outdoor = outdoor_of(e_listener); // net218: и без реверба - для дозы оглушения
    if (!m_reverb_sent || std::memcmp(&reverb, &m_reverb, sizeof(reverb)) != 0) // колбэк пересчитывает коэффициенты
    {
        m_reverb = reverb;
        m_reverb_sent = true;
        sound_mixer::set_reverb(m_mixer, reverb);
    }
    update_echo_field(P);
    // net211; net221: защита слуха от снаряжения снижает дозу.
    sound_mixer::set_deafness(m_mixer, psSoundDeafness * (1.f - m_hearing_protection));
}

float CSoundRender_CoreM::listener_deafness() { return m_mixer ? sound_mixer::deafness(m_mixer) : 0.f; }

// net210 (S6): стены вокруг слушателя для эха громких звуков - 16 лучей до
// 400 м по CFORM, когда слушатель снаружи: раз в 2 с или при сдвиге на 5 м.
// Внутри эха нет (amount 0): там отражения - это реверб помещения.
void CSoundRender_CoreM::update_echo_field(const Fvector& P)
{
    const float now = fTimerPersistent_Value;
    const float outdoor = psSoundFlags.test(ss_EFX) && psSoundEchoGain > -39.9f ? outdoor_of(e_listener) : 0.f;
    const float gain = std::pow(10.f, psSoundEchoGain / 20.f);
    auto* scene = static_cast<CSoundRender_Scene*>(DefaultSoundScene);

    const bool moved = m_echo_time < 0.f || m_echo_position.distance_to_sqr(P) > 25.f || now - m_echo_time > 2.f;
    if (outdoor > 0.01f && scene && moved)
    {
        m_echo_time = now;
        m_echo_position = P;
        const auto dirs = sound_echo::ray_directions();
        m_echo.origin[0] = P.x;
        m_echo.origin[1] = P.y;
        m_echo.origin[2] = -P.z; // оси микшера (как ToRHS)
        m_echo_hits = 0;
        m_echo_nearest = 0.f;
        for (unsigned i = 0; i < sound_echo::directions; ++i)
        {
            const Fvector dir = { dirs[i].x, dirs[i].y, dirs[i].z };
            float d = 0.f;
            if (!scene->ray(P, dir, sound_echo::max_range, d) || d < sound_echo::min_range)
                d = 0.f;
            m_echo.distance[i] = d;
            m_echo.point[i][0] = P.x + dir.x * d;
            m_echo.point[i][1] = P.y + dir.y * d;
            m_echo.point[i][2] = -(P.z + dir.z * d);
            if (d > 0.f)
            {
                ++m_echo_hits;
                m_echo_nearest = m_echo_nearest > 0.f ? std::min(m_echo_nearest, d) : d;
            }
        }
        m_echo_sent = false;
    }
    if (!m_echo_sent || std::fabs(m_echo.amount - outdoor) > 0.02f || m_echo.gain != gain)
    {
        m_echo.amount = outdoor;
        m_echo.gain = gain;
        m_echo_sent = true;
        sound_mixer::set_echo(m_mixer, m_echo);
    }
}

void CSoundRender_CoreM::update(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R)
{
    inherited::update(P, D, N, R);
    if (m_mixer)
    {
        assign_buses(); // net207: до render - голоса возьмут шину в fill_parameters
        // net367: поглощение воздухом - условия у слушателя (у источников те же,
        // пока мира нет; различие по точкам - когда условия придут из xrWorld).
        const float air = std::max(psSoundAirAbsorption, 0.f) * sound_air::distance_scale(air_conditions(P));
        if (std::fabs(air - m_air_sent) > 1e-3f)
        {
            m_air_sent = air;
            sound_mixer::set_air(m_mixer, air);
        }
        m_wind = wind_at(P); // net375
    }

    // -snd_diag: раз в 5 с - нагрузка потока звука и недогрузки колец.
    if (!m_mixer || !sound_census_enabled() || m_stats_timer.GetElapsed_sec() < 5.f)
        return;
    m_stats_timer.Start();
    sound_mixer::Stats s;
    sound_mixer::take_stats(m_mixer, s);
    string256 buses = "";
    for (u8 b = 1; b < sound_mixer::reverb_buses; ++b)
    {
        const Bus& bus = m_buses[b];
        if (!bus.used)
            continue;
        string64 one;
        xr_sprintf(one, " %u:decay=%.2f,room=%.0f,out=%.2f,voices=%u", u32(b), bus.env.DecayTime,
            bus.env.Room + bus.env.Reverb, bus.outdoor, bus.voices);
        xr_strcat(buses, one);
    }
    DiagMsg("~ snd.mix: callbacks=%llu frames=%llu underrun_frames=%llu busy_avg=%.3f busy_max=%.3f ms playing_max=%u "
        "occluded_max=%u listener_out=%.2f echo=%u/%u nearest=%.0fm deaf_max=%.2f dose_max=%.1f buses_max=%u%s",
        (unsigned long long)s.callbacks, (unsigned long long)s.frames, (unsigned long long)s.underrun_frames,
        s.callbacks ? double(s.busy_us) / double(s.callbacks) / 1000.0 : 0.0, double(s.busy_us_max) / 1000.0,
        s.playing_max, m_occluded_max, outdoor_of(e_listener), m_echo.amount > 0.01f ? m_echo_hits : 0u,
        sound_echo::directions, m_echo_nearest, s.deaf_max, s.dose_max, s.buses_max, buses);
    m_occluded_max = 0;
}
