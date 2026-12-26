#include "stdafx.h"
#include "Core/xrCore/frame_census.h" // net879
#include "Engine/Render/xrRender/dxEnvironmentRender.h"
#include "Engine/Render/xrRender/dg/dg_passes.h" // net437: TAA на Diligent
#include "Engine/Render/xrRender/dg/dg_daylight.h" // mm15: свет дня под облачностью
#include "Engine/Render/xrRender/lw_draw.h" // mm19: проверочный вид мира лучами
#include "Engine/Render/xrRender/DetailManager.h" // net503
#include "Core/xrCore/Threading/TaskManager.hpp" // net635: зонды в фоне
#include "Engine/xrEngine/materials/GameMtlLib.h" // net643: вода (flLiquid) - дымка над водой
#include <shared_mutex> // net685
#include <fstream> // net685
#include <memory>
#include "Core/xrCore/resources/Resources.h" // net921: запись кэша альбедо - фоном

#define STENCIL_CULL 0

namespace xray::render::RENDER_NAMESPACE
{

float hclip(float v, float dim) { return 2.f * v / dim - 1.f; }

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

// net643: карта воды для дымки над водой - 64 x 64 ячейки по 4 м вокруг камеры (256 x 256 м). Ячейка - 4 луча вниз по
// статике (в четвертях ячейки, с высоты камеры + 150 м); попадание в жидкий материал (flLiquid) - вода: доля лучей
// (покрытие) и высота поверхности. Хранится покрытие и высота x покрытие (билинейная выборка у берега верна).
// Кэш по ячейкам мира, новых - не больше бюджета за кадр (ближние первыми). Основной поток
namespace
{
constexpr int kWaW = 64;
constexpr float kWaCell = 4.f;
struct WaterGrid
{
    const void* model{};
    xr_unordered_map<u64, Fvector2> cache; // x - покрытие, y - высота x покрытие
    xr_vector<Ivector2> order;
    float data[kWaW * kWaW * 2]{};
    Fvector2 origin{};
    xrXRC xrc{"dg fog water"};
};
WaterGrid g_water;

// net737: силовые поля кадра (тела, аномалии) - забираются один раз за кадр: туман (D1) и частицы (A2)
float g_dg_fields[32 * 12];
u32 g_dg_field_n{};
u32 g_dg_field_frame{~0u};
u32 dg_fields_frame()
{
    const u32 fr = RHost().Frame().dwFrame;
    if (fr != g_dg_field_frame)
    {
        g_dg_field_frame = fr;
        g_dg_field_n = RImplementation.dg_field_take(g_dg_fields, 32);
    }
    return g_dg_field_n;
}

Fvector2 water_probe(const CDB::MODEL* model, float cx, float cz, float top)
{
    static const Fvector2 offs[4] = {{0.25f, 0.25f}, {0.75f, 0.25f}, {0.25f, 0.75f}, {0.75f, 0.75f}};
    const Fvector down{0.f, -1.f, 0.f};
    float cov = 0.f, h = 0.f;
    for (const Fvector2& o : offs)
    {
        const Fvector p{cx + (o.x - 0.5f) * kWaCell, top, cz + (o.y - 0.5f) * kWaCell};
        g_water.xrc.ray_query(CDB::OPT_ONLYNEAREST, model, p, down, 400.f);
        if (!g_water.xrc.r_count())
            continue;
        const CDB::RESULT& r = *g_water.xrc.r_begin();
        const SGameMtl* m = GMLib.GetMaterialByIdx(u16(r.material));
        if (m && m->Flags.test(SGameMtl::flLiquid))
        {
            cov += 0.25f;
            h += 0.25f * (top - r.range);
        }
    }
    return {cov, h};
}

const float* water_update(const Fvector& cam, u32 budget)
{
    const CDB::MODEL* model = RHost().ObjectSpace().GetStaticModel();
    if (!model)
        return nullptr;
    if (model != g_water.model || g_water.cache.size() > 200000)
    {
        g_water.model = model;
        g_water.cache.clear();
    }
    if (g_water.order.empty())
    {
        for (int z = 0; z < kWaW; ++z)
            for (int x = 0; x < kWaW; ++x)
                g_water.order.push_back({x, z});
        std::sort(g_water.order.begin(), g_water.order.end(), [](const Ivector2& a, const Ivector2& b) {
            const int da = (a.x - kWaW / 2) * (a.x - kWaW / 2) + (a.y - kWaW / 2) * (a.y - kWaW / 2);
            const int db = (b.x - kWaW / 2) * (b.x - kWaW / 2) + (b.y - kWaW / 2) * (b.y - kWaW / 2);
            return da < db;
        });
    }
    const int cx = iFloor(cam.x / kWaCell) - kWaW / 2;
    const int cz = iFloor(cam.z / kWaCell) - kWaW / 2;
    g_water.origin.set(float(cx) * kWaCell, float(cz) * kWaCell);
    for (const Ivector2& o : g_water.order)
    {
        const int wx = cx + o.x, wz = cz + o.y;
        const u64 key = (u64(u32(wx + (1 << 30))) << 32) | u64(u32(wz + (1 << 30)));
        Fvector2 v{0.f, 0.f};
        if (const auto it = g_water.cache.find(key); it != g_water.cache.end())
            v = it->second;
        else if (budget)
        {
            --budget;
            v = water_probe(model, (float(wx) + 0.5f) * kWaCell, (float(wz) + 0.5f) * kWaCell, cam.y + 150.f);
            g_water.cache.emplace(key, v);
        }
        const int i = (o.y * kWaW + o.x) * 2;
        g_water.data[i] = v.x;
        g_water.data[i + 1] = v.y;
    }
    return g_water.data;
}
} // namespace

// net632: зонды отражённого света - сетка 24 x 10 x 24 через 2 м вокруг камеры (48 x 20 x 48 м). Зонд - 16 лучей по
// сфере (Фибоначчи) по статике на 40 м; попадание в лицевую сторону - точка стены: солнце (N.L x луч тени к солнцу)
// и небо (луч от стены вверх по нормали) x альбедо стен. Хранится передача (без цвета): a = среднее, b = 2 x
// среднее(L x dir) - освещённость по нормали n = a + dot(b, n) (SH L1, косинус); цвета солнца и неба - в шейдере
// каждый кадр (погода, молния). Промах - небо, его уже даёт hemi. Больше четверти лучей в изнанку - зонд в стене
// (негоден). Кэш по ячейкам мира; новые - в пределах бюджета за кадр (ближние первыми), остаток бюджета - на
// пересчёт устаревших (солнце сдвинулось > 2°, другое альбедо). Основной поток
// net633: + источники (лампы, костры, аномалии): в точке попадания - свет источника (затухание как accum_omni,
// конус прожектора, луч видимости до источника) x альбедо - готовый цвет (a.rgb, b по яркости). Источник входит в
// зонды, когда простоял на месте 1,5 с (фонарик в руках, пока идёшь - нет, его даёт SSGI); цвет - среднее за ~1 с
// (мерцание костра и аномалий не пересчитывает зонды), заметная смена (> 25 %), сдвиг, выключение - зонды в радиусе
// источника + 6 м помечаются к пересчёту (первыми, до сдвига солнца)
// net635: лучи зондов - в фоновой задаче (TaskScheduler): основной поток выбирает зонды к расчёту (до бюджета),
// снимает копию источников и запускает задачу; в следующих кадрах, когда она готова, вливает итог в кэш и
// запускает следующую. В основном потоке остаются выбор, источники и заливка сетки
// net637: два каскада - ближний 24 x 10 x 24 через 2 м (48 x 20 x 48 м) и дальний той же сетки через 6 м
// (144 x 60 x 144 м, лучи 80 м): вдали свет зондов есть, ближний плавно переходит в дальний на последних 4
// ячейках (8 м), дальний гаснет на последних 2 (12 м). В текстурах каскады друг над другом по высоте
constexpr int kPrW = 24, kPrH = 10, kPrRays = 16, kPrLights = 8, kPrCas = 2;
constexpr float kPrLightReach = 6.f;
constexpr float kPrSteps[kPrCas] = {2.f, 6.f};
constexpr float kPrRange[kPrCas] = {40.f, 80.f};
constexpr int kPrN = kPrW * kPrH * kPrW * kPrCas;
struct ProbeTodo // net637
{
    u64 key;
    Fvector c;
    float range;
};
struct ProbeEntry
{
    float tint[4]; // net685: rgb - оттенок отражённого (альбедо / яркость), w - средняя яркость альбедо стен
    // net689: видимость (окружение E3); net690: дальность каждого из 16 лучей зонда (было - среднее по 6 сторонам: в
    // стороне с проёмом среднее уходило за стену, видео 07.10 20:40 - «протечки на расстоянии»)
    float vis[kPrRays];
    float sun[4];
    float sky[4];
    float la[4]; // net633: свет источников - a.rgb
    float lb[4]; // net633: b.xyz (по яркости), w - яркость a
    float info[2];
    Fvector to_sun;
    float albedo;
    bool light_stale;
    u32 mark; // net635: кадр последней пометки источником (пометка во время задачи не теряется)
    // net636: показ - плавно к расчёту (sun, sky, la, lb подряд), fade - проявление нового (0..1), pending - в задаче
    float show[20 + kPrRays]; // net685: + tint; net689/690: + дальности лучей
    float fade;
    bool pending;
    bool anim; // net638: цель сменилась - показ ещё перетекает
};
struct ProbeLight // net633: источник, вошедший в зонды
{
    Fvector pos, dir;
    float range, cos_half; // cos_half -2 - точечный
    Fvector color; // запечённый (среднее)
};
struct ProbeTrack // net633: наблюдение за источником
{
    Fvector pos, dir;
    float range{}, cos_half{-2.f};
    Fvector ema{}, baked{};
    float still{};
    bool in{}; // в зондах
    u32 seen{};
};
struct ProbeJob // net635: фоновый расчёт зондов
{
    xr_vector<ProbeTodo> todo;
    xr_vector<ProbeEntry> out;
    xr_vector<ProbeLight> lights; // копия на момент запуска
    const CDB::MODEL* model{};
    Fvector to_sun{};
    float albedo{};
    float sign{1.f};
    u64 front{}, back{};
    u32 frame{}; // кадр запуска
    u32 relit{};
    float ms{};
    Task* task{};
    std::atomic_bool busy{};
    xrXRC xrc{"dg probe job"};
};
struct ProbeGrid
{
    const void* model{};
    xr_unordered_map<u64, ProbeEntry> cache;
    xr_vector<Ivector> order;
    float sun[kPrN * 4]{};
    float sky[kPrN * 4]{};
    float la[kPrN * 4]{};
    float lb[kPrN * 4]{};
    float tint[kPrN * 4]{}; // net685
    float vis0[kPrN * 4]{}, vis1[kPrN * 4]{}, vis2[kPrN * 4]{}, vis3[kPrN * 4]{}; // net689, net690
    float info[kPrN * 2]{};
    Fvector origin[kPrCas]{}; // net637: по каскадам
    Ivector corner[kPrCas]{{INT_MAX, 0, 0}, {INT_MAX, 0, 0}};
    // net638: зонды сетки по индексу текстуры - указатели в кэш (узлы unordered_map не переезжают); пересборка -
    // при сдвиге сетки и удалении из кэша. Выбор и заливка идут по ним, без поиска в кэше каждый кадр
    ProbeEntry* slot[kPrN]{};
    bool slots_dirty{true};
    Fvector dirs[kPrRays]{};
    float sign{1.f}; // лицевая сторона: dot(mknormal * sign, луч) < 0
    u64 front{}, back{};
    bool sign_checked{};
    u32 computed{};
    float ms{};
    float log_time{};
    xr_unordered_map<const void*, ProbeTrack> tracks; // net633
    xr_vector<ProbeLight> lights; // net633: вошедшие в зонды
    xr_vector<ISpatial*> spatial;
    u32 frame{};
    u32 relit{};
    float job_ms{}; // net635: время задачи (фон), пик
    Fvector prev_cam{}; // net636: скорость камеры - упреждение
    Fvector vel{};
    bool has_prev{};
    ProbeJob job;
};
ProbeGrid g_probe;

// net685: альбедо статики, выученное с экрана (окружение E1, dg_plan 3.5 - вместо захвата кубов). Точки G-буфера
// (dg::albedo_gather) -> луч от камеры по статике -> треугольник CDB, у него - среднее альбедо (линейное), у материала
// игры - тоже (запас для невиденных треугольников). Зонды берут альбедо треугольника в точке попадания луча: красная
// стена подсвечивает пол красным. Кэш - на диск по уровню (_appdata_/dg_cache), копится между запусками
struct AlbedoCell
{
    float r{}, g{}, b{};
    u32 n{};
};
constexpr u32 kAlbMtl = 1u << 14;
constexpr u32 kAlbRing = 8;
struct AlbedoFrame
{
    u32 tag{};
    Fvector cam{};
    float iv[12]{};
    float proj[4]{};
};
struct AlbedoLearn
{
    const CDB::MODEL* model{};
    xr_unordered_map<u32, AlbedoCell> tri;
    AlbedoCell mtl[kAlbMtl]{};
    std::shared_mutex lock; // фоновая задача зондов читает, основной поток пишет
    AlbedoFrame ring[kAlbRing]{};
    u32 tag{};
    u32 tested{}, matched{}, fresh{}, saved_count{};
    bool dirty{};
    float log_time{}, save_time{};
    string_path file{};
    xrXRC xrc{"dg albedo"};
};
AlbedoLearn g_alb;

Fvector albedo_at(const CDB::MODEL* model, u32 id, float fallback)
{
    Fvector a{fallback, fallback, fallback};
    if (ps_dg_albedo_learn <= 0 || g_alb.model != model || id >= model->get_tris_count())
        return a;
    {
        std::shared_lock lk(g_alb.lock);
        if (const auto it = g_alb.tri.find(id); it != g_alb.tri.end())
            a.set(it->second.r, it->second.g, it->second.b);
        else if (const AlbedoCell& m = g_alb.mtl[model->get_tris()[id].material]; m.n)
            a.set(m.r, m.g, m.b);
        else
            return a;
    }
    a.mul(ps_dg_albedo_gain);
    a.set(std::min(a.x, 0.95f), std::min(a.y, 0.95f), std::min(a.z, 0.95f));
    return a;
}

// net635: дождаться задачи (смена уровня, выгрузка) - модель статики не должна уйти из-под лучей
void probe_wait()
{
    if (g_probe.job.task && g_probe.job.busy.load(std::memory_order_acquire))
        TaskScheduler->Wait(*g_probe.job.task);
    g_probe.job.task = nullptr;
    g_probe.job.busy.store(false, std::memory_order_release);
}

u64 probe_key(int c, int wx, int wy, int wz) // net637: старший бит - каскад
{
    return (u64(c) << 63) | (u64(u32(wx + (1 << 20)) & 0x1fffff) << 42) | (u64(u32(wy + (1 << 20)) & 0x1fffff) << 21) |
        u64(u32(wz + (1 << 20)) & 0x1fffff);
}
Fvector probe_center(int c, int wx, int wy, int wz)
{
    const float st = kPrSteps[c];
    return Fvector{(float(wx) + 0.5f) * st, (float(wy) + 0.5f) * st, (float(wz) + 0.5f) * st};
}
int probe_index(int c, const Ivector& o) // net637: индекс в текстуре (каскады по высоте)
{
    return (o.z * kPrH * kPrCas + c * kPrH + o.y) * kPrW + o.x;
}

// net633: зонды в радиусе источника - к пересчёту
void probe_mark(const Fvector& p, float range, float reach = kPrLightReach) // net686: reach - запас (источник - 6 м)
{
    for (int c = 0; c < kPrCas; ++c)
    {
        const float st = kPrSteps[c];
        const float r = range + reach + (c ? st : 0.f);
        const int x0 = iFloor((p.x - r) / st), x1 = iFloor((p.x + r) / st);
        const int y0 = iFloor((p.y - r) / st), y1 = iFloor((p.y + r) / st);
        const int z0 = iFloor((p.z - r) / st), z1 = iFloor((p.z + r) / st);
        for (int x = x0; x <= x1; ++x)
            for (int y = y0; y <= y1; ++y)
                for (int z = z0; z <= z1; ++z)
                    if (const auto it = g_probe.cache.find(probe_key(c, x, y, z)); it != g_probe.cache.end())
                    {
                        it->second.light_stale = true;
                        it->second.mark = g_probe.frame;
                    }
    }
}

// net633: источники рядом с сеткой - наблюдение, вход в зонды и выход
void probe_lights_update(const Fvector& cam, bool on)
{
    ++g_probe.frame;
    const float dt = RHost().Frame().fTimeDelta;
    if (on)
    {
        const float st = kPrSteps[kPrCas - 1]; // net637: по дальнему каскаду
        const Fvector half{kPrW * st * 0.5f + 10.f, kPrH * st * 0.5f + 10.f, kPrW * st * 0.5f + 10.f};
        RHost().SpatialSpace().q_box(g_probe.spatial, 0, STYPE_LIGHTSOURCE, cam, half);
        for (ISpatial* s : g_probe.spatial)
        {
            light* L = (light*)s->dcast_Light();
            if (!L || !L->flags.bActive || L->flags.bHudMode || L->range < 0.5f)
                continue;
            if (L->flags.type == IRender_Light::DIRECT || L->flags.type == IRender_Light::REFLECTED)
                continue;
            const Fvector c{L->color.r, L->color.g, L->color.b};
            if (std::max(c.x, std::max(c.y, c.z)) < 0.01f)
                continue;
            const bool spot = L->flags.type == IRender_Light::SPOT;
            Fvector dir = L->direction;
            dir.normalize_safe();
            const auto [it, fresh] = g_probe.tracks.try_emplace(L);
            ProbeTrack& t = it->second;
            t.seen = g_probe.frame;
            if (fresh)
            {
                t.pos = L->position;
                t.dir = dir;
                t.range = L->range;
                t.ema = c;
            }
            const bool moved = t.pos.distance_to(L->position) > 0.2f || std::abs(t.range - L->range) > 0.1f * t.range ||
                (spot && t.dir.dotproduct(dir) < 0.995f);
            if (moved)
            {
                if (t.in)
                    probe_mark(t.pos, t.range);
                t.in = false;
                t.still = 0.f;
                t.pos = L->position;
                t.dir = dir;
                t.range = L->range;
            }
            else
                t.still += dt;
            t.cos_half = spot ? _cos(L->cone * 0.5f) : -2.f;
            t.ema.lerp(t.ema, c, std::min(dt, 1.f));
            const float lum = std::max(std::max(t.ema.x, t.ema.y), std::max(t.ema.z, 0.01f));
            if (!t.in && t.still >= 1.5f)
            {
                t.in = true;
                t.baked = t.ema;
                probe_mark(t.pos, t.range);
            }
            else if (t.in && (std::abs(t.ema.x - t.baked.x) + std::abs(t.ema.y - t.baked.y) +
                                 std::abs(t.ema.z - t.baked.z)) > 0.25f * lum * 3.f)
            {
                t.baked = t.ema;
                probe_mark(t.pos, t.range);
            }
        }
    }
    g_probe.lights.clear();
    for (auto it = g_probe.tracks.begin(); it != g_probe.tracks.end();)
    {
        ProbeTrack& t = it->second;
        if (t.seen != g_probe.frame) // выключен, убран или далеко
        {
            if (t.in)
                probe_mark(t.pos, t.range);
            it = g_probe.tracks.erase(it);
            continue;
        }
        if (t.in)
        {
            bool dup = false; // части точечного с тенью - один раз на позицию
            for (const ProbeLight& l : g_probe.lights)
                dup |= l.pos.similar(t.pos, 0.01f) && std::abs(l.range - t.range) < 0.01f;
            if (!dup)
                g_probe.lights.push_back({t.pos, t.dir, t.range, t.cos_half, t.baked});
        }
        ++it;
    }
}

ProbeEntry probe_compute(ProbeJob& j, const Fvector& c, float range)
{
    const CDB::MODEL* model = j.model;
    const Fvector& to_sun = j.to_sun;
    const float albedo = j.albedo;
    xrXRC& xrc = j.xrc;
    ProbeEntry e{};
    e.to_sun = to_sun;
    e.albedo = albedo;
    // net633: источники, достающие до зонда, - ярчайшие kPrLights
    const ProbeLight* near_l[kPrLights];
    float near_w[kPrLights];
    u32 nl = 0;
    for (const ProbeLight& l : j.lights)
    {
        const float d = l.pos.distance_to(c);
        if (d > l.range + std::max(kPrLightReach, range * 0.15f))
            continue;
        const float w = std::max(l.color.x, std::max(l.color.y, l.color.z)) * l.range / (d + 1.f);
        u32 k = nl < kPrLights ? nl++ : kPrLights;
        if (k == kPrLights)
        {
            u32 m = 0;
            for (u32 q = 1; q < kPrLights; ++q)
                if (near_w[q] < near_w[m])
                    m = q;
            if (near_w[m] >= w)
                continue;
            k = m;
        }
        near_l[k] = &l;
        near_w[k] = w;
    }
    u32 hits = 0, backs = 0;
    Fvector tint_n{}; // net685
    float tint_d = 0.f, alb_sum = 0.f;
    u32 ray_i = 0; // net690
    for (const Fvector& d : g_probe.dirs)
    {
        xrc.ray_query(CDB::OPT_ONLYNEAREST, model, c, d, range);
        e.vis[ray_i++] = xrc.r_count() ? xrc.r_begin()->range : range; // net690: дальность луча (промах - предел)
        if (!xrc.r_count())
            continue;
        const CDB::RESULT& r = *xrc.r_begin();
        const u32 tri_id = u32(r.id); // net685: r - до следующего ray_query
        Fvector N;
        N.mknormal(r.verts[0], r.verts[1], r.verts[2]);
        N.mul(j.sign);
        if (N.dotproduct(d) > 0.f)
        {
            ++backs;
            ++j.back;
            continue;
        }
        ++hits;
        ++j.front;
        Fvector hp;
        hp.mad(c, d, r.range).mad(N, 0.05f);
        // net685: альбедо стены в точке попадания - выученное с экрана (треугольник, материал) или dg_probe_albedo
        const Fvector alb = albedo_at(model, tri_id, albedo);
        const float al = std::max(0.3f * alb.x + 0.59f * alb.y + 0.11f * alb.z, 1e-3f);
        float ls = 0.f, lk = 0.f;
        if (const float ndl = N.dotproduct(to_sun); ndl > 0.f)
        {
            xrc.ray_query(CDB::OPT_ONLYFIRST, model, hp, to_sun, 300.f);
            if (!xrc.r_count())
                ls = al * ndl;
        }
        if (N.y > -0.5f)
        {
            Fvector up{N.x, N.y + 1.f, N.z};
            up.normalize_safe();
            xrc.ray_query(CDB::OPT_ONLYFIRST, model, hp, up, 60.f);
            if (!xrc.r_count())
                lk = al * (0.5f + 0.5f * N.y); // доля неба над стеной (горизонт - половина)
        }
        e.sun[0] += ls;
        e.sky[0] += lk;
        {
            const float wr = (ls + lk) / al; // net685: вес попадания без альбедо - для оттенка
            tint_n.mad(alb, wr);
            tint_d += wr * al;
            alb_sum += al;
        }
        for (int k = 0; k < 3; ++k)
        {
            e.sun[1 + k] += ls * d[k];
            e.sky[1 + k] += lk * d[k];
        }
        // net633: источники в точке попадания
        Fvector lc{};
        for (u32 li = 0; li < nl; ++li)
        {
            const ProbeLight& l = *near_l[li];
            Fvector v;
            v.sub(l.pos, hp);
            const float d2 = v.square_magnitude();
            const float r2 = l.range * l.range;
            if (d2 >= r2 || d2 < 1e-4f)
                continue;
            const float dl = _sqrt(d2);
            v.div(dl);
            const float ndl = N.dotproduct(v);
            if (ndl <= 0.f)
                continue;
            float k = (1.f - d2 / r2) * ndl * al; // net685: альбедо в точке
            if (l.cos_half > -1.5f)
            {
                const float cs = -v.dotproduct(l.dir);
                k *= std::clamp((cs - l.cos_half) / std::max(1.f - l.cos_half, 0.05f) * 4.f, 0.f, 1.f);
            }
            if (k < 1e-3f)
                continue;
            if (dl > 0.4f) // луч к источнику; последние 0,3 м - мимо (абажур, плафон)
            {
                xrc.ray_query(CDB::OPT_ONLYFIRST, model, hp, v, dl - 0.3f);
                if (xrc.r_count())
                    continue;
            }
            lc.add(Fvector().set(l.color.x * alb.x, l.color.y * alb.y, l.color.z * alb.z).mul(k / al)); // net685: в цвете стены
        }
        const float lum = 0.3f * lc.x + 0.59f * lc.y + 0.11f * lc.z;
        e.la[0] += lc.x;
        e.la[1] += lc.y;
        e.la[2] += lc.z;
        e.lb[3] += lum;
        for (int k = 0; k < 3; ++k)
            e.lb[k] += lum * d[k];
    }
    constexpr float inv = 1.f / float(kPrRays);
    e.sun[0] *= inv;
    e.sky[0] *= inv;
    for (int k = 1; k < 4; ++k)
    {
        e.sun[k] *= 2.f * inv;
        e.sky[k] *= 2.f * inv;
    }
    for (int k = 0; k < 3; ++k)
    {
        e.la[k] *= inv;
        e.lb[k] *= 2.f * inv;
    }
    e.lb[3] *= inv;
    // net685: оттенок - альбедо стен, взвешенное светом (солнце, небо), к его яркости; без света - 1
    if (tint_d > 1e-5f)
        e.tint[0] = tint_n.x / tint_d, e.tint[1] = tint_n.y / tint_d, e.tint[2] = tint_n.z / tint_d;
    else
        e.tint[0] = e.tint[1] = e.tint[2] = 1.f;
    e.tint[3] = hits ? alb_sum / float(hits) : albedo;
    e.info[0] = backs * 4 > kPrRays ? 0.f : 1.f;
    e.info[1] = float(hits) * inv;
    return e;
}

// net685: кэш альбедо на диск - файл по уровню (число треугольников и вершин статики + первая вершина)
constexpr u32 kAlbMagic = 0x4C414744; // 'DGAL'
void albedo_file(const CDB::MODEL* model, string_path& out)
{
    const Fvector& v0 = model->get_verts_count() ? model->get_verts()[0] : Fvector{};
    u32 h = model->get_tris_count() * 2654435761u ^ model->get_verts_count();
    const u32* vb = reinterpret_cast<const u32*>(&v0);
    for (int k = 0; k < 3; ++k)
        h = (h ^ vb[k]) * 16777619u;
    string128 name;
    xr_sprintf(name, "dg_cache\\albedo_%u_%08x.bin", model->get_tris_count(), h);
    FS.update_path(out, "$app_data_root$", name, false);
}
// net921: снимок - в память на главном потоке (под чтением), запись файла - на фоновом потоке xrResources. Было: раз в
// 60 с ~сотни тысяч мелких write прямо в кадре под замком - пики 50–70 мс `cb_probe:albedo_frame` (прогон net919)
void albedo_save(bool sync = false)
{
    if (!g_alb.model || !g_alb.dirty || !g_alb.file[0])
        return;
    auto buf = std::make_shared<std::vector<char>>();
    u32 saved = 0;
    {
        std::shared_lock lk(g_alb.lock);
        u32 nm = 0;
        for (const AlbedoCell& m : g_alb.mtl)
            nm += m.n ? 1 : 0;
        const u32 head[4] = {kAlbMagic, 1u, u32(g_alb.tri.size()), nm};
        buf->reserve(sizeof(head) + (g_alb.tri.size() + nm) * (4 + sizeof(AlbedoCell)));
        const auto put = [&](const void* p, size_t n) {
            const char* c = static_cast<const char*>(p);
            buf->insert(buf->end(), c, c + n);
        };
        put(head, sizeof(head));
        for (const auto& [id, c] : g_alb.tri)
        {
            put(&id, 4);
            put(&c, sizeof(AlbedoCell));
        }
        for (u32 k = 0; k < kAlbMtl; ++k)
            if (g_alb.mtl[k].n)
            {
                put(&k, 4);
                put(&g_alb.mtl[k], sizeof(AlbedoCell));
            }
        saved = u32(g_alb.tri.size());
    }
    g_alb.dirty = false;
    g_alb.saved_count = saved;
    std::string path = g_alb.file;
    VerifyPath(path.c_str());
    auto write = [buf, path] {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (f)
            f.write(buf->data(), std::streamsize(buf->size()));
    };
    if (sync)
        write();
    else
        xray::resources::run_background(std::move(write));
}
void albedo_load(const CDB::MODEL* model)
{
    albedo_save(true); // net921: смена уровня - сразу (следом читается файл нового)
    probe_wait(); // задача зондов читает кэш
    std::unique_lock lk(g_alb.lock);
    g_alb.model = model;
    g_alb.tri.clear();
    for (AlbedoCell& m : g_alb.mtl)
        m = AlbedoCell{};
    g_alb.dirty = false;
    albedo_file(model, g_alb.file);
    std::ifstream f(g_alb.file, std::ios::binary);
    u32 head[4]{};
    if (!f || !f.read(reinterpret_cast<char*>(head), sizeof(head)) || head[0] != kAlbMagic || head[1] != 1u)
    {
        Msg("* dg: albedo cache: new (%s)", g_alb.file);
        return;
    }
    const u32 nt = model->get_tris_count();
    for (u32 i = 0; i < head[2] && f; ++i)
    {
        u32 id;
        AlbedoCell c;
        if (f.read(reinterpret_cast<char*>(&id), 4) && f.read(reinterpret_cast<char*>(&c), sizeof(c)) && id < nt)
            g_alb.tri[id] = c;
    }
    for (u32 i = 0; i < head[3] && f; ++i)
    {
        u32 k;
        AlbedoCell c;
        if (f.read(reinterpret_cast<char*>(&k), 4) && f.read(reinterpret_cast<char*>(&c), sizeof(c)) && k < kAlbMtl)
            g_alb.mtl[k] = c;
    }
    g_alb.saved_count = u32(g_alb.tri.size());
    Msg("* dg: albedo cache: %u triangles, %u materials loaded (%s)", u32(g_alb.tri.size()), head[3], g_alb.file);
}

u32 alb_hash(u32 x) // тот же хеш, что в cs_gather (dg_passes.cpp)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

// net685: образцы экрана -> треугольники статики
void albedo_learn(const CDB::MODEL* model, const float* data, u32 n, u32 tag, u32 w, u32 h)
{
    const AlbedoFrame& fr = g_alb.ring[tag % kAlbRing];
    if (fr.tag != tag || !w || !h)
        return;
    struct Hit
    {
        u32 id;
        Fvector a;
        Fvector p;
    };
    static xr_vector<Hit> hits;
    hits.clear();
    const u32 s = tag * 0x9E3779B9u;
    for (u32 i = 0; i < n; ++i)
    {
        const float* q = data + i * 4;
        const float z = q[3];
        if (!(z > 0.3f && z < 150.f))
            continue;
        ++g_alb.tested;
        const u32 px = alb_hash(i * 2u + s) % w, py = alb_hash(i * 2u + 1u + s) % h;
        const float nx = (float(px) + 0.5f) / float(w) * 2.f - 1.f, ny = 1.f - (float(py) + 0.5f) / float(h) * 2.f;
        const Fvector pv{(nx - fr.proj[2]) / fr.proj[0] * z, (ny - fr.proj[3]) / fr.proj[1] * z, z};
        const Fvector pw{fr.iv[0] * pv.x + fr.iv[1] * pv.y + fr.iv[2] * pv.z + fr.iv[3],
            fr.iv[4] * pv.x + fr.iv[5] * pv.y + fr.iv[6] * pv.z + fr.iv[7],
            fr.iv[8] * pv.x + fr.iv[9] * pv.y + fr.iv[10] * pv.z + fr.iv[11]};
        Fvector dir;
        dir.sub(pw, fr.cam);
        const float dist = dir.magnitude();
        if (dist < 0.3f)
            continue;
        dir.div(dist);
        g_alb.xrc.ray_query(CDB::OPT_ONLYNEAREST, model, fr.cam, dir, dist + 0.25f);
        if (!g_alb.xrc.r_count())
            continue; // не статика (НПС, предметы, трава, деревья)
        const CDB::RESULT& r = *g_alb.xrc.r_begin();
        if (std::abs(r.range - dist) > 0.05f + 0.01f * dist)
            continue; // точка экрана - не на этом треугольнике (перед ним подвижное или за ним стекло)
        ++g_alb.matched;
        const Fvector a{std::pow(std::clamp(q[0], 0.f, 1.f), 2.2f), std::pow(std::clamp(q[1], 0.f, 1.f), 2.2f),
            std::pow(std::clamp(q[2], 0.f, 1.f), 2.2f)}; // в линейное
        hits.push_back({u32(r.id), a, pw});
    }
    if (hits.empty())
        return;
    static xr_vector<Fvector> marks;
    marks.clear();
    {
        std::unique_lock lk(g_alb.lock);
        const auto mix = [](AlbedoCell& c, const Fvector& a) -> float {
            const float k = 1.f / float(std::min(c.n + 1u, 32u));
            const float before = c.r + c.g + c.b;
            c.r += (a.x - c.r) * k;
            c.g += (a.y - c.g) * k;
            c.b += (a.z - c.b) * k;
            ++c.n;
            return std::abs(c.r + c.g + c.b - before);
        };
        for (const Hit& hh : hits)
        {
            const auto [it, fresh] = g_alb.tri.try_emplace(hh.id);
            const float change = mix(it->second, hh.a);
            mix(g_alb.mtl[model->get_tris()[hh.id].material], hh.a);
            if (fresh)
                ++g_alb.fresh;
            if ((fresh || change > 0.15f) && marks.size() < 8)
                marks.push_back(hh.p);
        }
        g_alb.dirty = true;
    }
    // net686: зонды у новых стен - пересчитать (в цвете), только ближние 2 м: с запасом источника (6 м) пометки давали
    // 10-22 тыс. пересчётов за 5 с (лог 07.10 19:03, «by lights»), пока учатся новые треугольники
    for (const Fvector& p : marks)
        probe_mark(p, 2.f, 0.f);
}

// net685: каждый кадр - запуск сбора и разбор готового
void albedo_frame(CRenderTarget& rt, const CDB::MODEL* model)
{
    if (ps_dg_albedo_learn <= 0 || !model)
        return;
    if (g_alb.model != model)
        albedo_load(model);
    const auto& view = RHost().View();
    const u32 tag = ++g_alb.tag ? g_alb.tag : ++g_alb.tag;
    AlbedoFrame& fr = g_alb.ring[tag % kAlbRing];
    fr.tag = tag;
    fr.cam = view.vCameraPosition;
    const Fmatrix& iv = view.mInvView;
    const float rows[12] = {iv._11, iv._21, iv._31, iv._41, iv._12, iv._22, iv._32, iv._42, iv._13, iv._23, iv._33, iv._43};
    std::memcpy(fr.iv, rows, sizeof(rows));
    fr.proj[0] = view.mProject._11;
    fr.proj[1] = view.mProject._22;
    fr.proj[2] = view.mProject._31;
    fr.proj[3] = view.mProject._32;
    dg::AlbedoGatherInputs in;
    in.albedo = rt.rt_Color->pSurface;
    in.position = rt.rt_Position->pSurface;
    in.count = u32(std::clamp(ps_dg_albedo_samples, 16, 2048));
    in.tag = tag;
    const float* out = nullptr;
    unsigned n = 0, otag = 0, ow = 0, oh = 0;
    if (dg::albedo_gather(in, out, n, otag, ow, oh))
        RCache.Invalidate();
    if (out && n)
        albedo_learn(model, out, n, otag, ow, oh);
    const float now = RHost().Frame().fTimeGlobal;
    if (now - g_alb.save_time > 60.f)
    {
        g_alb.save_time = now;
        albedo_save();
    }
    if (ps_dg_albedo_debug && now - g_alb.log_time > 5.f)
    {
        g_alb.log_time = now;
        Fvector avg{};
        u32 nm = 0;
        {
            std::shared_lock lk(g_alb.lock);
            for (const auto& [id, c] : g_alb.tri)
                avg.add(Fvector{c.r, c.g, c.b});
            if (!g_alb.tri.empty())
                avg.div(float(g_alb.tri.size()));
            for (const AlbedoCell& m : g_alb.mtl)
                nm += m.n ? 1 : 0;
        }
        DiagMsg("~ dg: albedo: triangles %u (+%u in 5 s), materials %u, samples %u matched %u (%.0f%%), avg linear "
            "[%.3f %.3f %.3f], saved %u",
            u32(g_alb.tri.size()), g_alb.fresh, nm, g_alb.tested, g_alb.matched,
            g_alb.tested ? 100.f * float(g_alb.matched) / float(g_alb.tested) : 0.f, avg.x, avg.y, avg.z,
            g_alb.saved_count);
        g_alb.tested = g_alb.matched = g_alb.fresh = 0;
    }
}

bool probe_update(const Fvector& cam, const Fvector& to_sun, float albedo, u32 budget, bool lights)
{
    const CDB::MODEL* model = RHost().ObjectSpace().GetStaticModel();
    if (!model)
        return false;
    if (model != g_probe.model || g_probe.cache.size() > 200000)
    {
        probe_wait(); // net635
        g_probe.model = model;
        g_probe.cache.clear();
        g_probe.slots_dirty = true;
        g_probe.tracks.clear();
        for (Ivector& cr : g_probe.corner)
            cr.x = INT_MAX;
    }
    if (g_probe.order.empty())
    {
        for (int y = 0; y < kPrH; ++y)
            for (int z = 0; z < kPrW; ++z)
                for (int x = 0; x < kPrW; ++x)
                    g_probe.order.push_back({x, y, z});
        const auto dist = [](const Ivector& v) {
            const int dx = v.x - kPrW / 2, dy = (v.y - 4) * 2, dz = v.z - kPrW / 2;
            return dx * dx + dy * dy + dz * dz;
        };
        std::sort(g_probe.order.begin(), g_probe.order.end(),
            [&](const Ivector& a, const Ivector& b) { return dist(a) < dist(b); });
        for (int i = 0; i < kPrRays; ++i)
        {
            const float y = 1.f - (float(i) + 0.5f) * 2.f / float(kPrRays);
            const float rr = _sqrt(std::max(1.f - y * y, 0.f));
            const float a = float(i) * 2.3999632f;
            g_probe.dirs[i].set(std::cos(a) * rr, y, std::sin(a) * rr);
        }
    }
    CTimer t;
    t.Start();
    probe_lights_update(cam, lights);
    Ivector cr[kPrCas]; // net637: угол сетки каскада (ячейки мира); 4 зонда ниже камеры, 6 выше
    bool dirty = false;
    for (int c = 0; c < kPrCas; ++c)
    {
        const float st = kPrSteps[c];
        cr[c].set(iFloor(cam.x / st) - kPrW / 2, iFloor(cam.y / st) - 4, iFloor(cam.z / st) - kPrW / 2);
        dirty |= g_probe.corner[c].x != cr[c].x || g_probe.corner[c].y != cr[c].y || g_probe.corner[c].z != cr[c].z;
        g_probe.corner[c] = cr[c];
        g_probe.origin[c].set((float(cr[c].x) + 0.5f) * st, (float(cr[c].y) + 0.5f) * st, (float(cr[c].z) + 0.5f) * st);
    }
    u32 computed = 0;
    ProbeJob& j = g_probe.job;
    // net635: готовая задача - итог в кэш
    if (j.task && !j.busy.load(std::memory_order_acquire))
    {
        j.task = nullptr;
        if (j.model == model && j.sign == g_probe.sign)
        {
            for (size_t i = 0; i < j.todo.size(); ++i)
            {
                const ProbeEntry& e = j.out[i];
                const auto it = g_probe.cache.find(j.todo[i].key);
                if (it == g_probe.cache.end())
                    continue;
                // net636: расчёт - в цель; показ (show, fade) остаётся - к цели плавно
                ProbeEntry& d = it->second;
                std::memcpy(d.sun, e.sun, sizeof(e.sun));
                std::memcpy(d.sky, e.sky, sizeof(e.sky));
                std::memcpy(d.la, e.la, sizeof(e.la));
                std::memcpy(d.lb, e.lb, sizeof(e.lb));
                std::memcpy(d.tint, e.tint, sizeof(e.tint)); // net685
                std::memcpy(d.vis, e.vis, sizeof(e.vis)); // net689
                std::memcpy(d.info, e.info, sizeof(e.info));
                d.to_sun = e.to_sun;
                d.albedo = e.albedo;
                d.light_stale = d.mark > j.frame; // помечен после запуска - ещё раз
                d.anim = true; // net638
                if (d.pending)
                {
                    d.pending = false;
                    std::memcpy(d.show, e.sun, sizeof(e.sun)); // новый: проявляется весом (fade), без перетекания
                    std::memcpy(d.show + 4, e.sky, sizeof(e.sky));
                    std::memcpy(d.show + 8, e.la, sizeof(e.la));
                    std::memcpy(d.show + 12, e.lb, sizeof(e.lb));
                    std::memcpy(d.show + 16, e.tint, sizeof(e.tint)); // net685
                    std::memcpy(d.show + 20, e.vis, sizeof(e.vis)); // net689
                    d.fade = 0.f;
                }
            }
            computed = u32(j.todo.size());
            g_probe.relit += j.relit;
            g_probe.front += j.front;
            g_probe.back += j.back;
        }
        else // задача устарела - заготовки её зондов убрать (посчитаются заново)
            for (const ProbeTodo& td : j.todo)
                if (const auto it = g_probe.cache.find(td.key); it != g_probe.cache.end() && it->second.pending)
                {
                    g_probe.cache.erase(it);
                    g_probe.slots_dirty = true;
                }
        g_probe.job_ms = std::max(g_probe.job_ms * 0.95f, j.ms);
    }
    // лицевая сторона по первым зондам: в открытом мире лицевых попаданий больше - иначе знак обратный
    if (!g_probe.sign_checked && g_probe.front + g_probe.back > 2000)
    {
        g_probe.sign_checked = true;
        Msg("* dg: probes: triangle facing %s (front %llu, back %llu)", g_probe.back > g_probe.front ? "flipped" : "ok",
            g_probe.front, g_probe.back);
        if (g_probe.back > g_probe.front)
        {
            g_probe.sign = -1.f;
            g_probe.cache.clear();
            g_probe.slots_dirty = true;
            return false;
        }
    }
    // net636: упреждение - скорость камеры (сглаженная), сетка «впереди» на 1,5 с хода (до 16 м); скачок - сброс
    const float dt = std::max(RHost().Frame().fTimeDelta, 1e-4f);
    if (g_probe.has_prev && g_probe.prev_cam.distance_to(cam) < 20.f)
    {
        Fvector v;
        v.sub(cam, g_probe.prev_cam).div(dt);
        g_probe.vel.lerp(g_probe.vel, v, std::min(dt * 4.f, 1.f));
    }
    else
        g_probe.vel.set(0.f, 0.f, 0.f);
    g_probe.prev_cam = cam;
    g_probe.has_prev = true;
    Fvector ahead;
    ahead.mul(g_probe.vel, 1.5f);
    if (const float al = ahead.magnitude(); al > 16.f)
        ahead.mul(16.f / al);
    // net638: указатели сетки - пересборка при сдвиге сетки или удалении из кэша
    bool rebuilt = false;
    if (dirty || g_probe.slots_dirty)
    {
        for (int c = 0; c < kPrCas; ++c)
            for (const Ivector& o : g_probe.order)
            {
                const auto it = g_probe.cache.find(probe_key(c, cr[c].x + o.x, cr[c].y + o.y, cr[c].z + o.z));
                g_probe.slot[probe_index(c, o)] = it != g_probe.cache.end() ? &it->second : nullptr;
            }
        g_probe.slots_dirty = false;
        rebuilt = true;
    }
    // новая задача (net637 - по каскадам): дальний - новые, четверть бюджета (чтобы не голодал на бегу); ближний -
    // новые у точки упреждения (net636), у камеры; дальний - остальные новые; оба - помеченные источниками (net633),
    // устаревшие по солнцу. Проход: {каскад, вид (0 упреждение, 1 новые, 2 источники, 3 солнце), доля бюджета}.
    // net638: виды 1-3 - по указателям сетки; 0 - поиском в кэше и только когда точка упреждения в другой ячейке
    if (!j.task)
    {
        j.todo.clear();
        u32 relit = 0;
        struct Step
        {
            int c, kind;
            u32 quota;
        };
        const Step plan[] = {{1, 1, std::max(budget / 4, 1u)}, {0, 0, budget}, {0, 1, budget}, {1, 1, budget},
            {0, 2, budget}, {1, 2, budget}, {0, 3, budget}, {1, 3, budget}};
        for (const Step& sp : plan)
        {
            u32 quota = std::min(sp.quota, budget);
            const int c = sp.c;
            const float st = kPrSteps[c];
            Ivector base = cr[c];
            if (sp.kind == 0)
            {
                base.set(iFloor((cam.x + ahead.x) / st) - kPrW / 2, iFloor((cam.y + ahead.y) / st) - 4,
                    iFloor((cam.z + ahead.z) / st) - kPrW / 2);
                if (base.x == cr[c].x && base.y == cr[c].y && base.z == cr[c].z)
                    continue; // стоим - то же, что вид 1
            }
            for (const Ivector& o : g_probe.order)
            {
                if (!quota)
                    break;
                const int wx = base.x + o.x, wy = base.y + o.y, wz = base.z + o.z;
                ProbeEntry* e = nullptr;
                bool need = false;
                if (sp.kind == 0)
                    need = g_probe.cache.find(probe_key(c, wx, wy, wz)) == g_probe.cache.end();
                else
                {
                    e = g_probe.slot[probe_index(c, o)];
                    if (sp.kind == 1)
                        need = !e;
                    else if (e && !e->pending)
                        need = sp.kind == 2 ? e->light_stale :
                                              e->to_sun.dotproduct(to_sun) < 0.9994f || e->albedo != albedo;
                }
                if (!need)
                    continue;
                const u64 key = probe_key(c, wx, wy, wz);
                j.todo.push_back({key, probe_center(c, wx, wy, wz), kPrRange[c]});
                if (sp.kind == 2)
                    ++relit;
                --quota;
                --budget;
                if (sp.kind <= 1) // заготовка: зонд ждёт задачу (не выбирать снова), показ - пусто
                {
                    ProbeEntry ne{};
                    ne.pending = true;
                    ProbeEntry& placed = g_probe.cache.emplace(key, ne).first->second;
                    if (sp.kind == 1)
                        g_probe.slot[probe_index(c, o)] = &placed;
                    else if (wx >= cr[c].x && wx < cr[c].x + kPrW && wy >= cr[c].y && wy < cr[c].y + kPrH &&
                        wz >= cr[c].z && wz < cr[c].z + kPrW) // упреждение внутри текущей сетки
                        g_probe.slot[probe_index(c, Ivector{wx - cr[c].x, wy - cr[c].y, wz - cr[c].z})] = &placed;
                }
                else // взят - не брать его же следующим проходом и запуском (итог задачи перезапишет)
                {
                    e->light_stale = false;
                    e->to_sun = to_sun;
                    e->albedo = albedo;
                }
            }
            if (!budget)
                break;
        }
        if (!j.todo.empty())
        {
            j.out.resize(j.todo.size());
            j.lights = g_probe.lights;
            j.model = model;
            j.to_sun = to_sun;
            j.albedo = albedo;
            j.sign = g_probe.sign;
            j.front = j.back = 0;
            j.frame = g_probe.frame;
            j.relit = relit;
            j.busy.store(true, std::memory_order_release);
            j.task = &TaskManager::AddTask([] {
                ProbeJob& jb = g_probe.job;
                CTimer jt;
                jt.Start();
                for (size_t i = 0; i < jb.todo.size(); ++i)
                    jb.out[i] = probe_compute(jb, jb.todo[i].c, jb.todo[i].range);
                jb.ms = jt.GetElapsed_sec() * 1000.f;
                jb.busy.store(false, std::memory_order_release);
            });
        }
    }
    // net636: заливка сетки - показ плавно к расчёту: новый зонд проявляется весом за dg_probe_fade с, пересчёт
    // (солнце, источник) перетекает за то же время. info.x: -1 - в стене (мимо), 0..1 - вес (0 - ещё не посчитан:
    // в среднем как тёмный, свет не «включается» разом, когда приходит первый зонд из восьми)
    // net638: по указателям; пишутся только меняющиеся зонды (всё - после пересборки)
    const float k = ps_dg_probe_fade > 0.f ? std::min(dt / ps_dg_probe_fade, 1.f) : 1.f;
    bool anim = false;
    for (int i = 0; i < kPrN; ++i)
    {
        ProbeEntry* e = g_probe.slot[i];
        if (!e || e->pending)
        {
            if (rebuilt)
            {
                std::memset(g_probe.sun + i * 4, 0, sizeof(float) * 4);
                std::memset(g_probe.sky + i * 4, 0, sizeof(float) * 4);
                std::memset(g_probe.la + i * 4, 0, sizeof(float) * 4);
                std::memset(g_probe.lb + i * 4, 0, sizeof(float) * 4);
                std::memset(g_probe.tint + i * 4, 0, sizeof(float) * 4); // net685
                std::memset(g_probe.vis0 + i * 4, 0, sizeof(float) * 4); // net689
                std::memset(g_probe.vis1 + i * 4, 0, sizeof(float) * 4);
                std::memset(g_probe.vis2 + i * 4, 0, sizeof(float) * 4);
                std::memset(g_probe.vis3 + i * 4, 0, sizeof(float) * 4); // net690
                g_probe.info[i * 2] = g_probe.info[i * 2 + 1] = 0.f;
            }
            continue;
        }
        bool moving = e->fade < 1.f || e->anim;
        if (!moving && !rebuilt)
            continue;
        if (moving)
        {
            e->fade = std::min(e->fade + k, 1.f);
            const float* tgt[9] = {e->sun, e->sky, e->la, e->lb, e->tint, e->vis, e->vis + 4, e->vis + 8, e->vis + 12}; // net685, net689/690
            bool left = false;
            for (int b = 0; b < 9; ++b)
                for (int q = 0; q < 4; ++q)
                {
                    float& s = e->show[b * 4 + q];
                    const float d = tgt[b][q] - s;
                    if (std::abs(d) > 1e-4f)
                    {
                        s += d * k;
                        left = true;
                    }
                    else
                        s = tgt[b][q];
                }
            e->anim = left;
            anim = true;
        }
        std::memcpy(g_probe.sun + i * 4, e->show, sizeof(float) * 4);
        std::memcpy(g_probe.sky + i * 4, e->show + 4, sizeof(float) * 4);
        std::memcpy(g_probe.la + i * 4, e->show + 8, sizeof(float) * 4);
        std::memcpy(g_probe.lb + i * 4, e->show + 12, sizeof(float) * 4);
        std::memcpy(g_probe.tint + i * 4, e->show + 16, sizeof(float) * 4); // net685
        std::memcpy(g_probe.vis0 + i * 4, e->show + 20, sizeof(float) * 4); // net689
        std::memcpy(g_probe.vis1 + i * 4, e->show + 24, sizeof(float) * 4);
        std::memcpy(g_probe.vis2 + i * 4, e->show + 28, sizeof(float) * 4);
        std::memcpy(g_probe.vis3 + i * 4, e->show + 32, sizeof(float) * 4); // net690
        g_probe.info[i * 2] = e->info[0] > 0.5f ? e->fade : -1.f;
        g_probe.info[i * 2 + 1] = e->info[1];
    }
    dirty |= rebuilt || computed || anim;
    g_probe.computed += computed;
    g_probe.ms = std::max(g_probe.ms * 0.95f, t.GetElapsed_sec() * 1000.f);
    return dirty;
}

// net686: локальные кубы отражений (окружение E2). Сетка 8 x 3 x 8 ячеек (4 x 3 x 4 м) у камеры, в ячейке - куб 16 x 16 x 6
// из её центра: лучи по статике, в попадании - альбедо (E1) x солнце с тенью / небо / источники (передачи, цвета - в
// шейдере каждый кадр), промах - небо (доля). Бокс параллакса - по точкам попаданий. Слот - по ячейке мира по модулю
// сетки (сдвиг камеры не переливает массив). Считает фоновая задача (как зонды), по dg_rcube_budget кубов
constexpr int kRcW = 8, kRcH = 3, kRcRes = 16, kRcLights = 4;
constexpr float kRcStep = 4.f, kRcStepY = 3.f, kRcRange = 30.f;
constexpr int kRcSlots = kRcW * kRcW * kRcH, kRcTexels = kRcRes * kRcRes;
constexpr size_t kRcSlotFloats = size_t(4) * 6 * kRcTexels * 4; // net695: + альбедо (передачи - без него)
struct RcSlot
{
    u64 key{~0ull};
    Fvector center{}; // net695: центр куба (для захвата)
    u8 cap_faces{}; // net695: захвачено граней G-буфера (E4) для этого ключа
    Fvector to_sun{};
    float albedo{-1.f};
    float time{};
    bool pending{};
};
struct RcTodo
{
    int slot;
    u64 key;
    Fvector c;
};
struct RcJob
{
    xr_vector<RcTodo> todo;
    xr_vector<float> out; // todo x kRcSlotFloats
    xr_vector<float> meta; // todo x 12
    xr_vector<ProbeLight> lights;
    const CDB::MODEL* model{};
    Fvector to_sun{};
    float albedo{}, sign{1.f};
    float ms{};
    Task* task{};
    std::atomic_bool busy{};
    xrXRC xrc{"dg rcube job"};
};
struct RcState
{
    const void* model{};
    RcSlot slot[kRcSlots];
    xr_vector<float> data; // kRcSlots x kRcSlotFloats
    float meta[kRcSlots * 12]{};
    xr_vector<unsigned> upload;
    xr_vector<unsigned> cap_ready; // net695: слоты, у которых захват закончен (к заливке меты в этом кадре)
    Fvector dirs[6 * kRcTexels]{};
    bool dirs_ready{};
    u32 computed{};
    float job_ms{}, log_time{};
    RcJob job;
};
RcState g_rcube;

void rc_wait()
{
    if (g_rcube.job.task && g_rcube.job.busy.load(std::memory_order_acquire))
        TaskScheduler->Wait(*g_rcube.job.task);
    g_rcube.job.task = nullptr;
    g_rcube.job.busy.store(false, std::memory_order_release);
}

int rc_mod(int a, int m)
{
    const int r = a % m;
    return r < 0 ? r + m : r;
}

void rc_compute(RcJob& j, const RcTodo& td, float* out, float* meta)
{
    const CDB::MODEL* model = j.model;
    xrXRC& xrc = j.xrc;
    const Fvector& c = td.c;
    const ProbeLight* near_l[kRcLights];
    u32 nl = 0;
    {
        float near_w[kRcLights];
        for (const ProbeLight& l : j.lights)
        {
            const float d = l.pos.distance_to(c);
            if (d > l.range + kRcRange * 0.5f)
                continue;
            const float w = std::max(l.color.x, std::max(l.color.y, l.color.z)) * l.range / (d + 1.f);
            u32 k = nl < kRcLights ? nl++ : kRcLights;
            if (k == kRcLights)
            {
                u32 m = 0;
                for (u32 q = 1; q < kRcLights; ++q)
                    if (near_w[q] < near_w[m])
                        m = q;
                if (near_w[m] >= w)
                    continue;
                k = m;
            }
            near_l[k] = &l;
            near_w[k] = w;
        }
    }
    Fvector bmin = c, bmax = c;
    u32 backs = 0;
    for (int f = 0; f < 6; ++f)
        for (int t = 0; t < kRcTexels; ++t)
        {
            const Fvector& d = g_rcube.dirs[f * kRcTexels + t];
            float* s0 = out + (size_t(0 * 6 + f) * kRcTexels + t) * 4;
            float* s1 = out + (size_t(1 * 6 + f) * kRcTexels + t) * 4;
            float* s2 = out + (size_t(2 * 6 + f) * kRcTexels + t) * 4;
            float* s3 = out + (size_t(3 * 6 + f) * kRcTexels + t) * 4; // net695: альбедо попадания
            s0[0] = s0[1] = s0[2] = s1[0] = s1[1] = s1[2] = s2[0] = s2[1] = s2[2] = s2[3] = 0.f;
            s3[0] = s3[1] = s3[2] = s3[3] = 0.f;
            s0[3] = 0.f;
            s1[3] = kRcRange;
            xrc.ray_query(CDB::OPT_ONLYNEAREST, model, c, d, kRcRange);
            if (!xrc.r_count())
            {
                s0[3] = 1.f; // промах - небо
                Fvector e;
                e.mad(c, d, kRcRange * 0.5f);
                bmin.min(e);
                bmax.max(e);
                continue;
            }
            const CDB::RESULT& r = *xrc.r_begin();
            const u32 tri_id = u32(r.id);
            const float dist = r.range;
            Fvector N;
            N.mknormal(r.verts[0], r.verts[1], r.verts[2]);
            N.mul(j.sign);
            Fvector hit;
            hit.mad(c, d, dist);
            bmin.min(hit);
            bmax.max(hit);
            s1[3] = dist;
            if (N.dotproduct(d) > 0.f)
            {
                ++backs;
                continue;
            }
            Fvector hp;
            hp.mad(hit, N, 0.05f);
            const Fvector alb = albedo_at(model, tri_id, j.albedo);
            s3[0] = alb.x, s3[1] = alb.y, s3[2] = alb.z, s3[3] = 1.f;
            // net695: передачи без альбедо (альбедо - отдельно: ЦП или захват G-буфера)
            if (const float ndl = N.dotproduct(j.to_sun); ndl > 0.f)
            {
                xrc.ray_query(CDB::OPT_ONLYFIRST, model, hp, j.to_sun, 300.f);
                if (!xrc.r_count())
                    s0[0] = s0[1] = s0[2] = ndl;
            }
            if (N.y > -0.5f)
            {
                Fvector up{N.x, N.y + 1.f, N.z};
                up.normalize_safe();
                xrc.ray_query(CDB::OPT_ONLYFIRST, model, hp, up, 60.f);
                if (!xrc.r_count())
                {
                    const float k = 0.5f + 0.5f * N.y;
                    s1[0] = s1[1] = s1[2] = k;
                }
            }
            for (u32 li = 0; li < nl; ++li)
            {
                const ProbeLight& l = *near_l[li];
                Fvector v;
                v.sub(l.pos, hp);
                const float d2 = v.square_magnitude();
                const float r2 = l.range * l.range;
                if (d2 >= r2 || d2 < 1e-4f)
                    continue;
                const float dl = _sqrt(d2);
                v.div(dl);
                const float ndl = N.dotproduct(v);
                if (ndl <= 0.f)
                    continue;
                float k = (1.f - d2 / r2) * ndl;
                if (l.cos_half > -1.5f)
                {
                    const float cs = -v.dotproduct(l.dir);
                    k *= std::clamp((cs - l.cos_half) / std::max(1.f - l.cos_half, 0.05f) * 4.f, 0.f, 1.f);
                }
                if (k < 1e-3f)
                    continue;
                if (dl > 0.4f)
                {
                    xrc.ray_query(CDB::OPT_ONLYFIRST, model, hp, v, dl - 0.3f);
                    if (xrc.r_count())
                        continue;
                }
                s2[0] += l.color.x * k;
                s2[1] += l.color.y * k;
                s2[2] += l.color.z * k;
            }
        }
    const bool valid = backs * 4 <= u32(6 * kRcTexels); // центр в стене - не годен
    meta[0] = c.x, meta[1] = c.y, meta[2] = c.z, meta[3] = valid ? 1.f : 0.f;
    meta[4] = bmin.x - 0.05f, meta[5] = bmin.y - 0.05f, meta[6] = bmin.z - 0.05f, meta[7] = 0.f;
    meta[8] = bmax.x + 0.05f, meta[9] = bmax.y + 0.05f, meta[10] = bmax.z + 0.05f, meta[11] = 0.f;
}

// основной поток: итог задачи - в слоты (к заливке), новая задача - ближние ячейки без куба, затем пересвет по солнцу
void rc_update(const Fvector& cam, const Fvector& to_sun, float albedo, u32 budget)
{
    const CDB::MODEL* model = RHost().ObjectSpace().GetStaticModel();
    g_rcube.upload.clear();
    g_rcube.upload.insert(g_rcube.upload.end(), g_rcube.cap_ready.begin(), g_rcube.cap_ready.end()); // net695
    g_rcube.cap_ready.clear();
    if (!model)
        return;
    if (model != g_rcube.model)
    {
        rc_wait();
        g_rcube.model = model;
        for (RcSlot& s : g_rcube.slot)
            s = RcSlot{};
        std::memset(g_rcube.meta, 0, sizeof(g_rcube.meta));
        g_rcube.data.assign(size_t(kRcSlots) * kRcSlotFloats, 0.f);
        for (unsigned k = 0; k < unsigned(kRcSlots); ++k)
            g_rcube.upload.push_back(k);
    }
    if (!g_rcube.dirs_ready)
    {
        g_rcube.dirs_ready = true;
        for (int f = 0; f < 6; ++f)
            for (int y = 0; y < kRcRes; ++y)
                for (int x = 0; x < kRcRes; ++x)
                {
                    const float u = (float(x) + 0.5f) / kRcRes * 2.f - 1.f, v = (float(y) + 0.5f) / kRcRes * 2.f - 1.f;
                    Fvector d;
                    switch (f) // грани D3D: +X, -X, +Y, -Y, +Z, -Z
                    {
                    case 0: d.set(1.f, -v, -u); break;
                    case 1: d.set(-1.f, -v, u); break;
                    case 2: d.set(u, 1.f, v); break;
                    case 3: d.set(u, -1.f, -v); break;
                    case 4: d.set(u, -v, 1.f); break;
                    default: d.set(-u, -v, -1.f); break;
                    }
                    g_rcube.dirs[f * kRcTexels + y * kRcRes + x] = d.normalize();
                }
    }
    RcJob& j = g_rcube.job;
    const float now = RHost().Frame().fTimeGlobal;
    if (j.task && !j.busy.load(std::memory_order_acquire))
    {
        j.task = nullptr;
        if (j.model == model)
            for (size_t i = 0; i < j.todo.size(); ++i)
            {
                const RcTodo& td = j.todo[i];
                RcSlot& s = g_rcube.slot[td.slot];
                s.pending = false;
                if (s.key != td.key)
                    continue;
                std::memcpy(g_rcube.data.data() + size_t(td.slot) * kRcSlotFloats, j.out.data() + i * kRcSlotFloats,
                    kRcSlotFloats * sizeof(float));
                std::memcpy(g_rcube.meta + td.slot * 12, j.meta.data() + i * 12, 12 * sizeof(float));
                s.center = td.c; // net695
                g_rcube.meta[td.slot * 12 + 7] = s.cap_faces >= 6 ? 1.f : 0.f; // захват жив, пока ключ тот же
                s.to_sun = j.to_sun;
                s.albedo = j.albedo;
                s.time = now;
                g_rcube.upload.push_back(unsigned(td.slot));
                ++g_rcube.computed;
            }
        g_rcube.job_ms = std::max(g_rcube.job_ms * 0.95f, j.ms);
    }
    if (j.task)
        return;
    // кандидаты: новые ячейки - по дальности; затем устаревшие по солнцу/альбедо или старше 60 с
    struct Cand
    {
        int slot;
        u64 key;
        Fvector c;
        float score;
    };
    static xr_vector<Cand> cand;
    cand.clear();
    const int cx = iFloor(cam.x / kRcStep) - kRcW / 2, cy = iFloor(cam.y / kRcStepY) - 1, cz = iFloor(cam.z / kRcStep) - kRcW / 2;
    for (int y = 0; y < kRcH; ++y)
        for (int z = 0; z < kRcW; ++z)
            for (int x = 0; x < kRcW; ++x)
            {
                const int wx = cx + x, wy = cy + y, wz = cz + z;
                const int sl = rc_mod(wx, kRcW) + rc_mod(wy, kRcH) * kRcW + rc_mod(wz, kRcW) * kRcW * kRcH;
                const u64 key = probe_key(0, wx, wy, wz);
                const Fvector c{(float(wx) + 0.5f) * kRcStep, (float(wy) + 0.5f) * kRcStepY, (float(wz) + 0.5f) * kRcStep};
                const RcSlot& s = g_rcube.slot[sl];
                if (s.pending)
                    continue;
                const float d = c.distance_to(cam);
                if (s.key != key)
                    cand.push_back({sl, key, c, d});
                else if (s.to_sun.dotproduct(to_sun) < 0.9994f || s.albedo != albedo || now - s.time > 60.f)
                    cand.push_back({sl, key, c, 1000.f + d});
            }
    if (cand.empty())
        return;
    std::sort(cand.begin(), cand.end(), [](const Cand& a, const Cand& b) { return a.score < b.score; });
    j.todo.clear();
    for (const Cand& cd : cand)
    {
        if (j.todo.size() >= budget)
            break;
        RcSlot& s = g_rcube.slot[cd.slot];
        if (s.key != cd.key) // net695: новая ячейка - захват заново
        {
            s.cap_faces = 0;
            g_rcube.meta[cd.slot * 12 + 7] = 0.f;
        }
        s.key = cd.key;
        s.pending = true;
        j.todo.push_back({cd.slot, cd.key, cd.c});
    }
    j.out.resize(j.todo.size() * kRcSlotFloats);
    j.meta.resize(j.todo.size() * 12);
    j.lights = g_probe.lights;
    j.model = model;
    j.to_sun = to_sun;
    j.albedo = albedo;
    j.sign = g_probe.sign;
    j.busy.store(true, std::memory_order_release);
    j.task = &TaskManager::AddTask([] {
        RcJob& jb = g_rcube.job;
        CTimer jt;
        jt.Start();
        for (size_t i = 0; i < jb.todo.size(); ++i)
            rc_compute(jb, jb.todo[i], jb.out.data() + i * kRcSlotFloats, jb.meta.data() + i * 12);
        jb.ms = jt.GetElapsed_sec() * 1000.f;
        jb.busy.store(false, std::memory_order_release);
    });
}
} // namespace

