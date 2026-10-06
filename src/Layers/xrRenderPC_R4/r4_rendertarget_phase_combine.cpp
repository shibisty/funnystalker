#include "stdafx.h"
#include "Layers/xrRender/dxEnvironmentRender.h"
#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_passes.h" // net437: TAA на Diligent
#include "Layers/xrRender/DetailManager.h" // net503
#endif

#define STENCIL_CULL 0

namespace xray::render::RENDER_NAMESPACE
{

float hclip(float v, float dim) { return 2.f * v / dim - 1.f; }

#ifdef XR_RENDER_DG
// net523: карта «под крышей» для локального тумана помещений - ячейки 4 м, 32 x 8 x 32 вокруг камеры (128 x 32 x 128 м).
// Ячейка - 5 лучей к небу по статике (вверх и 4 наклонных, 60 м), доля упёршихся; кэш по ячейкам мира, новых проб
// не больше бюджета за кадр (ближние - первыми); незнакомая ячейка - 0 (снаружи). Основной поток
namespace
{
constexpr int kInW = 32, kInH = 8;
constexpr float kInCell = 4.f;
struct IndoorGrid
{
    const void* model{};
    xr_unordered_map<u64, u8> cache;
    xr_vector<Ivector> order; // смещения ячеек сетки от угла, ближние к центру - первыми
    u8 data[kInW * kInH * kInW]{};
    Fvector origin{};
    xrXRC xrc{"dg fog indoor"};
};
IndoorGrid g_indoor;

u8 indoor_probe(const CDB::MODEL* model, const Fvector& c)
{
    static const Fvector dirs[5] = {{0.f, 1.f, 0.f}, {0.5f, 0.866f, 0.f}, {-0.5f, 0.866f, 0.f}, {0.f, 0.866f, 0.5f},
        {0.f, 0.866f, -0.5f}};
    u32 blocked = 0;
    for (const Fvector& d : dirs)
    {
        g_indoor.xrc.ray_query(CDB::OPT_ONLYFIRST, model, c, d, 60.f);
        if (g_indoor.xrc.r_count())
            ++blocked;
    }
    return u8(blocked * 255 / 5);
}

const u8* indoor_update(const Fvector& cam, u32 budget)
{
    const CDB::MODEL* model = RHost().ObjectSpace().GetStaticModel();
    if (!model)
        return nullptr;
    if (model != g_indoor.model || g_indoor.cache.size() > 400000)
    {
        g_indoor.model = model;
        g_indoor.cache.clear();
    }
    if (g_indoor.order.empty())
    {
        for (int y = 0; y < kInH; ++y)
            for (int z = 0; z < kInW; ++z)
                for (int x = 0; x < kInW; ++x)
                    g_indoor.order.push_back({x, y, z});
        const auto dist = [](const Ivector& v) {
            const int dx = v.x - kInW / 2, dy = (v.y - 3) * 2, dz = v.z - kInW / 2; // по высоте - важнее
            return dx * dx + dy * dy + dz * dz;
        };
        std::sort(g_indoor.order.begin(), g_indoor.order.end(),
            [&](const Ivector& a, const Ivector& b) { return dist(a) < dist(b); });
    }
    const int cx = iFloor(cam.x / kInCell) - kInW / 2;
    const int cy = iFloor(cam.y / kInCell) - 3; // 3 ячейки ниже камеры, 4 выше
    const int cz = iFloor(cam.z / kInCell) - kInW / 2;
    g_indoor.origin.set(float(cx) * kInCell, float(cy) * kInCell, float(cz) * kInCell);
    for (const Ivector& o : g_indoor.order)
    {
        const int wx = cx + o.x, wy = cy + o.y, wz = cz + o.z;
        const u64 key = (u64(u32(wx + (1 << 20)) & 0x1fffff) << 42) | (u64(u32(wy + (1 << 20)) & 0x1fffff) << 21) |
            u64(u32(wz + (1 << 20)) & 0x1fffff);
        u8 v = 0;
        if (const auto it = g_indoor.cache.find(key); it != g_indoor.cache.end())
            v = it->second;
        else if (budget)
        {
            --budget;
            const Fvector c{(float(wx) + 0.5f) * kInCell, (float(wy) + 0.5f) * kInCell, (float(wz) + 0.5f) * kInCell};
            v = indoor_probe(model, c);
            g_indoor.cache.emplace(key, v);
        }
        g_indoor.data[(o.z * kInH + o.y) * kInW + o.x] = v;
    }
    return g_indoor.data;
}
} // namespace

// net537: небо - физическая атмосфера (Hillaire): таблица вида неба этого кадра -> $user$dg_sky (sky2.ps)
// net558: тень облаков - строки точка вида -> uv карты (вид этого кадра, центр карты прошлого кадра) и сила
void CRenderTarget::dg_cloud_shadow_constants()
{
    g_dg_cshadow[8] = 0.f;
    if (!m_dg_cshadow_valid || ps_dg_clouds_shadow <= 0.f || g_dg_clouds[0] <= 0.f)
        return;
    const Fmatrix& iv = RHost().View().mInvView;
    const float k = 1.f / std::max(m_dg_cshadow_size, 1.f);
    const float r0[4] = {iv._11 * k, iv._21 * k, iv._31 * k, (iv._41 - m_dg_cshadow_center.x) * k + 0.5f};
    const float r1[4] = {iv._13 * k, iv._23 * k, iv._33 * k, (iv._43 - m_dg_cshadow_center.y) * k + 0.5f};
    std::memcpy(g_dg_cshadow, r0, sizeof(r0));
    std::memcpy(g_dg_cshadow + 4, r1, sizeof(r1));
    g_dg_cshadow[8] = 1.f;
}

void CRenderTarget::dg_sky_dispatch()
{
    const u32 frame = RHost().Frame().dwFrame;
    if (m_dg_sky_frame == frame)
        return;
    m_dg_sky_frame = frame;
    g_dg_sky_ready = false;
    g_dg_clouds[0] = 0.f; // net549
    g_dg_stars_ready = false; // net557
    if (!(RImplementation.o.dg_gbuffer && ps_dg_sky_mix > 0.f && t_dg_sky._get()))
        return;
    const auto& env = RHost().Environment().Descriptor();
    Fvector to_sun = env.celestial ? env.sky_sun_dir : env.sun_dir; // net551: истинное солнце (ночью sun_dir - луна)
    to_sun.invert().normalize_safe();
    dg::SkyInputs s;
    s.sun_dir[0] = to_sun.x;
    s.sun_dir[1] = to_sun.y;
    s.sun_dir[2] = to_sun.z;
    s.camera_height_km = std::max(RHost().View().vCameraPosition.y, 0.f) * 0.001f + 0.02f;
    s.mie_scale = ps_dg_sky_haze * (0.5f + 1.5f * std::clamp(env.fog_density, 0.f, 2.f));
    // net542: тон ЗП - кубы неба погоды ($user$sky0/1 - ставит dxEnvironmentRender::lerp), их смешение, цвет неба
    const float sun_lum = 0.3f * env.sun_color.x + 0.59f * env.sun_color.y + 0.11f * env.sun_color.z;
    s.brightness = ps_dg_sky_scale * std::max(sun_lum, 0.05f);
    s.sky_color[0] = env.sky_color.x;
    s.sky_color[1] = env.sky_color.y;
    s.sky_color[2] = env.sky_color.z;
    s.cube_weight = env.weight;
    s.mie_g = ps_dg_sky_glow; // net543
    if (!t_dg_cube0._get())
    {
        t_dg_cube0.create("$user$sky0");
        t_dg_cube1.create("$user$sky1");
    }
    ID3DBaseTexture* cube0 = t_dg_cube0->surface_get();
    ID3DBaseTexture* cube1 = t_dg_cube1->surface_get();
    s.cube0 = cube0;
    s.cube1 = cube1;
    // доля: днём - dg_sky_mix, к ночи (солнце ниже -6°) - к кубам погоды (у атмосферы нет луны и звёзд)
    const float el = std::asin(std::clamp(to_sun.y, -1.f, 1.f)) * (180.f / PI);
    float mix = ps_dg_sky_mix * std::clamp((el + 6.f) / 6.f, 0.f, 1.f);
    // net557: ночь - своё небо (кубы погоды с размытыми нарисованными звёздами больше не нужны): атмосфера горит
    // всю ночь; солнце ниже -8° - источник атмосферы луна (её свет - sun_color окружения ночью, net556), выше -
    // солнце (сумерки: таблица сама темнеет с уходом солнца под горизонт). Тон по кубам ЗП ночью выключен
    const bool night_sky = ps_dg_sky_night > 0.f && env.celestial;
    float night = 0.f;
    if (night_sky)
    {
        mix = ps_dg_sky_mix;
        night = std::clamp((-6.f - el) / 4.f, 0.f, 1.f); // -6° .. -10°
        if (el < -8.f)
        {
            Fvector to_moon = env.moon_dir;
            to_moon.invert().normalize_safe();
            s.sun_dir[0] = to_moon.x;
            s.sun_dir[1] = to_moon.y;
            s.sun_dir[2] = to_moon.z;
            s.brightness = ps_dg_sky_scale * sun_lum * ps_dg_sky_night;
        }
        else if (el < -2.5f)
            s.brightness = ps_dg_sky_scale * 0.05f * std::clamp((el + 8.f) / 5.5f, 0.f, 1.f); // сумерки
    }
    // net546: кубы окружения погоды (dxEnvironmentRender::lerp ставит их каждый кадр до сборки) - на вход куба
    // окружения из атмосферы; если на месте уже наш куб (lerp не прошёл) - не пересчитываем
    if (!t_dg_env0._get())
    {
        t_dg_env0.create("$user$env_s0");
        t_dg_env1.create("$user$env_s1");
    }
    ID3DBaseTexture* env0 = t_dg_env0->surface_get();
    ID3DBaseTexture* env1 = t_dg_env1->surface_get();
    ID3D11Resource* prev_env = dg::sky_env();
    if (ps_dg_sky_ambient > 0.f && env0 && env1 && env0 != prev_env && env1 != prev_env)
    {
        s.env0 = env0;
        s.env1 = env1;
    }
    s.env_mix = mix * ps_dg_sky_ambient;
    s.tone = std::clamp(ps_dg_sky_tone, 0.f, 1.f) * (1.f - night);
    ID3D11Resource* tex = dg::sky(s);
    if (cube0)
        _RELEASE(cube0);
    if (cube1)
        _RELEASE(cube1);
    if (env0)
        _RELEASE(env0);
    if (env1)
        _RELEASE(env1);
    if (tex)
    {
        ID3DBaseTexture* cur = t_dg_sky->surface_get();
        if (cur != tex)
            t_dg_sky->surface_set(static_cast<ID3DBaseTexture*>(tex));
        if (cur)
            _RELEASE(cur);
        if (ID3D11Resource* tone = dg::sky_tone(); tone && t_dg_sky_tone._get()) // net542
        {
            ID3DBaseTexture* ct = t_dg_sky_tone->surface_get();
            if (ct != tone)
                t_dg_sky_tone->surface_set(static_cast<ID3DBaseTexture*>(tone));
            if (ct)
                _RELEASE(ct);
        }
        // net546: окружающий свет и отражения неба - из куба атмосферы (оба куба окружения: смешение уже внутри)
        if (ID3D11Resource* ec = dg::sky_env(); ec && s.env0)
        {
            t_dg_env0->surface_set(static_cast<ID3DBaseTexture*>(ec));
            t_dg_env1->surface_set(static_cast<ID3DBaseTexture*>(ec));
        }
        RCache.Invalidate();
        // net557: источник атмосферы (ночью - луна) и её яркость - как у таблицы этого кадра
        g_dg_sky[0] = s.sun_dir[0];
        g_dg_sky[1] = s.sun_dir[1];
        g_dg_sky[2] = s.sun_dir[2];
        g_dg_sky[3] = mix;
        g_dg_sky[4] = s.brightness;
        // net541: туман сборки 1 к цвету атмосферы - тем же множителем, что небо (sky2.ps: среднее factor x 0,33,
        // factor = цвет неба погоды x 2), без тонмапа
        g_dg_sky[5] = (env.sky_color.x + env.sky_color.y + env.sky_color.z) / 3.f * 0.66f;
        g_dg_sky[6] = s.tone; // net542; net557: ночью 0
        // net557: звёзды - каталог (shaders\dg\dg_stars.bin), один раз в текстуры DG; видны с сумерек
        if (t_dg_stars._get() && t_dg_star_cells._get())
        {
            ID3D11Resource* st = nullptr;
            ID3D11Resource* sc = nullptr;
            unsigned lrow = 0, lcount = 0;
            if (dg::stars(st, sc, &lrow, &lcount))
            {
                g_dg_star_lines[0] = float(lrow);
                g_dg_star_lines[1] = float(lcount);
                ID3DBaseTexture* a = t_dg_stars->surface_get();
                if (a != st)
                    t_dg_stars->surface_set(static_cast<ID3DBaseTexture*>(st));
                if (a)
                    _RELEASE(a);
                ID3DBaseTexture* b = t_dg_star_cells->surface_get();
                if (b != sc)
                    t_dg_star_cells->surface_set(static_cast<ID3DBaseTexture*>(sc));
                if (b)
                    _RELEASE(b);
                g_dg_stars_ready = true;
            }
        }
        g_dg_sky_ready = true;
        // net549: объёмные облака - после атмосферы этого кадра (её таблицы и константы), в доле разрешения
        if (ps_dg_clouds > 0.f && mix > 0.f && t_dg_clouds._get())
        {
            const auto& view = RHost().View();
            const auto& fr = RHost().Frame();
            const u32 div = u32(std::clamp(ps_dg_clouds_res, 1, 4));
            dg::CloudsInputs c;
            c.width = std::max(fr.dwWidth / div, 1u);
            c.height = std::max(fr.dwHeight / div, 1u);
            std::memcpy(c.inv_view, &view.mInvView, sizeof(c.inv_view));
            c.proj[0] = view.mProject._11;
            c.proj[1] = view.mProject._22;
            c.proj[2] = view.mProject._31;
            c.proj[3] = view.mProject._32;
            c.camera_height_km = s.camera_height_km;
            c.bottom_km = ps_dg_clouds_bottom;
            c.thick_km = ps_dg_clouds_thick;
            // покрытие и тип по погоде: дождь - плотнее и выше (кучево-дождевые), туман погоды - чуть плотнее
            const float rain = std::clamp(env.rain_density, 0.f, 1.f);
            // net576: виды облаков - по погоде (ключи погоды, таблица dg_clouds.ltx; см. EnvDescriptorData::dg_clouds),
            // cvar >= 0 перекрывает
            // net585: ручные значения - только при dg_clouds_manual 1; иначе погода (сохранённые в user.ltx значения проверок
            // перекрывали погоду незаметно: дождь при ясном небе)
            const bool manual = ps_dg_clouds_manual != 0;
            const auto wc = [&](float cvar, int field) {
                return manual && cvar >= 0.f ? cvar : std::clamp(env.dg_clouds[field], 0.f, 1.f);
            };
            c.cover = wc(ps_dg_clouds_cover, EnvDescriptorData::dgc_cover);
            c.type = wc(ps_dg_clouds_type, EnvDescriptorData::dgc_type);
            c.density = ps_dg_clouds_density;
            c.steps = u32(ps_dg_clouds_steps);
            c.ambient = ps_dg_clouds_ambient;
            c.haze_km = ps_dg_clouds_haze;
            c.sun = ps_dg_clouds_sun; // net550
            c.shape_km = ps_dg_clouds_scale; // net561
            c.detail_km = ps_dg_clouds_detail;
            c.erosion = ps_dg_clouds_erosion;
            c.sharp = ps_dg_clouds_sharp; // net562
            c.vary = ps_dg_clouds_vary; // net563
            c.temporal = ps_dg_clouds_temporal; // net566
            c.checker = ps_dg_clouds_checker != 0; // net578
            c.sky_cache = ps_dg_clouds_cache; // net587
            // net581; net582: только днём (ночью источник - луна: лучи гасили бы диск луны и звёзды)
            c.shafts = ps_dg_clouds_shafts * std::clamp((-env.sky_sun_dir.y - 0.05f) / 0.1f, 0.f, 1.f);
            // net571: по погоде - сильный дождь: гроза (башни до верха, наковальни); затяжной средний: слоисто-дождевые
            // (сплошная пелена, ниже основание); полосы дождя под облаками - от силы дождя
            c.storm = wc(ps_dg_clouds_storm, EnvDescriptorData::dgc_storm);
            c.storm_top_km = ps_dg_clouds_storm_top;
            c.nimbo = wc(ps_dg_clouds_nimbo, EnvDescriptorData::dgc_nimbo);
            // net575: молнии в облаках. Источник 1 - молния ЗП (dxThunderboltRender этого/прошлого кадра): вспышка в
            // облаке над точкой удара. Источник 2 - внутриоблачные разряды в грозу: случайные, 5-25 км, на высоте
            // середины слоя, двойной импульс ~0,35 с. Цена - одна экспонента на шаг облака, только во время вспышки
            {
                static float s_next = 0.f, s_t0 = -10.f, s_dur = 0.35f, s_pos[3] = {};
                const float now = fr.fTimeGlobal;
                const float rate = manual && ps_dg_clouds_flash_rate >= 0.f ? ps_dg_clouds_flash_rate
                                                                : std::max(env.dg_clouds[EnvDescriptorData::dgc_flash_rate], 0.f);
                if (rate > 0.f && now >= s_next)
                {
                    const float az = ::Random.randF(0.f, PI_MUL_2), dist = ::Random.randF(5.f, 25.f);
                    s_pos[0] = std::cos(az) * dist;
                    s_pos[2] = std::sin(az) * dist;
                    s_pos[1] = c.bottom_km + c.thick_km * ::Random.randF(0.2f, 0.9f);
                    s_t0 = now;
                    s_dur = ::Random.randF(0.2f, 0.5f);
                    // пуассоновский поток: интервал - экспонента со средним 1 / rate
                    s_next = now + -std::log(std::max(::Random.randF(), 1e-3f)) / rate;
                }
                else if (rate <= 0.f)
                    s_next = now;
                float k = 0.f;
                const float u = (now - s_t0) / s_dur;
                if (u >= 0.f && u < 1.f)
                {
                    // два-три удара: вспышка, провал, вторая слабее
                    const float pulse = u < 0.3f ? 1.f - u / 0.3f : (u > 0.45f && u < 0.7f ? 0.6f * (1.f - (u - 0.45f) / 0.25f) : 0.f);
                    k = pulse;
                    c.flash_km[0] = s_pos[0];
                    c.flash_km[1] = s_pos[1];
                    c.flash_km[2] = s_pos[2];
                }
                const u32 bolt_frame = u32(g_dg_bolt[4]);
                const u32 cur = fr.dwFrame & 0xFFFFFF;
                if (cur - bolt_frame <= 2u && g_dg_bolt[3] < 1.f)
                {
                    const float kb = 1.f - g_dg_bolt[3];
                    if (kb > k)
                    {
                        k = kb * 1.5f;
                        c.flash_km[0] = (g_dg_bolt[0] - view.vCameraPosition.x) * 0.001f;
                        c.flash_km[2] = (g_dg_bolt[2] - view.vCameraPosition.z) * 0.001f;
                        c.flash_km[1] = c.bottom_km + c.thick_km * 0.3f;
                    }
                }
                // сила в единицах таблицы вида: ~ солнце в облаке на 1 км (подбор dg_clouds_flash)
                c.flash = k * ps_dg_clouds_flash * 8.f;
                c.flash_radius_km = ps_dg_clouds_flash_radius;
            }
            c.rain_shafts = wc(ps_dg_clouds_rainshafts, EnvDescriptorData::dgc_rain_shafts);
            // net558: тень облаков на земле - область вокруг камеры, к свету сцены (ночью - луна)
            c.shadow = ps_dg_clouds_shadow;
            c.env = ps_dg_clouds_env && ps_dg_sky_ambient > 0.f ? 1.f : 0.f; // net560
            c.shadow_size_km = ps_dg_clouds_shadow_size;
            c.shadow_center_km[0] = view.vCameraPosition.x * 0.001f;
            c.shadow_center_km[1] = view.vCameraPosition.z * 0.001f;
            c.light_dir[0] = -env.sun_dir.x;
            c.light_dir[1] = -env.sun_dir.y;
            c.light_dir[2] = -env.sun_dir.z;
            // net585: перемотка времени мира (скачок > 1 мин, в любую сторону) - облака уходят по ветру на столько же: после
            // перемотки небо другое (было - стояли на месте: сдвиг шёл только по реальному времени кадра)
            float world_jump = 0.f;
            if (env.world_seconds > 0.0)
            {
                if (m_dg_world_seconds > 0.0)
                {
                    const double d = env.world_seconds - m_dg_world_seconds;
                    if (std::abs(d) > 60.0)
                        world_jump = float(std::clamp(d, -86400.0 * 30.0, 86400.0 * 30.0));
                }
                m_dg_world_seconds = env.world_seconds;
            }
            const float dt_wind = std::max(fr.fTimeDelta, 0.f) + world_jump;
            c.cache_reset = world_jump != 0.f; // net587: небо другое - кеш облаков сбросить
            // net585: ветер - мира (в ключах ЗП 0: облака стояли), иначе ключа
            const float wind_speed = env.world_wind_speed > 0.f ? env.world_wind_speed : env.wind_velocity;
            const float wind_dir = env.world_wind_speed > 0.f ? env.world_wind_dir : env.wind_direction;
            // ветер погоды (м/с) двигает шум; по модулю 48 км (период карты покрытия, кратен форме 12 и детали 1,5)
            const float wv = wind_speed * ps_dg_clouds_wind * dt_wind * 0.001f;
            m_dg_clouds_offset.x = std::fmod(m_dg_clouds_offset.x + std::cos(wind_dir) * wv, 48.f);
            m_dg_clouds_offset.y = std::fmod(m_dg_clouds_offset.y + std::sin(wind_dir) * wv, 48.f);
            c.offset_km[0] = m_dg_clouds_offset.x;
            c.offset_km[1] = m_dg_clouds_offset.y;
            // net569: средний ярус - по погоде: перед дождём и в дождь - сплошная пелена (высокослоистые), в ясную -
            // редкие барашки (высококучевые); ветер на высоте ~5 км быстрее приземного
            c.alto = wc(ps_dg_alto, EnvDescriptorData::dgc_alto);
            c.alto_type = wc(ps_dg_alto_type, EnvDescriptorData::dgc_alto_type);
            c.alto_km = ps_dg_alto_height;
            c.alto_thick_km = ps_dg_alto_thick;
            c.alto_density = ps_dg_alto_density;
            c.alto_scale_km = ps_dg_alto_scale;
            {
                const float av = wind_speed * ps_dg_alto_wind * dt_wind * 0.001f;
                m_dg_alto_offset.x = std::fmod(m_dg_alto_offset.x + std::cos(wind_dir) * av, 48.f);
                m_dg_alto_offset.y = std::fmod(m_dg_alto_offset.y + std::sin(wind_dir) * av, 48.f);
                c.alto_offset_km[0] = m_dg_alto_offset.x;
                c.alto_offset_km[1] = m_dg_alto_offset.y;
            }
            // net565: перистые - покрытие по погоде (ясно - больше, в дождь под сплошными не видны), ветер высоты
            // быстрее приземного; полосы - под углом dg_cirrus_dir, сдвиг - в их осях
            c.cirrus = wc(ps_dg_cirrus, EnvDescriptorData::dgc_cirrus);
            c.cirrus_km = ps_dg_cirrus_height;
            // net570: перисто-слоистые - вестник фронта: пелена растёт с дождём (под сплошными не видна, но перед ним
            // и в переходах - белёсое небо и гало); перисто-кучевые - редко, в ясную
            c.cirrus_veil = wc(ps_dg_cirrus_veil, EnvDescriptorData::dgc_cirrus_veil);
            c.cirrocumulus = wc(ps_dg_cirrocumulus, EnvDescriptorData::dgc_cirrocumulus);
            // net577: ночью (свет - от луны) гало слабее: глаз в темноте не видит цвета, лунное гало - бледное кольцо
            {
                const float sun_el_y = -env.sky_sun_dir.y; // > 0 - солнце над горизонтом
                const float day = std::clamp((sun_el_y + 0.1f) / 0.2f, 0.f, 1.f);
                c.halo = ps_dg_halo * (0.25f + 0.75f * day);
            }
            c.cirrus_depth = ps_dg_cirrus_depth;
            c.cirrus_scale_km = ps_dg_cirrus_scale;
            {
                const float a = deg2rad(ps_dg_cirrus_dir);
                const float dx = std::cos(a), dz = std::sin(a);
                const float wx = std::cos(wind_dir), wz = std::sin(wind_dir);
                const float cv = wind_speed * ps_dg_cirrus_wind * dt_wind * 0.001f;
                const float px = 12.f * ps_dg_cirrus_scale, pz = 4.f * ps_dg_cirrus_scale;
                m_dg_cirrus_offset.x = std::fmod(m_dg_cirrus_offset.x + (wx * dx + wz * dz) * cv + px, px);
                m_dg_cirrus_offset.y = std::fmod(m_dg_cirrus_offset.y + (-wx * dz + wz * dx) * cv + pz, pz);
                c.cirrus_offset_km[0] = m_dg_cirrus_offset.x;
                c.cirrus_offset_km[1] = m_dg_cirrus_offset.y;
                c.cirrus_dir[0] = dx;
                c.cirrus_dir[1] = dz;
            }
            c.frame = frame;
            if (ID3D11Resource* ct = dg::clouds(c))
            {
                ID3DBaseTexture* cc = t_dg_clouds->surface_get();
                if (cc != ct)
                    t_dg_clouds->surface_set(static_cast<ID3DBaseTexture*>(ct));
                if (cc)
                    _RELEASE(cc);
                g_dg_clouds[0] = ps_dg_clouds;
                // net588: рисунок облаков (sky2.ps) - сила, ячейка (км; целое число ячеек на 48 км - период сдвига),
                // высота плоскости узора (низ + треть толщи), сдвиг ветром - как у облаков
                {
                    const float cells = std::max(std::round(48.f / std::clamp(ps_dg_clouds_pattern_scale, 0.1f, 5.f)), 1.f);
                    g_dg_clouds[1] = std::max(ps_dg_clouds_pattern, 0.f);
                    g_dg_clouds[2] = 48.f / cells;
                    g_dg_clouds[3] = std::max(c.bottom_km + c.thick_km * 0.3f, 0.1f);
                    g_dg_clouds2[0] = c.offset_km[0];
                    g_dg_clouds2[1] = c.offset_km[1];
                    g_dg_clouds2[2] = cells;
                }
                // net558: тень облаков - карта этого кадра; sunmask (shadow.h) берёт её в свете солнца следующего
                // кадра: точка вида -> мир (mInvView, построчно) -> uv карты с центром, по которому она построена
                if (ID3D11Resource* sh = dg::clouds_shadow(); sh && t_dg_cloud_shadow._get())
                {
                    ID3DBaseTexture* cs = t_dg_cloud_shadow->surface_get();
                    if (cs != sh)
                        t_dg_cloud_shadow->surface_set(static_cast<ID3DBaseTexture*>(sh));
                    if (cs)
                        _RELEASE(cs);
                    m_dg_cshadow_center.set(c.shadow_center_km[0] * 1000.f, c.shadow_center_km[1] * 1000.f);
                    m_dg_cshadow_size = c.shadow_size_km * 1000.f;
                    m_dg_cshadow_valid = true;
                }
                else
                    m_dg_cshadow_valid = false;
                RCache.Invalidate();
            }
        }
    }
}

// net520: объёмный туман - сразу после солнца (rp_sun), пока в слое 0 массива карт теней - ближний каскад:
// rp_lights рисует в тот же слой тени прожекторов (phase_smap_spot: ClearZB 1) - в сборке (phase_combine) ближний
// каскад уже затёрт, и тень солнца в тумане вблизи пропадала (видимость 1). В phase_combine - запасной вызов
void CRenderTarget::dg_fog_dispatch()
{
    const u32 frame = RHost().Frame().dwFrame;
    if (m_dg_fog_frame == frame)
        return;
    m_dg_fog_frame = frame;
    g_dg_fog_ready = false;
    g_dg_epi_ready = false; // net583
    if (!(RImplementation.o.dg_gbuffer && ps_dg_fog && !RHost().OnRenderPPUI_query() && t_dg_fog._get()))
        return;
    {
        const auto& view = RHost().View();
        const auto& env = RHost().Environment().Descriptor();
        dg::FogInputs f;
        if (!RImplementation.o.oldshadowcascades && rt_smap_depth._get())
        {
            f.smap = rt_smap_depth->pSurface;
            f.cascades = R__NUM_SUN_CASCADES;
            const Fmatrix tex_adjust = {
                0.5f, 0.0f, 0.0f, 0.0f,
                0.0f, -0.5f, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f,
                0.5f, 0.5f, 0.0f, 1.0f};
            for (u32 c = 0; c < R__NUM_SUN_CASCADES && c < 4; ++c)
            {
                Fmatrix m;
                m.mul(tex_adjust, RImplementation.r_sun.m_sun_cascades[c].xform); // мир -> каскад -> uv
                std::memcpy(f.shadow + c * 16, &m, sizeof(float) * 16);
            }
        }
        std::memcpy(f.inv_view, &view.mInvView, sizeof(f.inv_view));
        f.proj[0] = view.mProject._11;
        f.proj[1] = view.mProject._22;
        f.proj[2] = view.mProject._31;
        f.proj[3] = view.mProject._32;
        f.sun_dir[0] = env.sun_dir.x;
        f.sun_dir[1] = env.sun_dir.y;
        f.sun_dir[2] = env.sun_dir.z;
        f.sun_color[0] = env.sun_color.x;
        f.sun_color[1] = env.sun_color.y;
        f.sun_color[2] = env.sun_color.z;
        f.sun_scale = ps_dg_fog_sun;
        // net559: тень облаков в тумане - лучи в разрывах (карта прошлого кадра; облака были в прошлом кадре)
        f.cloud_shadow = g_dg_clouds[0] > 0.f ? ps_dg_clouds_shadow : 0.f;
        // net583: эпиполярные лучи - точка источника света сцены (солнце/луна) на экране; за спиной - антисолнце
        if (ps_dg_epi > 0.f && rt_Position._get())
        {
            f.epi_position = rt_Position->pSurface;
            const Fvector L = Fvector().invert(env.sun_dir); // на источник
            const auto project = [&](const Fvector& dir, float& u, float& v) {
                const Fvector& c = view.vCameraPosition;
                const Fmatrix& m = view.mFullTransform;
                const float x = c.x + dir.x * 1e4f, y = c.y + dir.y * 1e4f, z = c.z + dir.z * 1e4f;
                const float cx = x * m._11 + y * m._21 + z * m._31 + m._41;
                const float cy = x * m._12 + y * m._22 + z * m._32 + m._42;
                const float cw = x * m._14 + y * m._24 + z * m._34 + m._44;
                if (cw <= 1e-3f)
                    return false;
                u = cx / cw * 0.5f + 0.5f;
                v = 0.5f - cy / cw * 0.5f;
                return true;
            };
            if (project(L, f.epi_sun_uv[0], f.epi_sun_uv[1]))
                f.epi_sun_side = 1.f;
            else if (project(Fvector().invert(L), f.epi_sun_uv[0], f.epi_sun_uv[1]))
                f.epi_sun_side = -1.f;
            // net610: усиление dg_epi > 1 - для низкого солнца (вечер, тусклые лучи); днём солнце в воздухе и так яркое -
            // при высоте (синус) от dg_epi_high усиление сходит к 1, иначе в 10-13 ч сцена в молочной пелене
            float epi = ps_dg_epi;
            if (epi > 1.f && ps_dg_epi_high > 0.f)
                epi = 1.f + (epi - 1.f) * (1.f - std::clamp(L.y / ps_dg_epi_high, 0.f, 1.f));
            f.epi_strength = epi;
            f.epi_contrast = ps_dg_epi_contrast; // net592
            f.epi_slices = unsigned(ps_dg_epi_slices);
            f.epi_samples = unsigned(ps_dg_epi_samples);
            f.epi_steps = unsigned(ps_dg_epi_steps);
            f.epi_dist = ps_dg_epi_dist;
            f.epi_sky_dist = ps_dg_epi_sky;
        }
        // окружающий - как в hmodel: ambient + небо (hemi) пополам
        // net514: и к цвету тумана погоды (dg_fog_tint) - объёмный туман того же тона, что прежний вдали
        const float tint = std::clamp(ps_dg_fog_tint, 0.f, 1.f);
        f.ambient[0] = ((env.ambient.x + 0.5f * env.hemi_color.x) * (1.f - tint) + env.fog_color.x * tint) * ps_dg_fog_ambient;
        f.ambient[1] = ((env.ambient.y + 0.5f * env.hemi_color.y) * (1.f - tint) + env.fog_color.y * tint) * ps_dg_fog_ambient;
        f.ambient[2] = ((env.ambient.z + 0.5f * env.hemi_color.z) * (1.f - tint) + env.fog_color.z * tint) * ps_dg_fog_ambient;
        f.density = ps_dg_fog_density * (0.25f + std::max(env.fog_density, 0.f)); // погода гуще - туман гуще
        {
            // net514: дальность тумана погоды - короче видно, гуще туман (300 м - x1, 100 м - x3, предел 0,5..3)
            const float k = std::clamp(300.f / std::max(env.fog_distance, 30.f), 0.5f, 3.f);
            f.density *= 1.f + (k - 1.f) * std::clamp(ps_dg_fog_weather, 0.f, 1.f);
        }
        f.height_falloff = ps_dg_fog_height;
        f.anisotropy = ps_dg_fog_aniso;
        f.near_dist = 0.5f; // как в константе dg_fog (r2.cpp)
        f.far_dist = ps_dg_fog_far;
        f.camera_y = view.vCameraPosition.y;
        // net513: туман лежит в низинах уровня, не ездит за камерой (вышка - низина под ногами гуще, а не реже)
        if (ps_dg_fog_ground && RImplementation.Details && RImplementation.Details->dg_ground_valid)
            f.camera_y = RImplementation.Details->dg_ground_low + ps_dg_fog_base;
        if (ps_dg_fog_indoor_map) // net523: по ячейкам (карта «под крышей»), не одним числом у камеры
        {
            if (const u8* map = indoor_update(view.vCameraPosition, u32(std::clamp(ps_dg_fog_indoor_map, 1, 1024))))
            {
                f.indoor = map;
                f.indoor_w = kInW;
                f.indoor_h = kInH;
                f.indoor_cell = kInCell;
                f.indoor_origin[0] = g_indoor.origin.x;
                f.indoor_origin[1] = g_indoor.origin.y;
                f.indoor_origin[2] = g_indoor.origin.z;
                f.indoor_dust = ps_dg_fog_indoor_dust;
                f.indoor_ambient = ps_dg_fog_indoor_ambient;
            }
        }
        if (!f.indoor)
        {
            // net521: в помещении (проба мира у камеры): пыль гуще - лучи из окон видны; свет неба в воздухе слабее -
            // не заливает комнату ровной дымкой; высота - от пола у камеры, а не от низин (второй этаж на холме)
            const float out = std::clamp(RHost().WorldOutdoorAtEye(), 0.f, 1.f);
            const float in = 1.f - out;
            f.density *= 1.f + (std::max(ps_dg_fog_indoor_dust, 0.f) - 1.f) * in;
            const float amb = 1.f + (std::clamp(ps_dg_fog_indoor_ambient, 0.f, 1.f) - 1.f) * in;
            f.ambient[0] *= amb;
            f.ambient[1] *= amb;
            f.ambient[2] *= amb;
            f.camera_y += (view.vCameraPosition.y - 1.5f - f.camera_y) * in;
        }
        f.frame = RHost().Frame().dwFrame;
        {
            // net498: накопление - прошлый кадр TAA (вид и вид·проекция без дрожания); без TAA - без истории
            const auto& taa = RImplementation.taa();
            f.history = taa.on && taa.prev_valid && !taa.reset;
            std::memcpy(f.prev_view, &taa.prev_view, sizeof(f.prev_view));
            std::memcpy(f.prev_viewproj, &taa.prev_viewproj, sizeof(f.prev_viewproj));
            f.blend = ps_dg_fog_blend;
        }
        {
            // net501: шум сносит ветер погоды (направление - как у теней облаков, setHP); сдвиг копится по кадрам
            // и заворачивается на 10 км - точность float на больших значениях
            static Fvector s_wind_shift{0.f, 0.f, 0.f};
            Fvector dir;
            dir.setHP(env.wind_direction, 0.f);
            const float dt = std::min(RHost().Frame().fTimeDelta, 0.1f);
            s_wind_shift.mad(dir, env.wind_velocity * ps_dg_fog_wind * dt);
            s_wind_shift.y += 0.05f * ps_dg_fog_wind * dt; // медленный подъём - клочья живут и в штиль
            for (int k = 0; k < 3; ++k)
            {
                float& c = k == 0 ? s_wind_shift.x : (k == 1 ? s_wind_shift.y : s_wind_shift.z);
                if (std::abs(c) > 10000.f)
                    c = std::fmod(c, 10000.f);
            }
            f.noise_offset[0] = s_wind_shift.x;
            f.noise_offset[1] = s_wind_shift.y;
            f.noise_offset[2] = s_wind_shift.z;
            f.noise_size = ps_dg_fog_noise_size;
            f.noise = ps_dg_fog_noise;
        }
        f.res = unsigned(std::clamp(ps_dg_fog_res, 0, 2)); // net517
        f.debug = ps_dg_fog_debug; // net518
        f.iso = ps_dg_fog_iso; // net522
        f.rain_scatter = std::clamp(env.rain_density, 0.f, 1.f) * ps_dg_fog_rain; // net525
        // net544: облака пыли от попаданий
        RImplementation.dg_dust_frame();
        if (RImplementation.m_dg_dust_count)
        {
            f.dust = RImplementation.m_dg_dust_rows;
            f.dust_count = RImplementation.m_dg_dust_count;
        }
        // net515: источники света кадра (снимок rp_light_vis)
        if (ps_dg_fog_lights > 0.f && !RImplementation.m_dg_fog_lights.empty())
        {
            f.lights = &RImplementation.m_dg_fog_lights[0].x;
            f.light_count = u32(RImplementation.m_dg_fog_lights.size() / 3);
            f.light_scale = ps_dg_fog_lights;
            if (ps_dg_fog_light_shadows && RImplementation.m_dg_fog_lsm_prev_n) // net526
            {
                f.lsm = RImplementation.m_dg_fog_lsm_mats;
                f.lsm_count = RImplementation.m_dg_fog_lsm_prev_n;
            }
        }
        if (ID3D11Resource* tex = dg::fog(f))
        {
            // поверхность (и вид) - только при смене текстуры (новая цель, пересоздание прохода)
            ID3DBaseTexture* cur = t_dg_fog->surface_get();
            if (cur != tex)
                t_dg_fog->surface_set(static_cast<ID3DBaseTexture*>(tex));
            _RELEASE(cur);
            g_dg_fog_ready = true;
            // net583: эпиполярные лучи кадра -> $user$dg_epi (сборка 1 и небо)
            g_dg_epi_ready = false;
            if (ID3D11Resource* epi = dg::epipolar_result(); epi && t_dg_epi._get())
            {
                ID3DBaseTexture* ce = t_dg_epi->surface_get();
                if (ce != epi)
                    t_dg_epi->surface_set(static_cast<ID3DBaseTexture*>(epi));
                _RELEASE(ce);
                g_dg_epi_ready = true;
            }
        }
        RCache.Invalidate();
    }
}
#endif

void CRenderTarget::phase_combine()
{
    ZoneScoped;
    PIX_EVENT(phase_combine);

    // net350 (B2.3): подфазы cb_* - маркер (RenderDoc, GPU: семья gpu_cb) и время ЦП (семья
    // rp_combine); код между ними - прежний, в том же порядке. Пропущенная подфаза (нет AO,
    // объёмного света, искажений, меню) не открывается - её работа не идёт вовсе.
    RPhaseSteps steps(RImplementation);

    //	TODO: DX11: Remove half pixel offset
    bool _menu_pp = RHost().OnRenderPPUI_query();

    u32 Offset = 0;
    Fvector2 p0, p1;

    //*** exposure-pipeline
    u32 gpu_id = RHost().Frame().dwFrame % HW.Caps.iGPUNumReal; // net431: по настоящему числу GPU
    {
        t_LUM_src->surface_set(rt_LUM_pool[gpu_id * 2 + 0]->pSurface);
        t_LUM_dest->surface_set(rt_LUM_pool[gpu_id * 2 + 1]->pSurface);
    }

#ifdef XR_RENDER_DG
    if (RImplementation.o.dg_gtao)
    {
        // net448: GTAO на Diligent - AO в rt_ssao_temp (сборка 1 читает s_occ); не вышло - AO 1
        steps.next("cb_ao");
        const auto& view = RHost().View();
        dg::GtaoInputs g;
        g.position = rt_Position->pSurface;
        g.normal = rt_Normal._get() ? rt_Normal->pSurface : nullptr;
        g.depth = rt_MSAADepth->pSurface; // net444: глубина сцены
        g.output = rt_ssao_temp->pSurface;
        g.proj[0] = view.mProject._11; // с дрожанием TAA - как у G-буфера
        g.proj[1] = view.mProject._22;
        g.proj[2] = view.mProject._31;
        g.proj[3] = view.mProject._32;
        g.gbuffer_opt = RImplementation.o.gbuffer_opt;
        g.radius = ps_dg_gtao_radius;
        g.power = ps_dg_gtao_power;
        g.quality = ps_dg_gtao_quality;
        g.frame = RHost().Frame().dwFrame;
        // net449: накопление по кадрам - те же прошлый кадр и векторы, что у TAA
        const auto& taa = RImplementation.taa();
        g.velocity = rt_Velocity._get() ? rt_Velocity->pSurface : nullptr;
        g.history = taa.on && taa.prev_valid && !taa.reset;
        if (g.history)
        {
            Fmatrix reproject;
            reproject.mul(taa.prev_viewproj, view.mInvView);
            std::memcpy(g.reproject, &reproject, sizeof(g.reproject));
        }
        g.blend = ps_dg_gtao_blend;
        if (!dg::gtao(g))
            RCache.ClearRT(rt_ssao_temp, Fcolor{1.f, 1.f, 1.f, 1.f});
        RCache.Invalidate(); // кэши состояний движка не знают, что ставил Diligent
    }
    // net491: объёмный туман - сетка фрокселей (Diligent compute) до сборки 1; сборка 1 берёт s_dg_fog
    // net520: туман считается после солнца (dg_fog_dispatch из rp_sun); здесь - если в этом кадре не было
    if (m_dg_fog_frame != RHost().Frame().dwFrame)
    {
        steps.next("cb_fog");
        dg_fog_dispatch();
    }
    // net539: таблица неба - здесь, до установки целей неба/сборки: проход Diligent (InvalidateState) снимает
    // привязанные цели, а кэш движка (RCache) о них «помнит» - перед небом весь кадр шёл мимо целей (чёрный экран)
    dg_sky_dispatch();
    // net503 (G4.1): трава на GPU - данные уровня и сверка с кэшем ЦП (раз в 2 с, r__detail_gpu)
    if (ps_r__detail_gpu && RImplementation.Details && !_menu_pp)
    {
        RImplementation.Details->dg_gpu_frame();
        RCache.Invalidate();
    }
#endif
    // net448: при GTAO DG ветки ниже пусты - флаги SSAO/HDAO сняты (CRender::create)
    if (s_hdao_cs || RImplementation.o.ssao_opt_data || RImplementation.o.ssao_blur_on)
        steps.next("cb_ao"); // затенение окружения: HDAO / SSAO / уменьшенные данные
    if (s_hdao_cs)
    {
        phase_hdao();
    }
    else
    {
        if (RImplementation.o.ssao_opt_data)
        {
            phase_downsamp();
            // phase_ssao();
        }
        else if (RImplementation.o.ssao_blur_on)
        {
            phase_ssao();
        }
    }

    steps.next("cb_sky"); // цели low/hi, небо и облака, трафарет, матрицы размытия в движении
    // low/hi RTs
    {
        // Clear to zero
        RCache.ClearRT(rt_Generic_0_r, {});
        RCache.ClearRT(rt_Generic_1_r, {});
        u_setrt(RCache, rt_Generic_0_r, rt_Generic_1_r, nullptr, rt_MSAADepth);
    }
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    BOOL split_the_scene_to_minimize_wait = FALSE;
    if (ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE))
        split_the_scene_to_minimize_wait = TRUE;

