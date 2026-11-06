#include "stdafx.h"
#include "World.h"

#include "Engine/xrEngine/Environment.h"
#include "Engine/xrEngine/IGame_Level.h"
#include "Engine/xrEngine/IGame_Persistent.h"
#include "Engine/xrEngine/api/sound/Sound.h"
#include "Engine/xrEngine/api/sound/SoundProbe.h" // net371: та же проба, что у звука (без движка)

// net370 (W1): см. World.h и doc/world_plan.md.
namespace world
{
namespace
{
// Звук берёт у мира условия воздуха (поглощение воздухом, net367).
void sound_air(const Fvector& P, float& temperature_c, float& humidity)
{
    const Conditions c = instance().conditions_at(P);
    temperature_c = c.temperature_c;
    humidity = c.humidity;
}

// net375: и ветер у слушателя - «тень» ветра (в помещении ветра нет - и тени нет).
void sound_wind(const Fvector& P, Fvector& wind) { wind = instance().conditions_at(P).wind; }

bool diag_enabled()
{
    static const bool enabled = XR_DIAG && strstr(Core.Params, "-world_diag") != nullptr; // net750
    return enabled;
}
} // namespace

World& instance()
{
    static World world;
    return world;
}

void World::load_climate()
{
    m_climate_loaded = true;
    if (!pSettingsOpenXRay)
        return;
    const auto read = [](pcstr key, float& value) {
        value = pSettingsOpenXRay->read_if_exists<float>("world", key, value);
    };
    read("temperature_day", m_climate.temperature_day);
    read("temperature_night", m_climate.temperature_night);
    read("rain_cooling", m_climate.rain_cooling);
    read("humidity_day", m_climate.humidity_day);
    read("humidity_night", m_climate.humidity_night);
    read("humidity_rain", m_climate.humidity_rain);
    read("wind_clear", m_climate.wind_clear);
    read("wind_rain", m_climate.wind_rain);
    read("wind_heading", m_climate.wind_heading_deg);
    read("wind_veer", m_climate.wind_veer_deg);
    read("wind_gust", m_climate.gust);
    read("indoor_temperature", m_climate.indoor_temperature); // net371
    read("indoor_humidity", m_climate.indoor_humidity);
}

void World::update()
{
    if (!m_climate_loaded)
    {
        load_climate();
        GEnv.Sound->set_air_provider(&sound_air); // net1175
        GEnv.Sound->set_wind_provider(&sound_wind); // net375, net1175
    }
    m_probes_frame = 0; // net371: бюджет новых проб - на кадр
    if (!g_pGameLevel || !g_pGamePersistent)
    {
        m_valid = false;
        m_level = nullptr;
        m_outdoor.clear();
        m_benders.clear(); // net375
        return;
    }
    if (m_level != g_pGameLevel)
    {
        m_level = g_pGameLevel;
        m_seed = seed_from_name(g_pGameLevel->name().c_str());
        m_outdoor.clear(); // net371: кэш пробы - по уровню
        m_benders.clear(); // net375
    }

    CEnvironment& env = g_pGamePersistent->Environment();
    const auto& e = env.CurrentEnv;
    Inputs in;
    in.day_seconds = env.GetGameTime();
    in.time_factor = env.fTimeFactor;
    in.sun_elevation = e.celestial ? -e.sky_sun_dir.y : -e.sun_dir.y; // sun_dir - от солнца; net551: ночью там луна
    in.rain = e.rain_density;
    in.fog = e.fog_density;
    in.key_wind_velocity = e.wind_velocity;
    in.key_wind_direction = e.wind_direction;
    in.seed = m_seed;
    m_state = evaluate(m_climate, in, m_override);
    m_valid = true;
    // net585: ветер мира - рендеру (облака DG плывут им)
    env.CurrentEnv.world_wind_speed = m_state.wind_mean;
    env.CurrentEnv.world_wind_dir = m_state.wind_direction;
    env.CurrentEnv.world_temperature_c = m_state.temperature_c; // net640: роса и иней
    env.CurrentEnv.world_humidity = m_state.humidity;
    m_eye = conditions_at(Device.vCameraPosition); // net640: для SDK

    if (diag_enabled())
        report();
}

Conditions World::conditions_at(const Fvector& P)
{
    Conditions c;
    if (!m_valid)
        return c; // без уровня - нормальные условия (20 °C, 50 %)
    const float o = outdoor_at(P);
    c.outdoor = o < 0.f ? 1.f : o; // неизвестно - как снаружи (как в W1)
    const Local l = local(m_climate, m_state, c.outdoor); // net371: в помещении - к комнатным
    c.temperature_c = l.temperature_c;
    c.humidity = l.humidity;
    c.wind.setHP(m_state.wind_direction, 0.f).mul(m_state.wind_speed * l.wind_scale);
    c.gust = m_state.gust;
    c.rain = m_state.rain * c.outdoor;
    c.fog = m_state.fog;
    c.daylight = m_state.daylight;
    return c;
}

// net371: 25 лучей по статике уровня - как CSoundRender_Scene::probe (net203,
// net222: луч упёрся во что-то снаружи - навес, мост, выбитое окно - проверка
// вверх из точки попадания).
float World::probe(const Fvector& P)
{
    CDB::MODEL* model = g_pGameLevel->ObjectSpace.GetStaticModel();
    if (!model || !model->get_tris_count())
        return -1.f;
    const auto dirs = sound_probe::directions();
    const Fvector up = { 0.f, 1.f, 0.f };
    float distance[sound_probe::ray_count];
    bool outward[sound_probe::ray_count];
    for (unsigned i = 0; i < sound_probe::ray_count; ++i)
    {
        const Fvector dir = { dirs[i].x, dirs[i].y, dirs[i].z };
        m_collider.ray_query(CDB::OPT_ONLYNEAREST, model, P, dir, sound_probe::max_range);
        distance[i] = m_collider.r_count() ? m_collider.r_begin()->range : sound_probe::max_range;
        bool out = distance[i] >= sound_probe::max_range;
        if (!out && dirs[i].y < 0.8f && distance[i] > 6.f)
        {
            Fvector q;
            q.mad(P, dir, distance[i] - 0.3f);
            m_collider.ray_query(CDB::OPT_ONLYNEAREST, model, q, up, 30.f);
            out = m_collider.r_count() == 0;
        }
        outward[i] = out;
    }
    const sound_probe::Estimate e = sound_probe::estimate(distance, outward);
    return sound_probe::outside(sound_probe::classify(e));
}

float World::outdoor_at(const Fvector& P)
{
    if (!m_valid || !g_pGameLevel)
        return -1.f;
    const auto cell = [](float v) { return u64(s64(std::floor(v / probe_cell)) + (1 << 20)) & 0x1fffff; };
    const u64 key = (cell(P.x) << 42) | (cell(P.y) << 21) | cell(P.z);
    if (const auto it = m_outdoor.find(key); it != m_outdoor.end())
        return it->second;
    if (m_probes_frame >= probe_budget)
    {
        ++m_probe_misses;
        return -1.f;
    }
    ++m_probes_frame;
    ++m_probes_window;
    // net375: проба - из самой точки, а не из центра клетки: центр клетки 2 м по высоте мог
    // оказаться под землёй (обломок на земле, ноги), лучи шли из-под рельефа, упирались в него
    // снизу, и точка выходила «в помещении» - ветер (net373) не трогал ни одного тела.
    // Ответ - один на клетку (первая точка в ней).
    const float o = probe(P);
    if (o < 0.f)
        return o;
    if (m_outdoor.size() >= probe_cache_max)
        m_outdoor.clear();
    m_outdoor.emplace(key, o);
    return o;
}

// net375: примятие травы. Главный поток (UpdateCL объектов и рендер травы - в кадре устройства).
void World::add_bender(u16 id, const Fvector& feet, float radius)
{
    for (Bender& b : m_benders)
    {
        if (b.id == id)
        {
            b.feet = feet;
            b.radius = radius;
            b.frame = Device.dwFrame;
            return;
        }
    }
    if (m_benders.size() < 256)
        m_benders.push_back({ id, feet, radius, Device.dwFrame });
}

u32 World::benders(const Fvector& eye, float range, Fvector4* out, u32 max)
{
    // забытые (объект ушёл из обновления, умер, удалён) - вон
    const u32 now = Device.dwFrame;
    m_benders.erase(std::remove_if(m_benders.begin(), m_benders.end(),
                        [now](const Bender& b) { return now - b.frame > 2; }),
        m_benders.end());
    // ближайшие max: частичная сортировка по расстоянию до глаза (не near / far - это макросы windows.h)
    const float range2 = range * range;
    struct Near
    {
        float d2;
        const Bender* b;
    };
    Near closest[64];
    u32 n = 0;
    for (const Bender& b : m_benders)
    {
        const float d2 = b.feet.distance_to_sqr(eye);
        if (d2 > range2)
            continue;
        if (n < std::size(closest))
            closest[n++] = { d2, &b };
        else
        {
            Near* worst = std::max_element(closest, closest + n, [](const Near& a, const Near& c) { return a.d2 < c.d2; });
            if (d2 < worst->d2)
                *worst = { d2, &b };
        }
    }
    const u32 count = std::min(n, max);
    std::partial_sort(closest, closest + count, closest + n, [](const Near& a, const Near& c) { return a.d2 < c.d2; });
    for (u32 i = 0; i < count; ++i)
        out[i].set(closest[i].b->feet.x, closest[i].b->feet.y, closest[i].b->feet.z, closest[i].b->radius);
    return count;
}

float World::light_at(const Fvector& P, IGameObject* ignore) const
{
    if (!g_pGameLevel || !g_pGamePersistent)
        return 1.f;
    const auto& env = g_pGamePersistent->Environment().CurrentEnv;
    Fvector to_sun = env.sun_dir;
    to_sun.invert();
    float open = 0.f;
    if (to_sun.square_magnitude() > EPS)
    {
        to_sun.normalize();
        if (!g_pGameLevel->ObjectSpace.RayTest(P, to_sun, 500.f, collide::rqtStatic, nullptr, ignore))
            open = 1.f;
    }
    const float ambient[3] = { env.ambient.x, env.ambient.y, env.ambient.z };
    const float hemi[3] = { env.hemi_color.x, env.hemi_color.y, env.hemi_color.z };
    const float sun[3] = { env.sun_color.x, env.sun_color.y, env.sun_color.z };
    return light(ambient, hemi, sun, open);
}

// -world_diag: раз в 5 с - входы и условия; у сервера и клиента строки должны совпадать.
void World::report()
{
    const float now = Device.fTimeGlobal;
    if (m_report_time >= 0.f && now - m_report_time < 5.f)
        return;
    m_report_time = now;
    const CEnvironment& env = g_pGamePersistent->Environment();
    u32 h, m, s;
    env.GetGameTime(h, m, s);
    // net552: истинное солнце (при небесной механике sun_dir ночью - луна)
    const Fvector& sd = env.CurrentEnv.celestial ? env.CurrentEnv.sky_sun_dir : env.CurrentEnv.sun_dir;
    const float sun_deg = std::asin(std::clamp(-sd.y, -1.f, 1.f)) * 57.2958f;
    // net371: в точке камеры (у клиента - глаза игрока): «снаружи» и свет.
    Fvector eye = Device.vCameraPosition;
    const float out = outdoor_at(eye);
    const float lum = light_at(eye, nullptr);
    const Local here = local(m_climate, m_state, out < 0.f ? 1.f : out);
    DiagMsg("~ world at eye: outdoor=%.2f light=%.2f T=%.1fC H=%.0f%% wind x%.2f | probe cache=%u new=%u refused=%u",
        out, lum, here.temperature_c, here.humidity, here.wind_scale, u32(m_outdoor.size()), m_probes_window,
        m_probe_misses);
    m_probes_window = 0;
    m_probe_misses = 0;
    DiagMsg("~ world: %s seed=%08x time=%02u:%02u:%02u x%.0f weather=%s sun=%.0f deg rain=%.2f fog=%.2f key_wind=%.1f | "
        "T=%.1fC H=%.0f%% wind=%.1f m/s (mean %.1f) heading=%.0f deg gust=%+.2f day=%.2f%s",
        g_pGameLevel->name().c_str(), m_seed, h, m, s, env.fTimeFactor,
        env.CurrentWeatherName.size() ? env.CurrentWeatherName.c_str() : "-", sun_deg,
        m_state.rain, m_state.fog, env.CurrentEnv.wind_velocity, m_state.temperature_c, m_state.humidity,
        m_state.wind_speed, m_state.wind_mean, std::fmod(m_state.wind_direction * 57.2958f + 360.f, 360.f),
        m_state.gust, m_state.daylight, m_override.active() ? " (world_wind)" : ""); // net372
}
} // namespace world