// net695: захват G-буфера кубов (E4, CRender::dg_capture) - следующая грань: ближайший к камере годный куб, у которого
// захвачено меньше 6 граней. Центр - тот же, что у лучей E2 (направления текселей совпадают)
bool dg_rcube_capture_next(const Fvector& cam, int& slot, int& face, Fvector& center)
{
    if (g_rcube.data.empty())
        return false;
    int best = -1;
    float bd = flt_max;
    for (int k = 0; k < kRcSlots; ++k)
    {
        const RcSlot& s = g_rcube.slot[k];
        if (s.key == ~0ull || s.cap_faces >= 6 || g_rcube.meta[k * 12 + 3] < 0.5f ||
            !s.center.similar(Fvector{g_rcube.meta[k * 12], g_rcube.meta[k * 12 + 1], g_rcube.meta[k * 12 + 2]}, 0.01f))
            continue;
        const float d = s.center.distance_to_sqr(cam);
        if (d < bd)
            bd = d, best = k;
    }
    if (best < 0)
        return false;
    slot = best;
    face = g_rcube.slot[best].cap_faces;
    center = g_rcube.slot[best].center;
    return true;
}
void dg_rcube_capture_done(int slot, int face, const Fvector& center)
{
    if (slot < 0 || slot >= kRcSlots)
        return;
    RcSlot& s = g_rcube.slot[slot];
    if (s.cap_faces != face || !s.center.similar(center, 0.01f))
        return; // слот за это время сменил ячейку
    if (++s.cap_faces >= 6)
    {
        g_rcube.meta[slot * 12 + 7] = 1.f;
        g_rcube.cap_ready.push_back(unsigned(slot));
    }
}
u32 dg_rcube_slots() { return kRcSlots; }