    // draw skybox
    if (1)
    {
        //	Moved to shader!
        // RCache.set_ColorWriteEnable					();
        //	Moved to shader!
        // RCache.set_Z(FALSE);
        RHost().Environment().RenderSky();

        //	Igor: Render clouds before compine without Z-test
        //	to avoid siluets. HOwever, it's a bit slower process.
        RHost().Environment().RenderClouds();

        //	Moved to shader!
        // RCache.set_Z(TRUE);
    }

    // if (RImplementation.o.bug)	{
    RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
    if (RImplementation.o.nvstencil)
    {
        u_stencil_optimize(RCache, CRenderTarget::SO_Combine);
        RCache.set_ColorWriteEnable();
    }
    //}

    // calc m-blur matrices
    Fmatrix m_previous, m_current;
    Fvector2 m_blur_scale;
    {
        static Fmatrix m_saved_viewproj;

        // (new-camera) -> (world) -> (old_viewproj)
        m_previous.mul(m_saved_viewproj, RHost().View().mInvView);
        m_current.set(RHost().View().mProject);
        m_saved_viewproj.set(RHost().View().mFullTransform);
        float scale = ps_r2_mblur / 2.f;
        m_blur_scale.set(scale, -scale).div(12.f);
    }

    // Draw full-screen quad textured with our scene image
    if (!_menu_pp)
    {
        steps.next("cb_combine1"); // освещение + G-буфер -> HDR, MSAA-выборки
        PIX_EVENT(combine_1);
        // Compute params
        EnvDescriptorData& envdesc = RHost().Environment().Descriptor();
        const float minamb = 0.001f;
        Fvector4 ambclr =
        {
            std::max(envdesc.ambient.x * 2.f, minamb),
            std::max(envdesc.ambient.y * 2.f, minamb),
            std::max(envdesc.ambient.z * 2.f, minamb),
            0
        };
        ambclr.mul(ps_r2_sun_lumscale_amb);

        Fvector4 envclr = envdesc.env_color;
        envclr.x *= 2 * ps_r2_sun_lumscale_hemi;
        envclr.y *= 2 * ps_r2_sun_lumscale_hemi;
        envclr.z *= 2 * ps_r2_sun_lumscale_hemi;

        Fvector4 fogclr = {envdesc.fog_color.x, envdesc.fog_color.y, envdesc.fog_color.z, 0};
        Fvector4 sunclr, sundir;

        float fSSAONoise = 2.0f;
        fSSAONoise *= tan(deg2rad(67.5f / 2.0f));
        fSSAONoise /= tan(deg2rad(RHost().View().fFOV / 2.0f));

        float fSSAOKernelSize = 150.0f;
        fSSAOKernelSize *= tan(deg2rad(67.5f / 2.0f));
        fSSAOKernelSize /= tan(deg2rad(RHost().View().fFOV / 2.0f));

        // sun-params
        {
            light* fuckingsun = (light*)RImplementation.Lights.sun._get();
            Fvector L_dir, L_clr;
            float L_spec;
            L_clr.set(fuckingsun->color.r, fuckingsun->color.g, fuckingsun->color.b);
            L_spec = u_diffuse2s(L_clr);
            RHost().View().mView.transform_dir(L_dir, fuckingsun->direction);
            L_dir.normalize();

            sunclr.set(L_clr.x, L_clr.y, L_clr.z, L_spec);
            sundir.set(L_dir.x, L_dir.y, L_dir.z, 0);
        }

        /*
        // Fill VB
        //float	_w					= float(RHost().Frame().dwWidth);
        //float	_h					= float(RHost().Frame().dwHeight);
        //p0.set						(.5f/_w, .5f/_h);
        //p1.set						((_w+.5f)/_w, (_h+.5f)/_h );
        //p0.set						(.5f/_w, .5f/_h);
        //p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

        // Fill vertex buffer
        Fvector4* pv				= (Fvector4*)	RImplementation.Vertex.Lock	(4,g_combine_VP->vb_stride,Offset);
        //pv->set						(hclip(EPS,		_w),	hclip(_h+EPS,	_h),	p0.x, p1.y);	pv++;
        //pv->set						(hclip(EPS,		_w),	hclip(EPS,		_h),	p0.x, p0.y);	pv++;
        //pv->set						(hclip(_w+EPS,	_w),	hclip(_h+EPS,	_h),	p1.x, p1.y);	pv++;
        //pv->set						(hclip(_w+EPS,	_w),	hclip(EPS,		_h),	p1.x, p0.y);	pv++;
        pv->set						(-1,	1,	0, 1);	pv++;
        pv->set						(-1,	-1,	0, 0);	pv++;
        pv->set						(1,		1,	1, 1);	pv++;
        pv->set						(1,		-1,	1, 0);	pv++;
        RImplementation.Vertex.Unlock		(4,g_combine_VP->vb_stride);
        */

        // Fill VB
        float scale_X = float(RHost().Frame().dwWidth) / float(TEX_jitter);
        float scale_Y = float(RHost().Frame().dwHeight) / float(TEX_jitter);

        // Fill vertex buffer
        FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(-1, 1, 0, 1, 0, 0, scale_Y);
        pv++;
        pv->set(-1, -1, 0, 0, 0, 0, 0);
        pv++;
        pv->set(1, 1, 1, 1, 0, scale_X, scale_Y);
        pv++;
        pv->set(1, -1, 1, 0, 0, scale_X, 0);
        pv++;
        RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

        // Draw
        RCache.set_Element(s_combine->E[0]);
        // RCache.set_Geometry			(g_combine_VP		);
        RCache.set_Geometry(g_combine);

        RCache.set_c("m_v2w", RHost().View().mInvView);
        RCache.set_c("L_ambient", ambclr);
#ifdef XR_RENDER_DG
        // net624: завеса капель у краёв крыш - вид -> карта дождя, сила, дождь сейчас, время, дальность; цвет, шаги
        {
            Fmatrix m_rain;
            m_rain.mul(g_dg_rain_proj, RHost().View().mInvView);
            RCache.set_c("m_dg_rain", m_rain);
            const bool on = g_dg_rain_valid && ps_dg_curtain > 0.f && g_dg_rain_now > 0.02f && ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF);
            RCache.set_c("dg_curtain", on ? ps_dg_curtain : 0.f, g_dg_rain_now, std::fmod(RHost().Frame().fTimeGlobal, 1000.f),
                std::max(ps_dg_curtain_dist, 1.f));
            RCache.set_c("dg_curtain2", fogclr.x, fogclr.y, fogclr.z, float(std::clamp(ps_dg_curtain_steps, 4, 64)));
        }
#endif

        RCache.set_c("Ldynamic_color", sunclr);
        RCache.set_c("Ldynamic_dir", sundir);

        RCache.set_c("env_color", envclr);
        RCache.set_c("fog_color", fogclr);

        RCache.set_c("ssao_noise_tile_factor", fSSAONoise);
        RCache.set_c("ssao_kernel_size", fSSAOKernelSize);

        if (!RImplementation.o.msaa)
            RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
        else
        {
            RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x01, 0x81, 0);
            RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
            if (RImplementation.o.msaa_opt)
            {
                RCache.set_Element(s_combine_msaa[0]->E[0]);
                RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x81, 0x81, 0);
                RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
            }
            else
            {
                for (u32 i = 0; i < RImplementation.o.msaa_samples; ++i)
                {
                    RCache.set_Element(s_combine_msaa[i]->E[0]);
                    RCache.StateManager.SetSampleMask(u32(1) << i);
                    RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x81, 0x81, 0);
                    RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
                }
                RCache.StateManager.SetSampleMask(0xffffffff);
            }
            RCache.set_Stencil(FALSE, D3DCMP_EQUAL, 0x01, 0xff, 0);
        }
    }

#ifdef XR_RENDER_DG
    // net478: SSR - отражения непрозрачного в экранном пространстве (G-буфер 2), до прозрачного и снимка TAA
    if (RImplementation.o.dg_gbuffer && ps_dg_ssr > 0.f && !_menu_pp)
    {
        steps.next("cb_ssr");
        const auto& view = RHost().View();
        dg::SsrInputs s;
        s.color = rt_Generic_0_r->pSurface;
        s.position = rt_Position->pSurface;
        s.normal = rt_Normal->pSurface;
        s.albedo = rt_Color->pSurface;
        s.proj[0] = view.mProject._11;
        s.proj[1] = view.mProject._22;
        s.proj[2] = view.mProject._31;
        s.proj[3] = view.mProject._32;
        s.strength = ps_dg_ssr;
        s.max_rough = ps_dg_ssr_rough;
        s.distance = ps_dg_ssr_dist;
        s.steps = float(ps_dg_ssr_steps);
        s.thickness = ps_dg_ssr_thick;
        s.rough0 = ps_dg_pbr_rough0;
        s.rough1 = ps_dg_pbr_rough1;
        s.metal = ps_dg_pbr ? ps_dg_pbr_metal : 0.f;
        s.debug = float(ps_dg_ssr_debug);
        s.gloss = ps_dg_ssr_gloss;
        s.wet = ps_dg_ssr_wet;
        s.wet_boost = ps_dg_ssr_wet_boost;
        s.glossy = ps_dg_ssr_glossy > 0.f; // net603
        s.glossy_bias = ps_dg_ssr_glossy;
        s.hiz = ps_dg_ssr_hiz != 0; // net604
        s.frame = RHost().Frame().dwFrame;
        if (dg::ssr(s))
            RCache.Invalidate();
    }
    // net480: снимок непрозрачного (с SSR) для воды - water.ps (прозрачное, рисуется в этот же кадр) ищет в нём
    // отражение лучом по rt_Position
    if (RImplementation.o.dg_gbuffer && ps_dg_ssr_water > 0.f && !_menu_pp && rt_dg_scene._get())
    {
        steps.next("cb_scene_copy");
        if (dg::blit(rt_Generic_0_r->pSurface, rt_dg_scene->pSurface))
            RCache.Invalidate();
    }
    // net442: кадр до прозрачного - маска реакции TAA
    if (RImplementation.taa().on && !_menu_pp && ps_dg_taa_reactive > 0.f)
    {
        if (dg::taa_opaque(rt_Generic_0_r->pSurface))
            RCache.Invalidate();
    }