// net635: выгрузка уровня ждёт фоновую задачу зондов (r2_loader)
void dg_probe_wait()
{
    probe_wait();
    rc_wait(); // net686
    albedo_save(true); // net685; net921: выгрузка уровня - сразу
    g_alb.model = nullptr; // новый уровень - загрузить свой кэш (адрес модели может совпасть)
}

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

// net1116: небо и облака до фаз кадра (CRender::Render), когда облака считаются на очереди compute: окно - G-буфер и тени
void CRenderTarget::dg_sky_early()
{
    if (ps_dg_async_clouds && ps_dg_clouds > 0.f && dg::async_ready())
        dg_sky_dispatch();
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
    // net1038: атмосфера по времени суток и погоде - голубизна (Рэлей: меньше - выцветшее, 0 - серое) и дымка (Ми:
    // белёсо-серое у горизонта); градиент неба, туман, свет и отражения неба (кубы из атмосферы) - физически, не фильтром
    s.rayleigh_scale = dg_world_mult(&ps_dg_skyw[0][0], 3);
    s.mie_scale *= dg_world_mult(&ps_dg_skyw[0][1], 3);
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
    rhi::Resource* prev_env = dg::sky_env();
    if (ps_dg_sky_ambient > 0.f && env0 && env1 && env0 != prev_env && env1 != prev_env)
    {
        s.env0 = env0;
        s.env1 = env1;
    }
    s.env_mix = mix * ps_dg_sky_ambient;
    s.tone = std::clamp(ps_dg_sky_tone * dg_world_mult(&ps_dg_skyw[0][2], 3), 0.f, 1.f) * (1.f - night); // net1038: тон ЗП по времени и погоде
    // mm15: под облачностью яркость неба - от солнца времени суток, а не от солнца ключа погоды (dg/dg_daylight.h):
    // ключи пасмурной погоды гасят солнце под нарисованные облака, облака DG гасят его сами. Нужно истинное солнце
    // (env_celestial); покрытие - как у облаков ниже (cvar >= 0 перекрывает погоду только при dg_clouds_manual 1)
    {
        const bool lw_manual = ps_dg_clouds_manual != 0;
        const auto lw_wc = [&](float cvar, int field) {
            return lw_manual && cvar >= 0.f ? cvar : std::clamp(env.dg_clouds[field], 0.f, 1.f);
        };
        const bool lw_clouds = env.celestial && ps_dg_clouds > 0.f && mix > 0.f && t_dg_clouds._get();
        s.brightness *= daylight::frame(lw_clouds ? ps_dg_clouds_day : 0.f, ps_dg_clouds_under, sun_lum, to_sun.y,
                                        lw_wc(ps_dg_clouds_cover, EnvDescriptorData::dgc_cover),
                                        lw_wc(ps_dg_clouds_nimbo, EnvDescriptorData::dgc_nimbo), ps_dg_clouds_floor,
                                        ps_dg_clouds_tone)
                            .air;
    }
    rhi::Resource* tex = dg::sky(s);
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
        if (rhi::Resource* tone = dg::sky_tone(); tone && t_dg_sky_tone._get()) // net542
        {
            ID3DBaseTexture* ct = t_dg_sky_tone->surface_get();
            if (ct != tone)
                t_dg_sky_tone->surface_set(static_cast<ID3DBaseTexture*>(tone));
            if (ct)
                _RELEASE(ct);
        }
        // net546: окружающий свет и отражения неба - из куба атмосферы (оба куба окружения: смешение уже внутри)
        if (rhi::Resource* ec = dg::sky_env(); ec && s.env0)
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
            rhi::Resource* st = nullptr;
            rhi::Resource* sc = nullptr;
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
            // mm15: свет облаков - «потолок темноты», уровень погоды, свет дня (посчитан выше, до таблиц неба).
            // Вспышка молнии задана в единицах прежней яркости неба - остаётся какой была; смена настроек света или
            // прыжок света дня - кеш облаков сбросить
            {
                const daylight::Light& lw_day = daylight::last();
                c.dark_floor = ps_dg_clouds_floor;
                c.weather_tone = ps_dg_clouds_tone;
                c.gain = lw_day.gain;
                c.flash /= lw_day.gain * lw_day.air;
                c.cache_reset = c.cache_reset || lw_day.reset;
            }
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
            c.async = ps_dg_async_clouds == 1; // net1116; net1118: 2 - только ранний порядок (облака на графике), для поиска причины
            if (rhi::Resource* ct = dg::clouds(c))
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
                if (rhi::Resource* sh = dg::clouds_shadow(); sh && t_dg_cloud_shadow._get())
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
    g_dg_plight_ready = false; // net718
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
        f.sun_scale = ps_dg_fog_sun * dg_world_mult(&ps_dg_fogw[0][2], 5); // net1038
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
        // net1038: туман по времени суток и погоде (SDK «Мир» → «Туман»): плотность, свет неба в тумане
        f.density *= dg_world_mult(&ps_dg_fogw[0][0], 5);
        {
            const float amb = dg_world_mult(&ps_dg_fogw[0][3], 5);
            f.ambient[0] *= amb;
            f.ambient[1] *= amb;
            f.ambient[2] *= amb;
        }
        f.height_falloff = ps_dg_fog_height / std::max(dg_world_mult(&ps_dg_fogw[0][1], 5), 0.05f); // net1038: высота слоя - больше: выше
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
        // net643: дымка над водой - карта воды заполняется всегда (пока dg_fog_mist > 0), дымка - по условиям росы
        if (ps_dg_fog_mist > 0.f) // net647: разбор - вода найдена? (раз в 10 с; net648 - всегда, без dg_rain_debug)
        {
            static float last = -10.f;
            const float now = RHost().Frame().fTimeGlobal;
            if (now - last > (ps_dg_rain_debug > 0 ? 5.f : 10.f) && g_water.model)
            {
                last = now;
                u32 cells = 0;
                for (int i = 0; i < kWaW * kWaW; ++i)
                    cells += g_water.data[i * 2] > 0.f ? 1 : 0;
                // материал под камерой (луч вниз) - что там на самом деле
                const CDB::MODEL* model = RHost().ObjectSpace().GetStaticModel();
                g_water.xrc.ray_query(CDB::OPT_ONLYNEAREST, model,
                    Fvector{view.vCameraPosition.x, view.vCameraPosition.y + 1.f, view.vCameraPosition.z},
                    Fvector{0.f, -1.f, 0.f}, 50.f);
                pcstr mname = "-";
                u32 mflags = 0;
                float mdist = -1.f;
                if (g_water.xrc.r_count())
                {
                    const CDB::RESULT& r = *g_water.xrc.r_begin();
                    if (const SGameMtl* mt = GMLib.GetMaterialByIdx(u16(r.material)))
                    {
                        mname = mt->m_Name.c_str();
                        mflags = mt->Flags.get();
                    }
                    mdist = r.range - 1.f;
                }
                DiagMsg("~ dg: water map: %u of %u cells with water, cache %u, mist %.2f (x dg_fog_mist %.3f) | under camera: "
                    "'%s' flags 0x%08x at %.2f m (liquid %d)",
                    cells, u32(kWaW * kWaW), u32(g_water.cache.size()), g_dg_mist, ps_dg_fog_mist, mname, mflags, mdist,
                    (mflags & SGameMtl::flLiquid) ? 1 : 0);
            }
        }
        if (ps_dg_fog_mist > 0.f)
            if (const float* wm = water_update(view.vCameraPosition, 32))
                if (g_dg_mist > 0.01f)
                {
                    f.water = wm;
                    f.water_w = kWaW;
                    f.water_cell = kWaCell;
                    f.water_origin[0] = g_water.origin.x;
                    f.water_origin[1] = g_water.origin.y;
                    f.mist_density = ps_dg_fog_mist * g_dg_mist;
                    f.mist_height = ps_dg_fog_mist_height;
                    f.mist_light = ps_dg_fog_mist_light; // net649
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
            // net737 (D1): подвижный туман - тела раздвигают, аномалии закручивают; объём сносит тот же ветер, что шум
            f.move = ps_dg_fog_move;
            if (f.move > 0.f)
            {
                f.field_count = dg_fields_frame();
                f.fields = f.field_count ? g_dg_fields : nullptr;
                f.dt = dt;
                f.move_wind[0] = dir.x * env.wind_velocity * ps_dg_fog_wind;
                f.move_wind[1] = 0.05f * ps_dg_fog_wind;
                f.move_wind[2] = dir.z * env.wind_velocity * ps_dg_fog_wind;
            }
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
        if (rhi::Resource* tex = dg::fog(f))
        {
            // поверхность (и вид) - только при смене текстуры (новая цель, пересоздание прохода)
            ID3DBaseTexture* cur = t_dg_fog->surface_get();
            if (cur != tex)
                t_dg_fog->surface_set(static_cast<ID3DBaseTexture*>(tex));
            _RELEASE(cur);
            g_dg_fog_ready = true;
            // net718: свет сетки для частиц -> $user$dg_plight
            g_dg_plight_ready = false;
            if (rhi::Resource* pl = dg::fog_particle_light(); pl && t_dg_plight._get())
            {
                ID3DBaseTexture* cp = t_dg_plight->surface_get();
                if (cp != pl)
                    t_dg_plight->surface_set(static_cast<ID3DBaseTexture*>(pl));
                _RELEASE(cp);
                g_dg_plight_ready = true;
            }
            // net583: эпиполярные лучи кадра -> $user$dg_epi (сборка 1 и небо)
            g_dg_epi_ready = false;
            if (rhi::Resource* epi = dg::epipolar_result(); epi && t_dg_epi._get())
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
        if (!r_stage2_on(RSTAGE2_AO) || !dg::gtao(g)) // net1410: этап выключен - затенения нет (AO = 1)
            RCache.ClearRT(rt_ssao_temp, Fcolor{1.f, 1.f, 1.f, 1.f});
        RCache.Invalidate(); // кэши состояний движка не знают, что ставил Diligent
    }
    // net491: объёмный туман - сетка фрокселей (Diligent compute) до сборки 1; сборка 1 берёт s_dg_fog
    // net520: туман считается после солнца (dg_fog_dispatch из rp_sun); здесь - если в этом кадре не было
    if (m_dg_fog_frame != RHost().Frame().dwFrame && r_stage2_on(RSTAGE2_FOG)) // net1410
    {
        steps.next("cb_fog");
        dg_fog_dispatch();
    }
    // net539: таблица неба - здесь, до установки целей неба/сборки: проход Diligent (InvalidateState) снимает
    // привязанные цели, а кэш движка (RCache) о них «помнит» - перед небом весь кадр шёл мимо целей (чёрный экран)
    // net1363: до этого `cb_ao` включал облака (dg_sky_dispatch) и ожидание очереди compute - замер C0 показал
    // cb_ao = pass_gtao (2,2 мс) + pass_clouds (корреляция 1,00); свой шаг, чтобы AO и небо читались отдельно
    steps.next("cb_sky_dg");
    dg::clouds_wait(); // net1116: облака запущены на очереди compute рано (dg_sky_early) - графика ждёт здесь
    dg_sky_dispatch();
    // net503 (G4.1): трава на GPU - данные уровня и сверка с кэшем ЦП (раз в 2 с, r__detail_gpu)
    if (ps_r__detail_gpu && RImplementation.Details && !_menu_pp)
    {
        RImplementation.Details->dg_gpu_frame();
        RCache.Invalidate();
    }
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

    // mm22 (LW12d): кадр лучами начинается заново - его небо: то же, что ниже, но на весь кадр и до кривой экрана
    if (!_menu_pp && lw_path_step(rt_Generic_0_r->dwWidth, rt_Generic_0_r->dwHeight))
    {
        steps.next("cb_lw_path_sky");
        const ref_rt& sky = lw_path_sky_target();
        const int tone = ps_dg_tonemap;
        ps_dg_tonemap = 0; // sky2.ps тогда отдаёт сам свет
        RCache.Invalidate();
        RCache.ClearRT(sky->pRT, {});
        u_setrt(RCache, sky->dwWidth, sky->dwHeight, sky->pRT, nullptr, nullptr, nullptr);
        RCache.set_CullMode(CULL_NONE);
        RCache.set_Stencil(FALSE);
        RHost().Environment().RenderSky();
        RHost().Environment().RenderClouds();
        ps_dg_tonemap = tone;
        RCache.Invalidate();
        LwPathWorld world;
        ID3DBaseTexture* exposure = t_LUM_dest->surface_get();
        world.exposure = exposure;
        world.env = dg::sky_env();
        if (m_dg_cshadow_valid && ps_dg_clouds_shadow > 0.f && g_dg_clouds[0] > 0.f) // dg_cloud_shadow_constants
        {
            world.clouds = dg::clouds_shadow();
            world.cloud_at[0] = m_dg_cshadow_center.x;
            world.cloud_at[1] = m_dg_cshadow_center.y;
            world.cloud_size = m_dg_cshadow_size;
        }
        lw_path_begin(world);
        _RELEASE(exposure);
        RCache.Invalidate();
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
        if (r_stage2_on(RSTAGE2_SKY)) // net1410
            RHost().Environment().RenderSky();

        //	Igor: Render clouds before compine without Z-test
        //	to avoid siluets. HOwever, it's a bit slower process.
        if (r_stage2_on(RSTAGE2_SKY))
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
    if (!_menu_pp && r_stage2_on(RSTAGE2_COMBINE1)) // net1410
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
        // net624: завеса капель у краёв крыш - вид -> карта дождя, сила, дождь сейчас, время, дальность; цвет, шаги
        {
            Fmatrix m_rain;
            m_rain.mul(g_dg_rain_proj, RHost().View().mInvView);
            RCache.set_c("m_dg_rain", m_rain);
            // net735: при капели GPU-частицами (dg_rain_drips) процедурная завеса не нужна
            const bool on = g_dg_rain_valid && ps_dg_curtain > 0.f && g_dg_rain_now > 0.02f && ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF) &&
                !(ps_dg_rain_drips > 0.f && ps_dg_rain_drops > 0.f);
            RCache.set_c("dg_curtain", on ? ps_dg_curtain : 0.f, g_dg_rain_now, std::fmod(RHost().Frame().fTimeGlobal, 1000.f),
                std::max(ps_dg_curtain_dist, 1.f));
            RCache.set_c("dg_curtain2", fogclr.x, fogclr.y, fogclr.z, float(std::clamp(ps_dg_curtain_steps, 4, 64)));
        }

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

    // net632: зонды отражённого света - до SSGI (SSGI видит уже подсвеченное зондами)
    if (RImplementation.o.dg_gbuffer && ps_dg_probe > 0.f && !_menu_pp && r_stage_on(RSTAGE_PROBE)) // net1407
    {
        steps.next("cb_probe");
        const auto& view = RHost().View();
        const auto& env = RHost().Environment().Descriptor();
        Fvector to_sun = env.sun_dir;
        to_sun.invert().normalize_safe();
        const u64 cbp_t0 = frame_census::enabled() ? frame_census::now_ns() : 0; // net879: части cb_probe на ЦП
        const auto cbp_mark = [](const char* name, u64& t) {
            if (!t)
                return;
            const u64 n = frame_census::now_ns();
            frame_census::add_time("cb_probe", name, n - t);
            t = n;
        };
        u64 cbp_t = cbp_t0;
        const bool dirty = probe_update(view.vCameraPosition, to_sun, ps_dg_probe_albedo,
            u32(std::clamp(ps_dg_probe_budget, 1, 512)), ps_dg_probe_lights > 0.f);
        cbp_mark("probe_update", cbp_t);
        if (g_probe.model)
        {
            dg::ProbeInputs g;
            g.color = rt_Generic_0_r->pSurface;
            g.position = rt_Position->pSurface;
            g.normal = rt_Normal->pSurface;
            g.albedo = rt_Color->pSurface;
            g.ao = RImplementation.o.dg_gtao && rt_ssao_temp._get() ? rt_ssao_temp->pSurface : nullptr;
            g.proj[0] = view.mProject._11;
            g.proj[1] = view.mProject._22;
            g.proj[2] = view.mProject._31;
            g.proj[3] = view.mProject._32;
            const Fmatrix& iv = view.mInvView;
            const float rows[12] = {iv._11, iv._21, iv._31, iv._41, iv._12, iv._22, iv._32, iv._42, iv._13, iv._23,
                iv._33, iv._43};
            std::memcpy(g.inv_view, rows, sizeof(rows));
            g.sun = g_probe.sun;
            g.sky = g_probe.sky;
            g.info = g_probe.info;
            g.la = g_probe.la; // net633
            g.lb = g_probe.lb;
            g.tint = g_probe.tint; // net685
            g.vis0 = g_probe.vis0; // net689
            g.vis1 = g_probe.vis1;
            g.vis2 = g_probe.vis2;
            g.vis3 = g_probe.vis3; // net690
            g.vis_on = ps_dg_probe_vis > 0;
            g.light_strength = ps_dg_probe_lights;
            g.dirty = dirty;
            g.w = kPrW;
            g.h = kPrH;
            g.cascades = kPrCas; // net637
            g.spacing = kPrSteps[0];
            g.origin[0] = g_probe.origin[0].x;
            g.origin[1] = g_probe.origin[0].y;
            g.origin[2] = g_probe.origin[0].z;
            g.spacing1 = kPrSteps[1];
            g.origin1[0] = g_probe.origin[1].x;
            g.origin1[1] = g_probe.origin[1].y;
            g.origin1[2] = g_probe.origin[1].z;
            g.sun_color[0] = env.sun_color.x;
            g.sun_color[1] = env.sun_color.y;
            g.sun_color[2] = env.sun_color.z;
            g.sky_color[0] = env.hemi_color.x * ps_dg_probe_sky;
            g.sky_color[1] = env.hemi_color.y * ps_dg_probe_sky;
            g.sky_color[2] = env.hemi_color.z * ps_dg_probe_sky;
            g.amb_color[0] = env.ambient.x;
            g.amb_color[1] = env.ambient.y;
            g.amb_color[2] = env.ambient.z;
            g.strength = ps_dg_probe;
            g.wall_albedo = ps_dg_probe_albedo;
            g.debug = float(ps_dg_probe_debug);
            if (dg::probes(g))
                RCache.Invalidate();
            cbp_mark("probes", cbp_t);
            albedo_frame(*this, g_probe.model ? static_cast<const CDB::MODEL*>(g_probe.model) : nullptr); // net685
            cbp_mark("albedo_frame", cbp_t);
            // net686: кубы отражений (окружение E2)
            if (ps_dg_rcube > 0.f)
            {
                rc_update(view.vCameraPosition, to_sun, ps_dg_probe_albedo, u32(std::clamp(ps_dg_rcube_budget, 1, 16)));
                cbp_mark("rc_update", cbp_t);
                if (!g_rcube.data.empty())
                {
                    dg::RCubeInputs rc;
                    rc.color = rt_Generic_0_r->pSurface;
                    rc.position = rt_Position->pSurface;
                    rc.normal = rt_Normal->pSurface;
                    rc.albedo = rt_Color->pSurface;
                    std::memcpy(rc.proj, g.proj, sizeof(rc.proj));
                    std::memcpy(rc.inv_view, g.inv_view, sizeof(rc.inv_view));
                    rc.slots = kRcSlots;
                    rc.res = kRcRes;
                    rc.data = g_rcube.data.data();
                    rc.upload = g_rcube.upload.data();
                    rc.upload_count = u32(g_rcube.upload.size());
                    // net696: при dg_rcube_capture 0 шейдер не берёт захваченное альбедо (флаг meta[7] гасим в копии)
                    static float meta_send[kRcSlots * 12];
                    std::memcpy(meta_send, g_rcube.meta, sizeof(meta_send));
                    if (ps_dg_rcube_capture <= 0)
                        for (u32 k = 0; k < kRcSlots; ++k)
                            meta_send[k * 12 + 7] = 0.f;
                    rc.meta = meta_send;
                    rc.grid[0] = kRcStep;
                    rc.grid[1] = kRcStepY;
                    rc.grid[2] = float(kRcW);
                    rc.grid[3] = float(kRcH);
                    std::memcpy(rc.sun_color, g.sun_color, sizeof(rc.sun_color));
                    std::memcpy(rc.sky_color, g.sky_color, sizeof(rc.sky_color));
                    rc.strength = ps_dg_rcube;
                    rc.rough0 = ps_dg_pbr_rough0;
                    rc.rough1 = ps_dg_pbr_rough1;
                    rc.gloss = ps_dg_ssr_gloss;
                    rc.metal = ps_dg_pbr ? ps_dg_pbr_metal : 0.f;
                    rc.debug = float(ps_dg_rcube_debug);
                    // net699 (E4.3): свет захвата на GPU - каскады солнца кадра, как у тумана
                    rc.gpu_light = ps_dg_rcube_gpu > 0 && ps_dg_rcube_capture > 0;
                    if (rc.gpu_light && !RImplementation.o.oldshadowcascades && rt_smap_depth._get())
                    {
                        rc.smap = rt_smap_depth->pSurface;
                        rc.cascades = R__NUM_SUN_CASCADES;
                        const Fmatrix tex_adjust = {
                            0.5f, 0.0f, 0.0f, 0.0f,
                            0.0f, -0.5f, 0.0f, 0.0f,
                            0.0f, 0.0f, 1.0f, 0.0f,
                            0.5f, 0.5f, 0.0f, 1.0f};
                        for (u32 c = 0; c < R__NUM_SUN_CASCADES && c < 4; ++c)
                        {
                            Fmatrix m;
                            m.mul(tex_adjust, RImplementation.r_sun.m_sun_cascades[c].xform); // мир -> каскад -> uv
                            std::memcpy(rc.shadow + c * 16, &m, sizeof(float) * 16);
                        }
                        const Fvector& sd = RHost().Environment().Descriptor().sun_dir;
                        rc.sun_dir[0] = sd.x;
                        rc.sun_dir[1] = sd.y;
                        rc.sun_dir[2] = sd.z;
                    }
                    if (dg::rcubes(rc))
                        RCache.Invalidate();
                    cbp_mark("rcubes", cbp_t);
                }
                if (ps_dg_rcube_debug && RHost().Frame().fTimeGlobal - g_rcube.log_time > 5.f)
                {
                    g_rcube.log_time = RHost().Frame().fTimeGlobal;
                    u32 valid = 0, captured = 0;
                    for (int k = 0; k < kRcSlots; ++k)
                    {
                        valid += g_rcube.meta[k * 12 + 3] > 0.5f ? 1 : 0;
                        captured += g_rcube.meta[k * 12 + 7] > 0.5f ? 1 : 0; // net695
                    }
                    DiagMsg("~ dg: rcubes: computed %u in 5 s, valid %u of %d, captured %u, job %.2f ms (peak, background)",
                        g_rcube.computed, valid, kRcSlots, captured, g_rcube.job_ms);
                    g_rcube.computed = 0;
                    g_rcube.job_ms = 0.f;
                }
            }
            const float now = RHost().Frame().fTimeGlobal;
            if (ps_dg_probe_debug && now - g_probe.log_time > 5.f)
            {
                g_probe.log_time = now;
                u32 in = 0;
                for (const auto& [k, tr] : g_probe.tracks)
                    in += tr.in ? 1 : 0;
                DiagMsg("~ dg: probes: main %.2f ms, job %.2f ms (peak, background), computed %u (by lights %u), cache %u, "
                    "facing %s, lights %u near, %u baked",
                    g_probe.ms, g_probe.job_ms, g_probe.computed, g_probe.relit, u32(g_probe.cache.size()),
                    g_probe.sign > 0.f ? "+" : "-", u32(g_probe.tracks.size()), in);
                g_probe.job_ms = 0.f;
                g_probe.computed = 0;
                g_probe.relit = 0;
                g_probe.ms = 0.f;
            }
        }
    }
    // net630: SSGI - отражённый свет (до SSR: отражения видят уже подсвеченное)
    if (RImplementation.o.dg_gbuffer && ps_dg_ssgi > 0.f && !_menu_pp && r_stage_on(RSTAGE_SSGI)) // net1407
    {
        steps.next("cb_ssgi");
        const auto& view = RHost().View();
        dg::SsgiInputs g;
        g.color = rt_Generic_0_r->pSurface;
        g.position = rt_Position->pSurface;
        g.normal = rt_Normal->pSurface;
        g.albedo = rt_Color->pSurface;
        g.proj[0] = view.mProject._11;
        g.proj[1] = view.mProject._22;
        g.proj[2] = view.mProject._31;
        g.proj[3] = view.mProject._32;
        g.strength = ps_dg_ssgi;
        g.radius = ps_dg_ssgi_radius;
        g.rays = ps_dg_ssgi_rays;
        g.steps = ps_dg_ssgi_steps;
        g.thickness = ps_dg_ssgi_thick;
        g.debug = float(ps_dg_ssgi_debug);
        g.half = ps_dg_ssgi_half != 0; // net634
        g.frame = RHost().Frame().dwFrame;
        if (dg::ssgi(g))
            RCache.Invalidate();
    }
    // net478: SSR - отражения непрозрачного в экранном пространстве (G-буфер 2), до прозрачного и снимка TAA
    if (RImplementation.o.dg_gbuffer && ps_dg_ssr > 0.f && !_menu_pp && r_stage_on(RSTAGE_SSR)) // net1407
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
        s.wet_rough = ps_dg_wet_rough; // net1030
        s.wet_film = ps_dg_wet_film; // net1034
        s.glossy = ps_dg_ssr_glossy > 0.f; // net603
        s.glossy_bias = ps_dg_ssr_glossy;
        s.hiz = ps_dg_ssr_hiz != 0; // net604
        s.frame = RHost().Frame().dwFrame;
        if (dg::ssr(s))
            RCache.Invalidate();
    }
    // net1105 (GI G4): освещение кэша излучения (захват альбедо с G-буфера, солнце и небо в ячейки) - каждый кадр при dg_gi 1
    if (RImplementation.o.dg_gbuffer && ps_dg_gi > 0 && dg::gi_active() && !_menu_pp)
    {
        const auto& view = RHost().View();
        const auto& env = RHost().Environment().Descriptor();
        Fmatrix iv;
        iv.invert(view.mView);
        dg::GiLightInputs gl;
        gl.position = rt_Position->pSurface;
        gl.albedo = rt_Color->pSurface;
        gl.normal = rt_Normal->pSurface; // net1106
        dg::GiLightParams& lp = gl.params;
        lp.proj[0] = view.mProject._11;
        lp.proj[1] = view.mProject._22;
        lp.proj[2] = view.mProject._31;
        lp.proj[3] = view.mProject._32;
        const Fvector* axes[4] = {&iv.i, &iv.j, &iv.k, &iv.c};
        float* outs[4] = {lp.right, lp.up, lp.fwd, lp.cam};
        for (int a = 0; a < 4; ++a)
        {
            outs[a][0] = axes[a]->x;
            outs[a][1] = axes[a]->y;
            outs[a][2] = axes[a]->z;
        }
        Fvector to_sun = env.celestial ? env.sky_sun_dir : env.sun_dir; // как у атмосферы (net551): ночью - луна
        to_sun.invert().normalize_safe();
        lp.to_sun[0] = to_sun.x;
        lp.to_sun[1] = to_sun.y;
        lp.to_sun[2] = to_sun.z;
        lp.sun[0] = env.sun_color.x;
        lp.sun[1] = env.sun_color.y;
        lp.sun[2] = env.sun_color.z;
        lp.sky[0] = env.ambient.x + env.hemi_color.x;
        lp.sky[1] = env.ambient.y + env.hemi_color.y;
        lp.sky[2] = env.ambient.z + env.hemi_color.z;
        lp.albedo_default = ps_dg_gi_albedo;
        lp.diffuse = ps_dg_gi_diffuse; // net1106 (G5)
        lp.frame = u32(RHost().Frame().dwFrame);
        lp.light_split = u32(std::max(ps_dg_gi_light_split, 1)); // net1121
        if (dg::gi_light(gl))
            RCache.Invalidate();
        if (ps_dg_gi_diffuse > 0)
        {
            dg::GiApplyInputs ga;
            ga.color = rt_Generic_0_r->pSurface;
            ga.position = rt_Position->pSurface;
            ga.normal = rt_Normal->pSurface;
            ga.albedo = rt_Color->pSurface;
            std::memcpy(ga.right, lp.right, sizeof(ga.right));
            std::memcpy(ga.up, lp.up, sizeof(ga.up));
            std::memcpy(ga.fwd, lp.fwd, sizeof(ga.fwd));
            ga.scale = ps_dg_gi_diffuse_scale;
            ga.mode = ps_dg_gi_diffuse;
            if (dg::gi_apply(ga))
                RCache.Invalidate();
        }
        if (ps_dg_gi_spec > 0) // net1107 (G6)
        {
            dg::GiSpecInputs gs;
            gs.color = rt_Generic_0_r->pSurface;
            gs.position = rt_Position->pSurface;
            gs.normal = rt_Normal->pSurface;
            gs.albedo = rt_Color->pSurface;
            std::memcpy(gs.proj, lp.proj, sizeof(gs.proj));
            std::memcpy(gs.right, lp.right, sizeof(gs.right));
            std::memcpy(gs.up, lp.up, sizeof(gs.up));
            std::memcpy(gs.fwd, lp.fwd, sizeof(gs.fwd));
            std::memcpy(gs.cam, lp.cam, sizeof(gs.cam));
            gs.strength = ps_dg_gi_spec_scale;
            gs.rough0 = ps_dg_pbr_rough0;
            gs.rough1 = ps_dg_pbr_rough1;
            gs.gloss = ps_dg_ssr_gloss;
            gs.metal = ps_dg_pbr ? ps_dg_pbr_metal : 0.f;
            gs.max_rough = ps_dg_ssr_rough;
            gs.frame = lp.frame;
            gs.mode = ps_dg_gi_spec;
            if (dg::gi_spec(gs))
                RCache.Invalidate();
        }
    }
    // net1101 (GI G2d): отладочный вид SDF поверх кадра (dg_gi_view)
    if (RImplementation.o.dg_gbuffer && ps_dg_gi_view > 0 && !_menu_pp)
    {
        const auto& view = RHost().View();
        Fmatrix iv;
        iv.invert(view.mView);
        dg::GiViewInputs gv;
        gv.color = rt_Generic_0_r->pSurface;
        gv.position = rt_Position->pSurface;
        gv.proj[0] = view.mProject._11;
        gv.proj[1] = view.mProject._22;
        gv.proj[2] = view.mProject._31;
        gv.proj[3] = view.mProject._32;
        const Fvector* axes[4] = {&iv.i, &iv.j, &iv.k, &iv.c};
        float* outs[4] = {gv.right, gv.up, gv.fwd, gv.cam};
        for (int a = 0; a < 4; ++a)
        {
            outs[a][0] = axes[a]->x;
            outs[a][1] = axes[a]->y;
            outs[a][2] = axes[a]->z;
        }
        gv.mode = ps_dg_gi_view;
        if (dg::gi_view(gv))
            RCache.Invalidate();
    }
    // net480: снимок непрозрачного (с SSR) для воды - water.ps (прозрачное, рисуется в этот же кадр) ищет в нём
    // отражение лучом по rt_Position
    // net666: и для воды по толщине (дно - из снимка)
    // net1062 (GB2): и для стеклоблоков (ps_r_gb_seen - в кадре есть прозрачный проход блока; без снимка там был мусор/красный)
    const bool gb_seen = ps_r_gb_seen != 0;
    ps_r_gb_seen = 0;
    if (RImplementation.o.dg_gbuffer && (ps_dg_ssr_water > 0.f || ps_dg_water > 0.f || gb_seen) && !_menu_pp &&
        rt_dg_scene._get() && r_stage2_on(RSTAGE2_SCENE_COPY)) // net1410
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
        // net1410: этап выключен - прозрачное проходится без записи цвета (списки чистит их рисование)
        if (!r_stage2_on(RSTAGE2_FORWARD))
            RCache.set_ColorWriteEnable(FALSE);
        RImplementation.render_forward();
        if (!r_stage2_on(RSTAGE2_FORWARD))
            RCache.set_ColorWriteEnable();
                    RHost().OnRenderPPUI_main(); // PP-UI
    }

    //	Igor: for volumetric lights
    //	combine light volume here
    if (m_bHasActiveVolumetric && r_stage_on(RSTAGE_VOLUMETRIC)) // net1407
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

    bool dg_upscaled = false; // net445: DLSS-SR уже вывел кадр в rt_Generic_0 (полный)
    // net437: TAA на Diligent - кадр (rt_Generic_0: LDR после прозрачного) копится с историей; до bloom и сборки
    if (RImplementation.taa().on && !_menu_pp && r_stage2_on(RSTAGE2_TAA)) // net1410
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
            DiagMsg("~ dg: taa proj: view _31 %.6f _32 %.6f | unjittered _31 %.6f _32 %.6f | jitter expects %+.6f %+.6f",
                proj_view[0], proj_view[1], taa.project._31, taa.project._32,
                2.f * taa.jitter[0] / float(RHost().Frame().dwWidth), -2.f * taa.jitter[1] / float(RHost().Frame().dwHeight)); // net500
            DiagMsg("~ dg: taa check: now ndc (%.4f, %.4f) w %.3f | prev ndc (%.4f, %.4f) w %.3f | jitter (%.3f, %.3f)%s",
                now.x / now.w, now.y / now.w, now.w, was.x / was.w, was.y / was.w, was.w, taa.jitter[0], taa.jitter[1],
                taa.reset ? " reset" : "");
            for (int r = 0; r < 4; ++r)
                DiagMsg("~ dg: taa reproject[%d] = %.4f %.4f %.4f %.4f | project[%d] = %.4f %.4f %.4f %.4f", r,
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
    // mm22 (LW12d): кадр лучами - вместо собранного, до частиц и сияния: сияние считается уже с него
    if (!_menu_pp)
    {
        steps.next("cb_lw_path");
        ID3DBaseTexture* fog = g_dg_fog_ready ? t_dg_fog->surface_get() : nullptr;
        ID3DBaseTexture* exposure = t_LUM_dest->surface_get();
        if (lw_path_draw(rt_Generic_0->pSurface, rt_Generic_1->pSurface, fog, exposure))
            RCache.Invalidate();
        _RELEASE(exposure);
        if (fog)
            _RELEASE(fog);
    }
    steps.next("cb_particles"); // net893: GPU-частицы (брызги дождя, попадания) - отдельно от bloom
    // net721 (F4.0): брызги дождя - GPU-частицы; рождение по карте дождя (только при мокрых поверхностях: карта
    // рисуется лишь тогда), после TAA - как пылинки; net723 (F4.1): и частицы попаданий (следы на статике)
    if (RImplementation.o.dg_gbuffer && !_menu_pp && r_stage_on(RSTAGE_PARTICLES)) // net1407
    {
        static float hits[64 * 8];
        RImplementation.dg_fx_config(); // net725: виды и классы (раз в секунду - дата файла)
        const u32 hit_n = RImplementation.dg_fx_take(hits, 64);
        // net726 (A1): проба источника - 2 м перед камерой, вверх, 40 частиц/с; затем источники кадра
        if (ps_dg_particles_test > 0)
        {
            Fvector p, up;
            p.mad(RHost().View().vCameraPosition, RHost().View().vCameraDirection, 2.f);
            up.set(0.f, 1.f, 0.f);
            RImplementation.dg_stream_add(p, up, ps_dg_particles_test + 1, 40.f);
        }
        static float streams[64 * 8];
        const u32 stream_n = RImplementation.dg_stream_take(streams, 64);
        const u32 field_n = dg_fields_frame(); // net727 (A2); net737: общий с туманом
        const float* fields = g_dg_fields;
        const auto& view = RHost().View();
        const auto& env = RHost().Environment().Descriptor();
        dg::GpuParticleInputs s;
        s.color = rt_Generic_0->pSurface;
        s.position = rt_Position->pSurface;
        const bool wet = ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF) && g_dg_rain_valid && rt_smap_rain;
        // net735: и после дождя, пока мокро (капель с крыш) - карта последнего дождя
        s.rain_map = wet && (g_dg_rain_now > 0.02f || g_dg_wet > 0.05f) ? rt_smap_rain->pSurface : nullptr;
        const Fmatrix& rp = g_dg_rain_proj;
        const float rr[12] = {rp._11, rp._21, rp._31, rp._41, rp._12, rp._22, rp._32, rp._42, rp._13, rp._23, rp._33, rp._43};
        std::memcpy(s.rain_proj, rr, sizeof(rr));
        s.proj[0] = view.mProject._11;
        s.proj[1] = view.mProject._22;
        const Fmatrix& iv = view.mInvView;
        const float rows[12] = {iv._11, iv._21, iv._31, iv._41, iv._12, iv._22, iv._32, iv._42, iv._13, iv._23,
            iv._33, iv._43};
        std::memcpy(s.inv_view, rows, sizeof(rows));
        s.cam[0] = view.vCameraPosition.x;
        s.cam[1] = view.vCameraPosition.y;
        s.cam[2] = view.vCameraPosition.z;
        s.view_dir[0] = view.vCameraDirection.x;
        s.view_dir[1] = view.vCameraDirection.y;
        s.view_dir[2] = view.vCameraDirection.z;
        s.time = std::fmod(RHost().Frame().fTimeGlobal, 600.f);
        s.dt = RHost().Frame().fTimeDelta;
        s.rain = g_dg_rain_now;
        s.rate = ps_dg_splash_rate;
        s.distance = std::min(ps_dg_splash_dist, std::max(ps_r3_dyn_wet_surf_far, 2.f)); // дальше карты дождя нет
        s.strength = ps_dg_splash;
        s.size = ps_dg_splash_size;
        s.debug = ps_dg_splash_debug;
        if (g_dg_plight_ready)
        {
            s.fog_near = 0.5f;
            s.fog_k = 1.f / std::log(std::max(ps_dg_fog_far, 1.f) / 0.5f);
        }
        s.fallback[0] = env.fog_color.x;
        s.fallback[1] = env.fog_color.y;
        s.fallback[2] = env.fog_color.z;
        s.hits = hit_n ? hits : nullptr;
        s.hit_count = hit_n;
        s.hit_scale = ps_dg_impact;
        s.kinds = RImplementation.m_dg_pkinds;
        s.classes = RImplementation.m_dg_pclasses;
        s.streams = stream_n ? streams : nullptr;
        s.stream_count = stream_n;
        // net727 (A2): ветер мира (как у пылинок) - для частиц целиком, порывистость 0,5; поля - аномалии и тела
        {
            const float ws = (env.world_wind_speed > 0.f ? env.world_wind_speed : env.wind_velocity) * ps_dg_particles_wind;
            const float wd = env.world_wind_speed > 0.f ? env.world_wind_dir : env.wind_direction;
            Fvector wv;
            wv.setHP(wd, 0.f);
            s.wind[0] = wv.x * ws;
            s.wind[1] = 0.f;
            s.wind[2] = wv.z * ws;
            s.wind[3] = 0.5f;
        }
        s.fields = field_n ? fields : nullptr;
        s.field_count = field_n;
        // net729 (A3): солнце для клубов - направление на солнце, сила по высоте (ночью нет)
        {
            Fvector sd = env.sun_dir;
            sd.invert();
            sd.normalize_safe();
            s.sun[0] = sd.x;
            s.sun[1] = sd.y;
            s.sun[2] = sd.z;
            s.sun[3] = 0.6f * std::clamp(sd.y * 3.f, 0.f, 1.f);
        }
        s.haze = ps_dg_particles_haze; // net730
        s.fall_count = ps_dg_rain_drops; // net734
        s.fall_size = ps_dg_rain_drop_size;
        s.drip_rate = ps_dg_rain_drips; // net735
        s.wet = g_dg_wet;
        // net736: круги на воде - карта воды (та же, что у дымки; 16 новых ячеек за кадр)
        if (s.rain_map && g_dg_rain_now > 0.02f)
            if (const float* wm = water_update(view.vCameraPosition, 16))
            {
                s.water = wm;
                s.water_w = kWaW;
                s.water_cell = kWaCell;
                s.water_origin[0] = g_water.origin.x;
                s.water_origin[1] = g_water.origin.y;
            }
        if (dg::gpu_particles(s))
            RCache.Invalidate();
    }
    steps.next("cb_motes"); // net893: искры и пылинки в лучах
    // net644: искры в луче фонаря и ламп - после TAA (редкие подвижные точки TAA стёр бы), в полном разрешении
    // net719: и пылинки в лучах солнца (без источников кадра)
    if (RImplementation.o.dg_gbuffer && ps_dg_motes > 0.f && !_menu_pp && r_stage_on(RSTAGE_MOTES) && // net1407
        (!RImplementation.m_dg_fog_lights.empty() || (ps_dg_motes_sun > 0.f && g_dg_plight_ready)))
    {
        const auto& view = RHost().View();
        const auto& env = RHost().Environment().Descriptor();
        // светлее вокруг - искры слабее: окружающий + небо + солнце по высоте
        const float sun_el = std::clamp(-(env.celestial ? env.sky_sun_dir.y : env.sun_dir.y) * 3.f, 0.f, 1.f);
        const auto lum = [](const auto& c) { return 0.3f * c.x + 0.59f * c.y + 0.11f * c.z; }; // Fvector и Fvector4 (hemi)
        const float around = lum(env.ambient) + 0.5f * lum(env.hemi_color) + lum(env.sun_color) * sun_el;
        dg::MotesInputs m;
        m.color = rt_Generic_0->pSurface;
        m.position = rt_Position->pSurface;
        m.proj[0] = view.mProject._11;
        m.proj[1] = view.mProject._22;
        const Fmatrix& iv = view.mInvView;
        const float rows[12] = {iv._11, iv._21, iv._31, iv._41, iv._12, iv._22, iv._32, iv._42, iv._13, iv._23,
            iv._33, iv._43};
        std::memcpy(m.inv_view, rows, sizeof(rows));
        m.cam[0] = view.vCameraPosition.x;
        m.cam[1] = view.vCameraPosition.y;
        m.cam[2] = view.vCameraPosition.z;
        const float t = std::fmod(RHost().Frame().fTimeGlobal, 600.f);
        m.time = t;
        m.lights = RImplementation.m_dg_fog_lights.empty() ? nullptr : &RImplementation.m_dg_fog_lights[0].x;
        m.light_count = u32(RImplementation.m_dg_fog_lights.size() / 3);
        m.strength = ps_dg_motes / (1.f + around * std::max(ps_dg_motes_contrast, 0.f));
        // net646: в движении (бег, поворот) - тусклее: точки после TAA рябят и кажутся снегом
        {
            static Fvector prev_pos{}, prev_dir{};
            static bool has_prev = false;
            const float dtf = std::max(RHost().Frame().fTimeDelta, 1e-3f);
            float motion = 0.f;
            if (has_prev && prev_pos.distance_to(view.vCameraPosition) < 5.f)
                motion = prev_pos.distance_to(view.vCameraPosition) / dtf * 0.25f +
                    prev_dir.distance_to(view.vCameraDirection) / dtf * 1.5f;
            prev_pos = view.vCameraPosition;
            prev_dir = view.vCameraDirection;
            has_prev = true;
            static float motion_s = 0.f;
            motion_s += (motion - motion_s) * std::min(dtf * 6.f, 1.f);
            m.strength /= 1.f + motion_s * std::max(ps_dg_motes_motion, 0.f);
        }
        // net646: где - в помещении (карта «под крышей» тумана) и в тумане: короткая дальность тумана погоды,
        // дымка над водой, дождь
        if (ps_dg_fog_indoor_map && g_indoor.model)
        {
            m.indoor = g_indoor.data;
            m.indoor_w = kInW;
            m.indoor_h = kInH;
            m.indoor_cell = kInCell;
            m.indoor_origin[0] = g_indoor.origin.x;
            m.indoor_origin[1] = g_indoor.origin.y;
            m.indoor_origin[2] = g_indoor.origin.z;
        }
        // net873: снаружи в дождь пылинок нет - дождь прибивает пыль, капли в луче - сам дождь (было: дождь давал
        // их больше); под крышей (карта) - как были. Дождь от 0,5 - снаружи совсем без них
        const float rain_out = 1.f - std::clamp(env.rain_density * 2.f, 0.f, 1.f);
        m.fogness = (std::clamp((250.f - env.fog_distance) / 150.f, 0.f, 1.f) + g_dg_mist) * rain_out;
        m.cap = ps_dg_motes_cap;
        m.min_light = ps_dg_motes_min; // net894
        m.cell = ps_dg_motes_cell;
        // гуще в тумане и дымке над водой (net873: дождь - не гуще)
        m.density = ps_dg_motes_density * std::clamp(0.5f + env.fog_density + g_dg_mist, 0.3f, 2.f);
        m.distance = ps_dg_motes_dist;
        m.size = ps_dg_motes_size;
        m.twinkle = 0.35f; // net646: мягче (было 0,6)
        m.anisotropy = 0.45f; // net646: против света не так резко (было 0,6)
        // снос ветром (медленно, 0,15 скорости ветра мира) и колыхание
        const float ws = (env.world_wind_speed > 0.f ? env.world_wind_speed : env.wind_velocity) * 0.15f + 0.05f;
        const float wd = env.world_wind_speed > 0.f ? env.world_wind_dir : env.wind_direction;
        Fvector wv;
        wv.setHP(wd, 0.f);
        m.wind[0] = wv.x * ws * t;
        m.wind[1] = -0.02f * t; // оседают
        m.wind[2] = wv.z * ws * t;
        m.wind[3] = 0.25f;
        // net719: пылинки в лучах солнца - сила без ослабления окружением (луч в тёмном зале), но в движении тише
        if (ps_dg_motes_sun > 0.f && g_dg_plight_ready)
        {
            m.sun_dir[0] = env.sun_dir.x;
            m.sun_dir[1] = env.sun_dir.y;
            m.sun_dir[2] = env.sun_dir.z;
            m.sun_color[0] = env.sun_color.x;
            m.sun_color[1] = env.sun_color.y;
            m.sun_color[2] = env.sun_color.z;
            m.sun_strength = ps_dg_motes_sun * ps_dg_motes * (m.strength * (1.f + around * std::max(ps_dg_motes_contrast, 0.f))) /
                std::max(ps_dg_motes, 1e-3f);
            m.sun_distance = ps_dg_motes_sun_dist;
            m.fog_near = 0.5f;
            m.fog_k = 1.f / std::log(std::max(ps_dg_fog_far, 1.f) / 0.5f);
        }
        // net873: снаружи пылинок нет (дождь, ясно) и карты «под крышей» нет - прохода нет
        if ((m.fogness > 0.f || m.indoor) && dg::motes(m))
            RCache.Invalidate();
    }
    // for msaa we need a resolved color buffer - Holger
    steps.next("cb_bloom"); // net893: сам bloom
    if (r_stage2_on(RSTAGE2_BLOOM))
        phase_bloom(); // HDR RT invalidated here
    else
    {
        // net1410: этап выключен - цель bloom чёрная, итоговая сборка ничего не добавит
        RCache.ClearRT(rt_Bloom_1, {});
        RCache.ClearRT(rt_Bloom_2, {});
    }

    // RImplementation.rmNormal();
    // u_setrt(rt_Generic_1,0,0,get_base_zb());

    // Distortion filter
    auto& dsgraph = RImplementation.get_imm_context();
    BOOL bDistort = RImplementation.o.distortion_enabled; // This can be modified
    {
        if ((0 == dsgraph.mapDistort.size()) && !_menu_pp)
            bDistort = FALSE;
        if (!r_stage_on(RSTAGE_DISTORT)) // net1407
        {
            bDistort = FALSE;
            // net1408: список искажений чистит проход, который его рисует; этап выключен - чистим сами,
            // иначе список копится по кадрам (VERIFY mapDistort.empty() в конце CRender::Render)
            dsgraph.mapDistort.clear();
        }
        if (bDistort)
        {
            steps.next("cb_distort");
            PIX_EVENT(render_distort_objects);
            u_setrt(RCache, rt_Generic_1_r, nullptr, nullptr, rt_MSAADepth); // Now RT is a distortion mask
            RCache.ClearRT(rt_Generic_1_r, color_rgba(127, 127, 0, 127));
            RCache.set_CullMode(CULL_CCW);
            RCache.set_Stencil(FALSE);
            RCache.set_ColorWriteEnable();
            // net444: маска искажений - по глубине сцены, в её разрешении; затем растянуть
            if (RImplementation.dg_scaled())
                RImplementation.dg_scene_frame(true);
            dsgraph.render_distort();
            if (RImplementation.dg_scaled())
            {
                RImplementation.dg_scene_frame(false);
                dg::blit(rt_Generic_1_r->pSurface, rt_Generic_1->pSurface);
                RCache.Invalidate();
            }
        }
    }

    RCache.set_Stencil(FALSE);

    // net1409: разбор кадра (r_view): вместо собранного кадра - один из буферов. Здесь, перед итоговой сборкой:
    // G-буфер ещё цел (сборка 2 пишет LDR в rt_Color), а rt_Generic_0 - то, что она возьмёт на вход.
    if (ps_r_view > 0 && !_menu_pp)
    {
        steps.next("cb_view");
        dg::FrameViewInputs view;
        view.mode = ps_r_view;
        view.color = rt_Color->pSurface;
        view.position = rt_Position->pSurface;
        view.normal = rt_Normal._get() ? rt_Normal->pSurface : nullptr;
        view.accum = rt_Accumulator->pSurface;
        view.ao = rt_ssao_temp._get() ? rt_ssao_temp->pSurface : nullptr;
        view.output = rt_Generic_0->pSurface;
        view.gbuffer_opt = RImplementation.o.gbuffer_opt;
        if (dg::frame_view(view))
            RCache.Invalidate();
    }
    // mm19 (LW12b): мир библиотеки лучами - сверка с G-буфером (lw_rt_view)
    if (!_menu_pp)
    {
        steps.next("cb_lw_rays");
        LwRayTargets rays;
        rays.color = rt_Color->pSurface;
        rays.position = rt_Position->pSurface;
        rays.normal = rt_Normal._get() ? rt_Normal->pSurface : nullptr;
        rays.output = rt_Generic_0->pSurface;
        if (lw_draw_rays(rays))
            RCache.Invalidate();
    }

    steps.next("cb_combine2"); // итоговая сборка: AA, размытие в движении, DOF, искажения
    // PP enabled ?
    //	Render to RT texture to be able to copy RT even in windowed mode.
    BOOL PP_Complex = u_need_PP();
    if (_menu_pp)
        PP_Complex = FALSE;

    // HOLGER - HACK
    PP_Complex = TRUE;

    // Combine everything + perform AA
    if (RImplementation.o.msaa || RImplementation.dg_scaled()) // net444: rt_Color - цель сцены, итог - в rt_Generic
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
        if (r_stage_on(RSTAGE_FLARES)) // net1407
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