#endif
    // Forward rendering
    steps.next("cb_forward"); // прозрачное: граф 1, порталы, сортированное, дождь, молнии, PP-UI
    {
        PIX_EVENT(Forward_rendering);
        u_setrt(RCache, rt_Generic_0_r, nullptr, nullptr, rt_MSAADepth); // LDR RT
        RCache.set_CullMode(CULL_CCW);
        RCache.set_Stencil(FALSE);
        RCache.set_ColorWriteEnable();
        //	TODO: DX11: CHeck this!
        // RHost().Environment().RenderClouds	();
        RImplementation.render_forward();
                    RHost().OnRenderPPUI_main(); // PP-UI
    }

    //	Igor: for volumetric lights
    //	combine light volume here
    if (m_bHasActiveVolumetric)
    {
        steps.next("cb_volumetric");
        phase_combine_volumetric();
    }

    // Perform blooming filter and distortion if needed
    steps.next("cb_bloom"); // резолв MSAA, bloom
    RCache.set_Stencil(FALSE);

    if (RImplementation.o.msaa)
    {
        // we need to resolve rt_Generic_1_r into rt_Generic_1
        rt_Generic_0_r->resolve_into(*rt_Generic_0);
        rt_Generic_1_r->resolve_into(*rt_Generic_1);
    }

#ifdef XR_RENDER_DG
    bool dg_upscaled = false; // net445: DLSS-SR уже вывел кадр в rt_Generic_0 (полный)
    // net437: TAA на Diligent - кадр (rt_Generic_0: LDR после прозрачного) копится с историей; до bloom и сборки
    if (RImplementation.taa().on && !_menu_pp)
    {
        steps.next("cb_taa");
        const auto& taa = RImplementation.taa();
        const auto& view = RHost().View();
        dg::TaaInputs t;
        t.color = rt_Generic_0_r->pSurface; // net444: кадр сцены (без MSAA и растяжки - тот же rt_Generic_0)
        t.position = rt_Position->pSurface;
        t.depth = rt_MSAADepth->pSurface; // net444: глубина сцены (без MSAA и растяжки - rt_Base_Depth)
        // net439; net457: dg_taa_velocity 0 - без своих векторов объектов (только камера) - разбор мерцания
        t.velocity = rt_Velocity._get() && ps_dg_taa_velocity ? rt_Velocity->pSurface : nullptr;
        // вид этого кадра -> мир -> отсечение прошлого (оба без дрожания: точка G-буфера от дрожания не зависит)
        Fmatrix reproject;
        reproject.mul(taa.prev_viewproj, view.mInvView);
        std::memcpy(t.reproject, &reproject, sizeof(t.reproject));
        t.proj[0] = view.mProject._11; // с дрожанием - луч неба через центр пикселя
        t.proj[1] = view.mProject._22;
        t.proj[2] = view.mProject._31;
        t.proj[3] = view.mProject._32;
        t.blend = ps_dg_taa_blend;
        t.reset = taa.reset;
        t.debug = ps_dg_taa_debug;
        t.reactive = ps_dg_taa_reactive; // net442
        t.sky_bias = ps_dg_dlss_sky; // net586
        t.clip_static = ps_dg_taa_clip; // net494
        t.antiflicker = ps_dg_taa_antiflicker;
        t.unjitter = ps_dg_taa_unjitter != 0; // net499
        // net500: луч для перепроекции - проекция без дрожания (taa.project), не View: на месте сдвиг ровно 0
        // (что бы ни стояло в View к этому шагу - худ и частицы её переставляют)
        const float proj_view[2] = {t.proj[2], t.proj[3]};
        if (t.unjitter)
        {
            t.proj[2] = taa.project._31;
            t.proj[3] = taa.project._32;
        }
        t.jitter[0] = taa.jitter[0]; // net443
        t.jitter[1] = taa.jitter[1];
        t.dlss_preset = ps_dg_dlss_preset;
        t.dlss_jitter = ps_dg_dlss_jitter;
        // net445: сцена ниже экрана - DLSS пишет сразу в полный rt_Generic_0 (иначе - DLAA на месте)
        if (RImplementation.dg_scaled())
            t.output = rt_Generic_0->pSurface;
        t.dlss_mode = ps_dg_dlss_mode;
        std::memcpy(t.hud_proj, taa.hud_proj, sizeof(t.hud_proj)); // net447
        if (ps_dg_taa_debug && RHost().Frame().dwFrame % 120 == 0)
        {
            // net437: проверка перепроекции на ЦП - точка вида (2, 1, 10): там же, где сейчас (без дрожания)?
            const Fvector pv = {2.f, 1.f, 10.f};
            Fvector4 now, was;
            taa.project.transform(now, pv);
            reproject.transform(was, pv);
            Msg("~ dg: taa proj: view _31 %.6f _32 %.6f | unjittered _31 %.6f _32 %.6f | jitter expects %+.6f %+.6f",
                proj_view[0], proj_view[1], taa.project._31, taa.project._32,
                2.f * taa.jitter[0] / float(RHost().Frame().dwWidth), -2.f * taa.jitter[1] / float(RHost().Frame().dwHeight)); // net500
            Msg("~ dg: taa check: now ndc (%.4f, %.4f) w %.3f | prev ndc (%.4f, %.4f) w %.3f | jitter (%.3f, %.3f)%s",
                now.x / now.w, now.y / now.w, now.w, was.x / was.w, was.y / was.w, was.w, taa.jitter[0], taa.jitter[1],
                taa.reset ? " reset" : "");
            for (int r = 0; r < 4; ++r)
                Msg("~ dg: taa reproject[%d] = %.4f %.4f %.4f %.4f | project[%d] = %.4f %.4f %.4f %.4f", r,
                    reproject.m[r][0], reproject.m[r][1], reproject.m[r][2], reproject.m[r][3], r, taa.project.m[r][0],
                    taa.project.m[r][1], taa.project.m[r][2], taa.project.m[r][3]);
        }
        // net443: dg_dlss 1 - DLAA (NGX); нет - TAA DG
        if (ps_dg_dlss && dg::dlss(t))
        {
            dg_upscaled = t.output != nullptr;
            RImplementation.taa_done();
            RCache.Invalidate();
        }
        else if (ps_dg_taa_pass && dg::taa(t)) // net457: dg_taa_pass 0 - всё TAA, кроме самого прохода (разбор)
        {
            RImplementation.taa_done();
            RCache.Invalidate(); // кэши состояний движка не знают, что ставил Diligent
        }
        steps.next("cb_bloom");
    }
#endif
#ifdef XR_RENDER_DG
    // net444: сцена в своём разрешении - растянуть до полного (кадр и источник bloom); дальше - полное
    if (RImplementation.dg_scaled())
    {
        steps.next("cb_upscale");
        if (!dg_upscaled) // net445: после DLSS-SR кадр уже полный
            dg::blit(rt_Generic_0_r->pSurface, rt_Generic_0->pSurface);
        dg::blit(rt_Generic_1_r->pSurface, rt_Generic_1->pSurface);
        RImplementation.dg_scene_frame(false);
        RCache.Invalidate();
        steps.next("cb_bloom");
    }
#endif
    // for msaa we need a resolved color buffer - Holger
    phase_bloom(); // HDR RT invalidated here

    // RImplementation.rmNormal();
    // u_setrt(rt_Generic_1,0,0,get_base_zb());

    // Distortion filter
    auto& dsgraph = RImplementation.get_imm_context();
    BOOL bDistort = RImplementation.o.distortion_enabled; // This can be modified
    {
        if ((0 == dsgraph.mapDistort.size()) && !_menu_pp)
            bDistort = FALSE;
        if (bDistort)
        {
            steps.next("cb_distort");
            PIX_EVENT(render_distort_objects);
            u_setrt(RCache, rt_Generic_1_r, nullptr, nullptr, rt_MSAADepth); // Now RT is a distortion mask
            RCache.ClearRT(rt_Generic_1_r, color_rgba(127, 127, 0, 127));
            RCache.set_CullMode(CULL_CCW);
            RCache.set_Stencil(FALSE);
            RCache.set_ColorWriteEnable();
#ifdef XR_RENDER_DG
            // net444: маска искажений - по глубине сцены, в её разрешении; затем растянуть
            if (RImplementation.dg_scaled())
                RImplementation.dg_scene_frame(true);
#endif
            dsgraph.render_distort();
#ifdef XR_RENDER_DG
            if (RImplementation.dg_scaled())
            {
                RImplementation.dg_scene_frame(false);
                dg::blit(rt_Generic_1_r->pSurface, rt_Generic_1->pSurface);
                RCache.Invalidate();
            }
#endif
        }
    }

    RCache.set_Stencil(FALSE);

    steps.next("cb_combine2"); // итоговая сборка: AA, размытие в движении, DOF, искажения
    // PP enabled ?
    //	Render to RT texture to be able to copy RT even in windowed mode.
    BOOL PP_Complex = u_need_PP();
    if (_menu_pp)
        PP_Complex = FALSE;

    // HOLGER - HACK
    PP_Complex = TRUE;

    // Combine everything + perform AA
#ifdef XR_RENDER_DG
    if (RImplementation.o.msaa || RImplementation.dg_scaled()) // net444: rt_Color - цель сцены, итог - в rt_Generic
#else
    if (RImplementation.o.msaa)
#endif
    {
        if (PP_Complex)
            u_setrt(RCache, rt_Generic, nullptr, nullptr, rt_Base_Depth); // LDR RT
        else
            u_setrt(RCache, RHost().Frame().dwWidth, RHost().Frame().dwHeight, get_base_rt(), 0, 0, get_base_zb());
    }
    else
    {
        if (PP_Complex)
            u_setrt(RCache, rt_Color, nullptr, nullptr, rt_Base_Depth); // LDR RT
        else
            u_setrt(RCache, RHost().Frame().dwWidth, RHost().Frame().dwHeight, get_base_rt(), 0, 0, get_base_zb());
    }
    //. u_setrt				( RHost().Frame().dwWidth,RHost().Frame().dwHeight, get_base_rt(), NULL, NULL, get_base_zb());
    RCache.set_CullMode(CULL_NONE);
    RCache.set_Stencil(FALSE);

    if (1)
    {
        PIX_EVENT(combine_2);

        struct v_aa
        {
            Fvector4 p;
            Fvector2 uv0;
            Fvector2 uv1;
            Fvector2 uv2;
            Fvector2 uv3;
            Fvector2 uv4;
            Fvector4 uv5;
            Fvector4 uv6;
        };

        float _w = float(RHost().Frame().dwWidth);
        float _h = float(RHost().Frame().dwHeight);
        float ddw = 1.f / _w;
        float ddh = 1.f / _h;
        p0.set(.5f / _w, .5f / _h);
        p1.set((_w + .5f) / _w, (_h + .5f) / _h);

        // Fill vertex buffer
        v_aa* pv = (v_aa*)RImplementation.Vertex.Lock(4, g_aa_AA->vb_stride, Offset);
        pv->p.set(EPS, float(_h + EPS), EPS, 1.f);
        pv->uv0.set(p0.x, p1.y);
        pv->uv1.set(p0.x - ddw, p1.y - ddh);
        pv->uv2.set(p0.x + ddw, p1.y + ddh);
        pv->uv3.set(p0.x + ddw, p1.y - ddh);
        pv->uv4.set(p0.x - ddw, p1.y + ddh);
        pv->uv5.set(p0.x - ddw, p1.y, p1.y, p0.x + ddw);
        pv->uv6.set(p0.x, p1.y - ddh, p1.y + ddh, p0.x);
        pv++;
        pv->p.set(EPS, EPS, EPS, 1.f);
        pv->uv0.set(p0.x, p0.y);
        pv->uv1.set(p0.x - ddw, p0.y - ddh);
        pv->uv2.set(p0.x + ddw, p0.y + ddh);
        pv->uv3.set(p0.x + ddw, p0.y - ddh);
        pv->uv4.set(p0.x - ddw, p0.y + ddh);
        pv->uv5.set(p0.x - ddw, p0.y, p0.y, p0.x + ddw);
        pv->uv6.set(p0.x, p0.y - ddh, p0.y + ddh, p0.x);
        pv++;
        pv->p.set(float(_w + EPS), float(_h + EPS), EPS, 1.f);
        pv->uv0.set(p1.x, p1.y);
        pv->uv1.set(p1.x - ddw, p1.y - ddh);
        pv->uv2.set(p1.x + ddw, p1.y + ddh);
        pv->uv3.set(p1.x + ddw, p1.y - ddh);
        pv->uv4.set(p1.x - ddw, p1.y + ddh);
        pv->uv5.set(p1.x - ddw, p1.y, p1.y, p1.x + ddw);
        pv->uv6.set(p1.x, p1.y - ddh, p1.y + ddh, p1.x);
        pv++;
        pv->p.set(float(_w + EPS), EPS, EPS, 1.f);
        pv->uv0.set(p1.x, p0.y);
        pv->uv1.set(p1.x - ddw, p0.y - ddh);
        pv->uv2.set(p1.x + ddw, p0.y + ddh);
        pv->uv3.set(p1.x + ddw, p0.y - ddh);
        pv->uv4.set(p1.x - ddw, p0.y + ddh);
        pv->uv5.set(p1.x - ddw, p0.y, p0.y, p1.x + ddw);
        pv->uv6.set(p1.x, p0.y - ddh, p0.y + ddh, p1.x);
        pv++;
        RImplementation.Vertex.Unlock(4, g_aa_AA->vb_stride);

        //	Set up variable
        Fvector2 vDofKernel;
        vDofKernel.set(0.5f / RHost().Frame().dwWidth, 0.5f / RHost().Frame().dwHeight);
        vDofKernel.mul(ps_r2_dof_kernel_size);

        // Draw COLOR
        if (!RImplementation.o.msaa)
        {
            if (ps_r2_ls_flags.test(R2FLAG_AA))
                RCache.set_Element(s_combine->E[bDistort ? 3 : 1]); // look at blender_combine.cpp
            else
                RCache.set_Element(s_combine->E[bDistort ? 4 : 2]); // look at blender_combine.cpp
        }
        else
        {
            if (ps_r2_ls_flags.test(R2FLAG_AA))
                RCache.set_Element(s_combine_msaa[0]->E[bDistort ? 3 : 1]); // look at blender_combine.cpp
            else
                RCache.set_Element(s_combine_msaa[0]->E[bDistort ? 4 : 2]); // look at blender_combine.cpp
        }
        RCache.set_c("e_barrier", ps_r2_aa_barier.x, ps_r2_aa_barier.y, ps_r2_aa_barier.z, 0.f);
        RCache.set_c("e_weights", ps_r2_aa_weight.x, ps_r2_aa_weight.y, ps_r2_aa_weight.z, 0.f);
        RCache.set_c("e_kernel", ps_r2_aa_kernel, ps_r2_aa_kernel, ps_r2_aa_kernel, 0.f);
        RCache.set_c("m_current", m_current);
        RCache.set_c("m_previous", m_previous);
        RCache.set_c("m_blur", m_blur_scale.x, m_blur_scale.y, 0.f, 0.f);
        Fvector3 dof;
        RHost().GetCurrentDof(dof);
        RCache.set_c("dof_params", dof.x, dof.y, dof.z, ps_r2_dof_sky);
        //.		RCache.set_c				("dof_params",	ps_r2_dof.x, ps_r2_dof.y, ps_r2_dof.z, ps_r2_dof_sky);
        RCache.set_c("dof_kernel", vDofKernel.x, vDofKernel.y, ps_r2_dof_kernel_size, 0.f);

        RCache.set_Geometry(g_aa_AA);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
    RCache.set_Stencil(FALSE);

    //	if FP16-BLEND !not! supported - draw flares here, overwise they are already in the bloom target
    /* if (!RImplementation.o.fp16_blend)*/
    steps.next("cb_flares");
    {
        // net350: в блоке - иначе метка LENS_FLARES оставалась открытой до конца функции и
        // накрывала следующие подфазы (аннотации D3D - стек)
        PIX_EVENT(LENS_FLARES);
        RHost().Environment().RenderFlares(); // lens-flares
    }

    //	PP-if required
    if (PP_Complex)
    {
        steps.next("cb_pp"); // постобработка
        PIX_EVENT(phase_pp);
        phase_pp();
    }
    steps.end();

    //	Re-adapt luminance
    RCache.set_Stencil(FALSE);

    //*** exposure-pipeline-clear
    {
        std::swap(rt_LUM_pool[gpu_id * 2 + 0], rt_LUM_pool[gpu_id * 2 + 1]);
        t_LUM_src->surface_set(NULL);
        t_LUM_dest->surface_set(NULL);
    }

#ifdef DEBUG
    RCache.set_CullMode(CULL_CCW);
    static xr_vector<Fplane> saved_dbg_planes;
    if (RHost().DebugEnabled())
        saved_dbg_planes = dbg_planes;
    else
        dbg_planes = saved_dbg_planes;
    if (1)
        for (u32 it = 0; it < dbg_planes.size(); it++)
        {
            Fplane& P = dbg_planes[it];
            Fvector zero;
            zero.mul(P.n, P.d);

            Fvector L_dir, L_up = P.n, L_right;
            L_dir.set(0, 0, 1);
            if (_abs(L_up.dotproduct(L_dir)) > .99f)
                L_dir.set(1, 0, 0);
            L_right.crossproduct(L_up, L_dir);
            L_right.normalize();
            L_dir.crossproduct(L_right, L_up);
            L_dir.normalize();

            Fvector p0, p1, p2, p3;
            float sz = 100.f;
            p0.mad(zero, L_right, sz).mad(L_dir, sz);
            p1.mad(zero, L_right, sz).mad(L_dir, -sz);
            p2.mad(zero, L_right, -sz).mad(L_dir, -sz);
            p3.mad(zero, L_right, -sz).mad(L_dir, +sz);
            RCache.dbg_DrawTRI(Fidentity, p0, p1, p2, 0xffffffff);
            RCache.dbg_DrawTRI(Fidentity, p2, p3, p0, 0xffffffff);
        }

    static xr_vector<dbg_line_t> saved_dbg_lines;
    if (RHost().DebugEnabled())
        saved_dbg_lines = dbg_lines;
    else
        dbg_lines = saved_dbg_lines;
    if (1)
        for (u32 it = 0; it < dbg_lines.size(); it++)
        {
            RCache.dbg_DrawLINE(Fidentity, dbg_lines[it].P0, dbg_lines[it].P1, dbg_lines[it].color);
        }
#endif

// ********************* Debug
/*
if (0)		{
    u32		C					= color_rgba	(255,255,255,255);
    float	_w					= float(RHost().Frame().dwWidth)/3;
    float	_h					= float(RHost().Frame().dwHeight)/3;

    // draw light-spheres
#ifdef DEBUG
    if (0) for (u32 it=0; it<dbg_spheres.size(); it++)
    {
        Fsphere				S	= dbg_spheres[it].first;
        Fmatrix				M;
        u32				ccc		= dbg_spheres[it].second.get();
        M.scale					(S.R,S.R,S.R);
        M.translate_over		(S.P);
        RCache.dbg_DrawEllipse	(M,ccc);
        RCache.dbg_DrawAABB		(S.P,.05f,.05f,.05f,ccc);
    }
#endif
    // Draw quater-screen quad textured with our direct-shadow-map-image
    if (1)
    {
        u32							IX=0,IY=1;
        p0.set						(.5f/_w, .5f/_h);
        p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

        // Fill vertex buffer
        FVF::TL* pv					= (FVF::TL*) RImplementation.Vertex.Lock	(4,g_combine->vb_stride,Offset);
        pv->set						((IX+0)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p0.x, p1.y);	pv++;
        pv->set						((IX+0)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p0.x, p0.y);	pv++;
        pv->set						((IX+1)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p1.x, p1.y);	pv++;
        pv->set						((IX+1)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p1.x, p0.y);	pv++;
        RImplementation.Vertex.Unlock		(4,g_combine->vb_stride);

        // Draw COLOR
        RCache.set_Shader			(s_combine_dbg_0);
        RCache.set_Geometry			(g_combine);
        RCache.Render				(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
    }

    // Draw quater-screen quad textured with our accumulator
    if (0)
    {
        u32							IX=1,IY=1;
        p0.set						(.5f/_w, .5f/_h);
        p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

        // Fill vertex buffer
        FVF::TL* pv					= (FVF::TL*) RImplementation.Vertex.Lock	(4,g_combine->vb_stride,Offset);
        pv->set						((IX+0)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p0.x, p1.y);	pv++;
        pv->set						((IX+0)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p0.x, p0.y);	pv++;
        pv->set						((IX+1)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p1.x, p1.y);	pv++;
        pv->set						((IX+1)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p1.x, p0.y);	pv++;
        RImplementation.Vertex.Unlock		(4,g_combine->vb_stride);

        // Draw COLOR
        RCache.set_Shader			(s_combine_dbg_1);
        RCache.set_Geometry			(g_combine);
        RCache.Render				(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
    }
}
*/
#ifdef DEBUG
    dbg_spheres.clear();
    dbg_lines.clear();
    dbg_planes.clear();
#endif
}

void CRenderTarget::phase_wallmarks()
{
    // Targets
    RCache.set_RT(NULL, 2);
    RCache.set_RT(NULL, 1);
    u_setrt(RCache, rt_Color, nullptr, nullptr, rt_MSAADepth);
    // Stencil	- draw only where stencil >= 0x1
    RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00);
    RCache.set_CullMode(CULL_CCW);
    RCache.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
}

void CRenderTarget::phase_combine_volumetric()
{
    PIX_EVENT(phase_combine_volumetric);
    u32 Offset = 0;

    //	TODO: DX11: Remove half pixel offset here
    u_setrt(RCache, rt_Generic_0_r, rt_Generic_1_r, nullptr, rt_MSAADepth);

    //	Sets limits to both render targets
    RCache.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    {
        // Fill VB
        float scale_X = float(RHost().Frame().dwWidth) / float(TEX_jitter);
        float scale_Y = float(RHost().Frame().dwHeight) / float(TEX_jitter);

        // Fill vertex buffer
        FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
        pv->set(-1, 1, 0, 1, 0, 0, scale_Y);
        pv++;
        pv->set(-1, -1, 0, 0, 0, 0, 0);
        pv++;
        pv->set(1, 1, 1, 1, 0, scale_X, scale_Y);
        pv++;
        pv->set(1, -1, 1, 0, 0, scale_X, 0);
        pv++;
        RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

        // Draw
        RCache.set_Element(s_combine_volumetric->E[0]);
        // RCache.set_Geometry			(g_combine_VP		);
        RCache.set_Geometry(g_combine);
        RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    }
    RCache.set_ColorWriteEnable();
}
} // namespace xray::render::RENDER_NAMESPACE
