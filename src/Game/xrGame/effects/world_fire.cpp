#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net412 (F7, doc/fx_plan.md): огонь мира в игре - см. world_fire.h
// net413: запас распространения на поджог, пятна топлива, предел горящих (FireModel.h); у клиента - ближние клетки
// первыми, дальние реже (LOD), зеркало горящих отдельно от сгоревших.
// net414: после огня у клиента - угли и тление на только что сгоревших клетках, выжженные пятна (след на
// статике, блоками); строка отчёта - пока горит и один раз после.
// net416: горящие тела - живой или труп, постоявший в огне, загорается: горит body_burn_time (труп дольше), жжёт
// живого, поджигает траву под собой (бегущий - тянет за собой огонь); дождь гасит быстрее. Список горящих тел
// клиентам - в GE_WORLD_FIRE; клиент рисует огонь и дым на случайных костях.
// net417: костры. Горит или нет - решают скрипты хоста (смарты); у клиента-марионетки скриптов нет - сервер шлёт
// состояния костров (изменения - сразу, все - раз в campfire_sync_period и при подключении). Горящий костёр поджигает
// того, кто в нём стоит (как горящая клетка), взрыв рядом разбрасывает угли в траву; огонь травы или горящее тело
// рядом зажигает потухший костёр.
#include "world_fire.h"

#include "effects/event_particles.h"
#include "level/Level.h"
#include "mp/protocol/world_fire.h"
#include "objects/base/entity_alive.h"
#include "objects/base/GameObject.h"
#include "Engine/xrEngine/device.h"
#include "physics/Hit.h"
#include "server/xrServer.h"
#include "Engine/xrEngine/world/FireModel.h"
#include "Engine/xrEngine/world/World.h"
#include "Engine/xrEngine/materials/GameMtlLib.h"
#include "Core/xrCore/frame_census.h"
#include "Engine/xrEngine/api/render/FactoryPtr.h" // net414
#include "Engine/xrEngine/api/render/WallMarkArray.h"
#include "Engine/xrEngine/api/render/Kinematics.h" // net416
#include "objects/base/zone_api.h" // net417/net1217: костёр - ICampfire

namespace
{
// net1327: костёр - зона с поведением костра (CCustomZone::cast_campfire), класса CZoneCampfire нет
ICampfire* as_campfire(IGameObject* O)
{
    CGameObject* G = O ? smart_cast<CGameObject*>(O) : nullptr;
    return G ? G->cast_campfire() : nullptr;
}
} // namespace
#include "objects/base/GameObject.h"
#include "Engine/xrEngine/IGame_Persistent.h" // net731: SpatialSpace
#include "Engine/xrEngine/api/render/Render.h" // net530: свет огня

#include <memory>

namespace fire_world
{
XRGAMEPLAY_DATA int fire_world_enable = 1;

namespace
{
using world::fire::CellState;
using mp::protocol::FireCell;
using mp::protocol::FireObject; // net416
using mp::protocol::Campfire; // net417
using mp::protocol::FireCellState;
using mp::protocol::WorldFire;

// Настройки (configs\fx\fire.ltx, секция [fire]) и топливо по материалам земли ([fire_fuel]: материал = топливо,
// сухость; имя - подстрока имени материала gamemtl)
struct Settings
{
    world::fire::Params model;
    float step{0.1f}; // с - шаг модели
    float damage_per_second{0.4f}; // урон огнём в секунду при силе 1
    float damage_period{0.5f};
    float damage_height{1.8f}; // м над землёй клетки
    float explosion_radius_k{0.4f}; // доля радиуса взрывной волны
    float explosion_radius_max{4.f};
    float explosion_heat{1.7f};
    float snapshot_period{3.f}; // с - все горящие клетки удалённым клиентам
    float spread_per_ignition{1500.f}; // net413: новых горящих клеток на поджог (0 - без предела)
    float draw_distance{150.f};
    u32 draw_cells_max{300};
    float lod_distance{35.f}; // net413: м - дальше каждая 4-я клетка, дальше двух - каждая 16-я (частиц реже)
    // net414: угли и тление - с после выгорания, ближе, м, не больше клеток
    float ember_time{30.f};
    float ember_distance{60.f};
    u32 ember_cells_max{200};
    // net414: выжженные пятна - блок, м; доля сгоревших клеток блока; размер следа к блоку; след (wm)
    float scorch_block{2.f};
    float scorch_fill{0.5f};
    float scorch_size_k{0.6f};
    // net416: горящие тела. Загорается, набрав body_ignite_exposure (с x сила клетки) в горящей клетке; горит
    // body_burn_time (труп - corpse_burn_time), пока стоит в огне - не меньше 3 с; дождь 1 гасит в 1 +
    // body_rain_extinguish раз быстрее; живому - урон body_damage_per_second x сила; трава под телом - тепло
    // body_spread_heat (0 - не поджигает). Картинка: ближе body_draw_distance, не больше body_draw_max тел;
    // поток огня - body_flame_rate клеток огня на тело, по body_bones случайным костям за кадр, размер body_scale
    float body_ignite_exposure{1.f};
    float body_burn_time{10.f};
    float corpse_burn_time{25.f};
    float body_rain_extinguish{2.f};
    float body_damage_per_second{0.06f};
    float body_spread_heat{1.6f};
    float body_draw_distance{80.f};
    u32 body_draw_max{16};
    float body_flame_rate{3.f};
    u32 body_bones{3};
    float body_scale{0.5f};
    // net417: костры - поджигает стоящего ближе campfire_radius (м по земле, до 1,5 м по высоте); взрыв ближе
    // campfire_scatter_distance - угли в траву: campfire_scatter_count очагов на 2..campfire_scatter_range м,
    // каждому запас campfire_scatter_spread; потухший костёр зажигает горящая клетка рядом или горящее тело ближе 1 м;
    // состояния всех костров клиентам - раз в campfire_sync_period, с
    float campfire_radius{0.7f};
    float campfire_scatter_distance{3.f};
    u32 campfire_scatter_count{3};
    float campfire_scatter_range{4.f};
    float campfire_scatter_spread{300.f};
    float campfire_sync_period{10.f};
    // net731 (B2): погода и костёр под открытым небом (крыша - луч вверх до 15 м): дождь не слабее campfire_rain_min
    // мочит - гаснет за campfire_rain_time с при дожде 1 (под навесом горит); ветер не слабее campfire_wind_out м/с -
    // гаснет с вероятностью campfire_wind_chance в секунду. Погашенный погодой зажигается снова через
    // campfire_relight_min..max с после (дождь слабее 0,1 и ветер стих), если рядом (campfire_relight_radius м) есть живой
    float campfire_rain_min{0.3f};
    float campfire_rain_time{40.f};
    float campfire_wind_out{14.f};
    float campfire_wind_chance{0.05f};
    float campfire_relight_min{60.f};
    float campfire_relight_max{180.f};
    float campfire_relight_radius{6.f};
    // net530: свет огня (трава и тела) - до light_max точечных источников без тени на скопления горящих клеток
    // (сетка light_cluster м), ближе light_distance м; дальность 2,5 м + light_range_k x sqrt(клеток) (до
    // light_range_max), яркость light_brightness x сила, цвет light_color, мерцание light_flicker (0..1)
    u32 light_max{8};
    float light_cluster{6.f};
    float light_distance{60.f};
    float light_range_k{1.5f};
    float light_range_max{12.f};
    float light_brightness{1.6f};
    Fvector light_color{1.f, 0.55f, 0.2f};
    float light_flicker{0.35f};
    shared_str scorch_marks; // load(): по умолчанию wm\wm_grenade (shared_str - не при статической инициализации)
    struct FuelEntry
    {
        shared_str material;
        float fuel, dryness;
    };
    xr_vector<FuelEntry> fuel;
};

Settings g_set;
bool g_loaded{};

// ----------------------------------------------------------------- сервер
std::unique_ptr<world::fire::Model> g_model;
const void* g_model_level{};
float g_accum{}, g_damage_accum{}, g_snapshot_accum{}, g_report_accum{};
bool g_snapshot_burning{}; // net413: в последнем снимке были горящие - когда погаснет всё, послать пустой
bool g_report_burning{}; // net414: в прошлой строке отчёта горело - ещё одна строка, потом тихо

// net416: горящие тела (сервер): сколько осталось гореть, сила (к концу - гаснет); набранный огонь ещё не горящих
struct BurningBody
{
    float time;
    float sent_intensity; // сила, о которой сказали клиентам
};
xr_unordered_map<u16, BurningBody> g_bodies;
xr_unordered_map<u16, float> g_exposure;
bool g_bodies_dirty{};
u64 g_bodies_lit{};
// net416: зеркало горящих тел (клиент и хост)
xr_vector<FireObject> g_body_mirror;

// net417: костры уровня (сервер) - раз в секунду; что о них сказали удалённым клиентам
struct CampfireState
{
    u16 id;
    Fvector pos;
    bool on;
};
xr_vector<CampfireState> g_campfires;
// net731 (B2): погода у костра (сервер): намокание, погашен погодой, когда зажечь снова, крыша (-1 - не проверена)
struct CampfireWeather
{
    float wet{};
    bool out{};
    float relight_in{-1.f};
    int covered{-1};
};
xr_unordered_map<u16, CampfireWeather> g_cf_weather;
u64 g_cf_rain_out{}, g_cf_wind_out{}, g_cf_relit{};
xr_unordered_map<u16, bool> g_campfire_sent;
float g_campfire_accum{}, g_campfire_sync_accum{};
u32 g_campfire_clients{};
u64 g_campfires_lit{}, g_campfire_scatter{}, g_campfire_applied{};
std::vector<world::fire::Change> g_changes; // модель - без аллокатора движка (std::vector)
xr_unordered_map<u16, float> g_fuel_by_material; // индекс материала -> топливо (кэш); < 0 - нет
xr_unordered_map<u16, float> g_dry_by_material;
u64 g_ignitions{}, g_hits{}, g_sent{};

// ----------------------------------------------------------------- зеркало (клиент и хост)
struct MirrorCell
{
    float y;
    float intensity;
    CellState state;
};
xr_unordered_map<u64, MirrorCell> g_mirror; // net413: только горящие - обходится каждый кадр
xr_unordered_map<u64, float> g_burnt; // net413: сгоревшие - высота (выжженная земля, F7 дальше)
float g_cell_size{1.f};

// net414: только что сгоревшие (по времени) - угли и тление
struct Recent
{
    u64 key;
    float y;
    float time; // Device.fTimeGlobal выгорания
};
xr_vector<Recent> g_recent;
u32 g_recent_head{}; // до него - старые (сдвиг вектора - изредка)
// net414: выжженные пятна - сгоревших клеток в блоке (255 - пятно в очереди или положено), очередь блоков
xr_unordered_map<u64, u8> g_scorch_count;
struct ScorchBlock
{
    u64 key;
    float y;
};
xr_vector<ScorchBlock> g_scorch_pending;
// net530: свет огня - пул источников (создаются по мере надобности, гаснут при пустом огне, удаляются с уровнем)
xr_vector<ref_light> g_fire_lights;
FactoryPtr<IWallMarkArray>* g_scorch_wm{};
u64 g_scorch_placed{};

bool with_visuals() { return !GEnv.isDedicatedServer && !g_headless; }
int scorch_cells() // клеток в стороне блока
{
    return std::max(1, iFloor(g_set.scorch_block / std::max(g_cell_size, 0.01f) + 0.5f));
}
int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

void load()
{
    if (g_loaded)
        return;
    g_loaded = true;
    g_set = Settings{};
    g_set.scorch_marks = "wm\\wm_grenade";
    g_set.fuel = {{"grass", 1.2f, 1.f}, {"bush", 1.6f, 0.9f}, {"earth", 0.6f, 0.8f}, {"dirt", 0.4f, 0.8f},
        {"wood", 0.8f, 0.9f}, {"wooden_board", 0.8f, 0.9f}, {"tree_trunk", 0.3f, 0.6f}};
    string_path path;
    if (!FS.exist(path, "$game_config$", "fx\\fire.ltx"))
    {
        Msg("* fire: configs\\fx\\fire.ltx not found - defaults");
        return;
    }
    CInifile ini(path, TRUE, TRUE, FALSE);
    if (ini.section_exist("fire"))
    {
        world::fire::Params& p = g_set.model;
        pcstr s = "fire";
        p.cell_size = READ_IF_EXISTS(&ini, r_float, s, "cell_size", p.cell_size);
        p.burn_time = READ_IF_EXISTS(&ini, r_float, s, "burn_time", p.burn_time);
        p.heat_rate = READ_IF_EXISTS(&ini, r_float, s, "heat_rate", p.heat_rate);
        p.wind_gain = READ_IF_EXISTS(&ini, r_float, s, "wind_gain", p.wind_gain);
        p.wet_threshold = READ_IF_EXISTS(&ini, r_float, s, "wet_threshold", p.wet_threshold);
        p.rain_extinguish = READ_IF_EXISTS(&ini, r_float, s, "rain_extinguish", p.rain_extinguish);
        p.humidity_wetness = READ_IF_EXISTS(&ini, r_float, s, "humidity_wetness", p.humidity_wetness);
        p.max_cells = READ_IF_EXISTS(&ini, r_u32, s, "max_cells", p.max_cells);
        p.max_burning = READ_IF_EXISTS(&ini, r_u32, s, "max_burning", p.max_burning);
        p.spread_soft = READ_IF_EXISTS(&ini, r_float, s, "spread_soft", p.spread_soft);
        p.patch_scale = READ_IF_EXISTS(&ini, r_float, s, "patch_scale", p.patch_scale);
        p.patch_bare = READ_IF_EXISTS(&ini, r_float, s, "patch_bare", p.patch_bare);
        p.patch_floor = READ_IF_EXISTS(&ini, r_float, s, "patch_floor", p.patch_floor);
        g_set.spread_per_ignition =
            READ_IF_EXISTS(&ini, r_float, s, "spread_per_ignition", g_set.spread_per_ignition);
        g_set.lod_distance = READ_IF_EXISTS(&ini, r_float, s, "lod_distance", g_set.lod_distance);
        g_set.ember_time = READ_IF_EXISTS(&ini, r_float, s, "ember_time", g_set.ember_time);
        g_set.ember_distance = READ_IF_EXISTS(&ini, r_float, s, "ember_distance", g_set.ember_distance);
        g_set.ember_cells_max = READ_IF_EXISTS(&ini, r_u32, s, "ember_cells_max", g_set.ember_cells_max);
        g_set.scorch_block = READ_IF_EXISTS(&ini, r_float, s, "scorch_block", g_set.scorch_block);
        g_set.scorch_fill = READ_IF_EXISTS(&ini, r_float, s, "scorch_fill", g_set.scorch_fill);
        g_set.scorch_size_k = READ_IF_EXISTS(&ini, r_float, s, "scorch_size_k", g_set.scorch_size_k);
        g_set.body_ignite_exposure =
            READ_IF_EXISTS(&ini, r_float, s, "body_ignite_exposure", g_set.body_ignite_exposure);
        g_set.body_burn_time = READ_IF_EXISTS(&ini, r_float, s, "body_burn_time", g_set.body_burn_time);
        g_set.corpse_burn_time = READ_IF_EXISTS(&ini, r_float, s, "corpse_burn_time", g_set.corpse_burn_time);
        g_set.body_rain_extinguish =
            READ_IF_EXISTS(&ini, r_float, s, "body_rain_extinguish", g_set.body_rain_extinguish);
        g_set.body_damage_per_second =
            READ_IF_EXISTS(&ini, r_float, s, "body_damage_per_second", g_set.body_damage_per_second);
        g_set.body_spread_heat = READ_IF_EXISTS(&ini, r_float, s, "body_spread_heat", g_set.body_spread_heat);
        g_set.body_draw_distance = READ_IF_EXISTS(&ini, r_float, s, "body_draw_distance", g_set.body_draw_distance);
        g_set.body_draw_max = READ_IF_EXISTS(&ini, r_u32, s, "body_draw_max", g_set.body_draw_max);
        g_set.body_flame_rate = READ_IF_EXISTS(&ini, r_float, s, "body_flame_rate", g_set.body_flame_rate);
        g_set.body_bones = READ_IF_EXISTS(&ini, r_u32, s, "body_bones", g_set.body_bones);
        g_set.body_scale = READ_IF_EXISTS(&ini, r_float, s, "body_scale", g_set.body_scale);
        g_set.campfire_radius = READ_IF_EXISTS(&ini, r_float, s, "campfire_radius", g_set.campfire_radius);
        g_set.campfire_scatter_distance =
            READ_IF_EXISTS(&ini, r_float, s, "campfire_scatter_distance", g_set.campfire_scatter_distance);
        g_set.campfire_scatter_count =
            READ_IF_EXISTS(&ini, r_u32, s, "campfire_scatter_count", g_set.campfire_scatter_count);
        g_set.campfire_scatter_range =
            READ_IF_EXISTS(&ini, r_float, s, "campfire_scatter_range", g_set.campfire_scatter_range);
        g_set.campfire_scatter_spread =
            READ_IF_EXISTS(&ini, r_float, s, "campfire_scatter_spread", g_set.campfire_scatter_spread);
        g_set.campfire_sync_period =
            READ_IF_EXISTS(&ini, r_float, s, "campfire_sync_period", g_set.campfire_sync_period);
        g_set.campfire_rain_min = READ_IF_EXISTS(&ini, r_float, s, "campfire_rain_min", g_set.campfire_rain_min); // net731
        g_set.campfire_rain_time = READ_IF_EXISTS(&ini, r_float, s, "campfire_rain_time", g_set.campfire_rain_time);
        g_set.campfire_wind_out = READ_IF_EXISTS(&ini, r_float, s, "campfire_wind_out", g_set.campfire_wind_out);
        g_set.campfire_wind_chance = READ_IF_EXISTS(&ini, r_float, s, "campfire_wind_chance", g_set.campfire_wind_chance);
        g_set.campfire_relight_min = READ_IF_EXISTS(&ini, r_float, s, "campfire_relight_min", g_set.campfire_relight_min);
        g_set.campfire_relight_max = READ_IF_EXISTS(&ini, r_float, s, "campfire_relight_max", g_set.campfire_relight_max);
        g_set.campfire_relight_radius =
            READ_IF_EXISTS(&ini, r_float, s, "campfire_relight_radius", g_set.campfire_relight_radius);
        g_set.light_max = READ_IF_EXISTS(&ini, r_u32, s, "light_max", g_set.light_max); // net530
        g_set.light_cluster = READ_IF_EXISTS(&ini, r_float, s, "light_cluster", g_set.light_cluster);
        g_set.light_distance = READ_IF_EXISTS(&ini, r_float, s, "light_distance", g_set.light_distance);
        g_set.light_range_k = READ_IF_EXISTS(&ini, r_float, s, "light_range_k", g_set.light_range_k);
        g_set.light_range_max = READ_IF_EXISTS(&ini, r_float, s, "light_range_max", g_set.light_range_max);
        g_set.light_brightness = READ_IF_EXISTS(&ini, r_float, s, "light_brightness", g_set.light_brightness);
        g_set.light_color = READ_IF_EXISTS(&ini, r_fvector3, s, "light_color", g_set.light_color);
        g_set.light_flicker = READ_IF_EXISTS(&ini, r_float, s, "light_flicker", g_set.light_flicker);
        if (ini.line_exist(s, "scorch_marks"))
            g_set.scorch_marks = ini.r_string(s, "scorch_marks");
        g_set.damage_per_second = READ_IF_EXISTS(&ini, r_float, s, "damage_per_second", g_set.damage_per_second);
        g_set.explosion_radius_k = READ_IF_EXISTS(&ini, r_float, s, "explosion_radius_k", g_set.explosion_radius_k);
        g_set.explosion_radius_max =
            READ_IF_EXISTS(&ini, r_float, s, "explosion_radius_max", g_set.explosion_radius_max);
        g_set.explosion_heat = READ_IF_EXISTS(&ini, r_float, s, "explosion_heat", g_set.explosion_heat);
        g_set.draw_distance = READ_IF_EXISTS(&ini, r_float, s, "draw_distance", g_set.draw_distance);
        g_set.draw_cells_max = READ_IF_EXISTS(&ini, r_u32, s, "draw_cells_max", g_set.draw_cells_max);
    }
    if (ini.section_exist("fire_fuel"))
    {
        g_set.fuel.clear();
        for (const auto& item : ini.r_section("fire_fuel").Data)
        {
            string64 a, b;
            pcstr v = item.second.c_str();
            if (!v || !item.first.size())
                continue;
            const float fuel = _GetItemCount(v) > 0 ? float(atof(_GetItem(v, 0, a))) : 0.f;
            const float dry = _GetItemCount(v) > 1 ? float(atof(_GetItem(v, 1, b))) : 1.f;
            g_set.fuel.push_back({item.first, fuel, dry});
        }
    }
    Msg("* fire: configs\\fx\\fire.ltx - cell %.1f m, burn %.0f s, %u fuel materials, spread %.0f per ignition, "
        "max burning %u, bare patches %.2f",
        g_set.model.cell_size, g_set.model.burn_time, u32(g_set.fuel.size()), g_set.spread_per_ignition,
        g_set.model.max_burning, g_set.model.patch_bare);
}

// Топливо клетки: земля под точкой рядом с высотой соседа - луч вниз по статике
world::fire::Fuel fuel_at(int cx, int cz, float y_hint, void*)
{
    const float cs = g_set.model.cell_size;
    const Fvector from{(float(cx) + 0.5f) * cs, y_hint + 1.5f, (float(cz) + 0.5f) * cs};
    collide::rq_result r;
    if (!Level().ObjectSpace.RayPick(from, Fvector{0.f, -1.f, 0.f}, 4.f, collide::rqtStatic, r, nullptr))
        return {0.f, 1.f, y_hint};
    const float y = from.y - r.range;
    const CDB::TRI* tri = Level().ObjectSpace.GetStaticTris() + r.element;
    const u16 mtl = u16(tri->material);
    auto it = g_fuel_by_material.find(mtl);
    if (it == g_fuel_by_material.end())
    {
        float fuel = 0.f, dry = 1.f;
        const SGameMtl* m = GMLib.GetMaterialByIdx(mtl);
        if (m && !m->Flags.is(SGameMtl::flLiquid))
            for (const Settings::FuelEntry& e : g_set.fuel)
                if (strstr(m->m_Name.c_str(), e.material.c_str()))
                {
                    fuel = e.fuel;
                    dry = e.dryness;
                    break;
                }
        it = g_fuel_by_material.emplace(mtl, fuel).first;
        g_dry_by_material[mtl] = dry;
    }
    return {it->second, g_dry_by_material[mtl], y};
}

FireCellState wire(CellState s) { return FireCellState(u8(s)); }

bool server_side() { return g_pGameLevel && Level().Server; }

world::fire::Model* model()
{
    if (!server_side())
        return nullptr;
    if (g_model && g_model_level == g_pGameLevel)
        return g_model.get();
    load();
    g_model = std::make_unique<world::fire::Model>(g_set.model, &fuel_at, nullptr);
    g_model_level = g_pGameLevel;
    g_fuel_by_material.clear();
    g_dry_by_material.clear();
    g_cell_size = g_set.model.cell_size;
    return g_model.get();
}

void apply_mirror(int cx, int cz, float y, CellState state, float intensity)
{
    const u64 key = world::fire::cell_key(cx, cz);
    if (state == CellState::burning)
        g_mirror[key] = {y, intensity, state};
    else
        g_mirror.erase(key);
    if (state != CellState::burnt || !g_burnt.emplace(key, y).second)
        return;
    if (!with_visuals())
        return;
    // net414: угли и тление; выжженное пятно - когда в блоке выгорело scorch_fill клеток
    g_recent.push_back({key, y, Device.fTimeGlobal});
    const int b = scorch_cells();
    const u64 bkey = world::fire::cell_key(floor_div(cx, b), floor_div(cz, b));
    u8& n = g_scorch_count[bkey];
    if (n == 255)
        return;
    if (++n >= std::max(1, iFloor(float(b * b) * g_set.scorch_fill + 0.5f)))
    {
        n = 255;
        if (g_scorch_pending.size() < 8192)
            g_scorch_pending.push_back({bkey, y});
    }
}

void send(const WorldFire& msg)
{
    NET_Packet P;
    CGameObject::u_EventGen(P, GE_WORLD_FIRE, u16(-1));
    if (!mp::protocol::write(P, msg))
        return;
    xrServer& server = *Level().Server;
    IClient* local = server.GetServerClient();
    server.SendBroadcast(local ? local->ID : ClientID(), P, net_flags(TRUE, TRUE));
    ++g_sent;
}

void broadcast(const xr_vector<FireCell>& cells, bool snapshot)
{
    if (!Level().Server || Level().Server->GetClientsCount() <= 1)
        return; // удалённых клиентов нет
    WorldFire msg;
    msg.snapshot = snapshot ? 1 : 0;
    msg.cell_size = g_set.model.cell_size;
    if (snapshot) // net416: снимок - и полный список горящих тел
    {
        msg.has_objects = 1;
        msg.objects.assign(g_body_mirror.begin(),
            g_body_mirror.begin() + std::min<size_t>(g_body_mirror.size(), WorldFire::max_objects));
    }
    if (cells.empty() && snapshot)
    {
        send(msg); // «ничего не горит» - тоже снимок
        return;
    }
    for (size_t i = 0; i < cells.size(); i += WorldFire::max_cells)
    {
        msg.cells.assign(cells.begin() + i, cells.begin() + std::min(cells.size(), i + WorldFire::max_cells));
        send(msg);
        msg.snapshot = 0; // снимок - только первый кусок забывает лишнее
        msg.has_objects = 0;
        msg.objects.clear();
    }
}

// net416: список горящих тел изменился - зеркало хоста и удалённым клиентам
void publish_bodies()
{
    g_body_mirror.clear();
    for (const auto& [id, b] : g_bodies)
        g_body_mirror.push_back({id, u8(std::clamp(b.sent_intensity, 0.f, 1.f) * 255.f)});
    std::sort(g_body_mirror.begin(), g_body_mirror.end(),
        [](const FireObject& a, const FireObject& b) { return a.id < b.id; });
    if (!Level().Server || Level().Server->GetClientsCount() <= 1)
        return;
    WorldFire msg;
    msg.cell_size = g_set.model.cell_size;
    msg.has_objects = 1;
    msg.objects.assign(
        g_body_mirror.begin(), g_body_mirror.begin() + std::min<size_t>(g_body_mirror.size(), WorldFire::max_objects));
    send(msg);
}

// Урон огнём живому (GE_HIT eHitTypeBurn, без хозяина)
void burn_hit(CEntityAlive* ea, float power)
{
    if (power <= 0.f)
        return;
    NET_Packet P;
    Fvector dir{0.f, 1.f, 0.f};
    SHit hit(power, dir, nullptr, u16(-1), Fvector{0.f, 0.f, 0.f}, 0.f, ALife::eHitTypeBurn, 0.f, false);
    hit.GenHeader(GE_HIT, ea->ID());
    hit.whoID = ea->ID(); // огонь мира - без хозяина
    hit.weaponID = u16(-1);
    hit.Write_Packet(P);
    Level().Send(P, net_flags(TRUE, TRUE));
    ++g_hits;
}

// Урон в горящей клетке; net416: набор огня и горящие тела
void damage(world::fire::Model& m, float dt)
{
    for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
    {
        CEntityAlive* ea = smart_cast<CEntityAlive*>(Level().Objects.o_get_by_iterator(i));
        if (!ea || ea->getDestroy())
            continue;
        const bool alive = ea->g_Alive();
        const Fvector& p = ea->Position();
        const world::fire::Cell* c = m.find(m.cell_of(p.x), m.cell_of(p.z));
        const bool in_cell = c && c->state == CellState::burning && p.y >= c->y - 0.5f &&
            p.y <= c->y + g_set.damage_height;
        // net417: в горящем костре - как в горящей клетке силы 1 (урон даёт сама зона костра)
        bool in_campfire = false;
        for (const CampfireState& cf : g_campfires)
            if (cf.on && _sqr(p.x - cf.pos.x) + _sqr(p.z - cf.pos.z) <= _sqr(g_set.campfire_radius) &&
                std::fabs(p.y - cf.pos.y) <= 1.5f)
            {
                in_campfire = true;
                break;
            }
        const u16 id = ea->ID();
        if (!in_cell && !in_campfire)
        {
            const auto e = g_exposure.find(id);
            if (e != g_exposure.end() && (e->second -= dt) <= 0.f)
                g_exposure.erase(e);
            continue;
        }
        const float fire_intensity = in_cell ? c->intensity : 1.f;
        if (alive && in_cell)
            burn_hit(ea, g_set.damage_per_second * c->intensity * dt);
        const auto b = g_bodies.find(id);
        if (b != g_bodies.end())
        {
            b->second.time = std::max(b->second.time, 3.f); // в огне - не гаснет
            continue;
        }
        float& e = g_exposure[id];
        e += dt * fire_intensity;
        if (e >= g_set.body_ignite_exposure)
        {
            g_bodies[id] = {alive ? g_set.body_burn_time : g_set.corpse_burn_time, 1.f};
            g_exposure.erase(id);
            g_bodies_dirty = true;
            ++g_bodies_lit;
        }
    }

    // горящие тела: гаснут со временем (в дождь быстрее), жгут живых, поджигают траву под собой
    const float rain = world::instance().state().rain;
    for (auto it = g_bodies.begin(); it != g_bodies.end();)
    {
        CEntityAlive* ea = smart_cast<CEntityAlive*>(Level().Objects.net_Find(it->first));
        BurningBody& b = it->second;
        b.time -= dt * (1.f + g_set.body_rain_extinguish * rain);
        if (!ea || ea->getDestroy() || b.time <= 0.f)
        {
            it = g_bodies.erase(it);
            g_bodies_dirty = true;
            continue;
        }
        const float intensity = std::clamp(b.time / 3.f, 0.2f, 1.f); // последние 3 с - гаснет
        if (std::fabs(intensity - b.sent_intensity) > 0.25f)
        {
            b.sent_intensity = intensity;
            g_bodies_dirty = true;
        }
        if (ea->g_Alive())
            burn_hit(ea, g_set.body_damage_per_second * intensity * dt);
        if (g_set.body_spread_heat > 0.f)
        {
            const Fvector& p = ea->Position();
            m.ignite(m.cell_of(p.x), m.cell_of(p.z), p.y, g_set.body_spread_heat * intensity);
        }
        ++it;
    }
    if (g_bodies_dirty)
    {
        g_bodies_dirty = false;
        publish_bodies();
    }
}
// net417: состояния костров удалённым клиентам (изменившиеся или все)
void send_campfires(bool all)
{
    if (!Level().Server || Level().Server->GetClientsCount() <= 1)
        return;
    WorldFire msg;
    msg.cell_size = g_set.model.cell_size;
    msg.has_campfires = 1;
    for (const CampfireState& cf : g_campfires)
    {
        const auto it = g_campfire_sent.find(cf.id);
        if (!all && it != g_campfire_sent.end() && it->second == cf.on)
            continue;
        g_campfire_sent[cf.id] = cf.on;
        msg.campfires.push_back({cf.id, u8(cf.on ? 1 : 0)});
        if (msg.campfires.size() == WorldFire::max_campfires)
        {
            send(msg);
            msg.campfires.clear();
        }
    }
    if (!msg.campfires.empty())
        send(msg);
}

// net417: костры уровня - раз в секунду: список, потухший зажигает огонь рядом, клиентам - состояния
void update_campfires(float dt)
{
    g_campfire_accum += dt;
    g_campfire_sync_accum += dt;
    if (g_campfire_accum < 1.f)
        return;
    g_campfire_accum = 0.f;
    g_campfires.clear();
    for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
        if (ICampfire* icf = as_campfire(Level().Objects.o_get_by_iterator(i))) // net1217
            if (CGameObject* cf = &icf->campfire_object(); !cf->getDestroy())
                g_campfires.push_back({cf->ID(), cf->Position(), icf->campfire_on()});
    if (g_campfires.empty())
        return;
    load();
    // net731 (B2): дождь и ветер гасят костёр под открытым небом; погашенный погодой - зажигают снова, когда стихло
    {
        const world::State& st = world::instance().state();
        for (CampfireState& cf : g_campfires)
        {
            CampfireWeather& w = g_cf_weather[cf.id];
            if (w.covered < 0)
            {
                collide::rq_result r;
                Fvector from = cf.pos;
                from.y += 0.5f;
                w.covered = Level().ObjectSpace.RayPick(from, Fvector{0.f, 1.f, 0.f}, 15.f, collide::rqtStatic, r, nullptr) ? 1 : 0;
            }
            ICampfire* z = as_campfire(Level().Objects.net_Find(cf.id));
            if (!z)
                continue;
            if (cf.on)
            {
                w.relight_in = -1.f;
                if (!w.covered && st.rain >= g_set.campfire_rain_min)
                    w.wet += st.rain / std::max(g_set.campfire_rain_time, 1.f);
                else
                    w.wet = std::max(w.wet - 1.f / 60.f, 0.f);
                const bool rain_out = w.wet >= 1.f;
                const bool wind_out = !w.covered && st.wind_speed >= g_set.campfire_wind_out &&
                    ::Random.randF(0.f, 1.f) < g_set.campfire_wind_chance;
                if (rain_out || wind_out)
                {
                    z->campfire_turn_off();
                    cf.on = z->campfire_on();
                    w.out = !cf.on;
                    w.wet = 0.f;
                    ++(rain_out ? g_cf_rain_out : g_cf_wind_out);
                    DiagMsg("~ fire: campfire %u out (%s), rain %.2f wind %.1f", u32(cf.id), rain_out ? "rain" : "wind", st.rain,
                        st.wind_speed);
                }
            }
            else if (w.out)
            {
                if (st.rain >= 0.1f || st.wind_speed >= g_set.campfire_wind_out)
                {
                    w.relight_in = -1.f;
                    continue;
                }
                if (w.relight_in < 0.f)
                    w.relight_in = ::Random.randF(g_set.campfire_relight_min, g_set.campfire_relight_max);
                w.relight_in -= 1.f;
                if (w.relight_in > 0.f)
                    continue;
                // зажигают люди: живой рядом
                static xr_vector<ISpatial*> near_list; // не near: макрос Windows
                near_list.clear();
                g_pGamePersistent->SpatialSpace.q_sphere(near_list, 0, STYPE_COLLIDEABLE, cf.pos, g_set.campfire_relight_radius);
                bool someone = false;
                for (ISpatial* sp : near_list)
                    if (CEntityAlive* e = smart_cast<CEntityAlive*>(sp->dcast_GameObject()))
                        if (e->g_Alive())
                            someone = true;
                if (!someone)
                {
                    w.relight_in = 10.f; // проверить позже
                    continue;
                }
                z->campfire_turn_on();
                cf.on = z->campfire_on();
                w.out = false;
                ++g_cf_relit;
                DiagMsg("~ fire: campfire %u relit after weather", u32(cf.id));
            }
        }
    }
    // потухший костёр: горящая клетка под ним или рядом, горящее тело ближе 1 м - зажигается
    for (CampfireState& cf : g_campfires)
    {
        if (cf.on)
            continue;
        bool light = false;
        if (g_model)
        {
            const int cx = g_model->cell_of(cf.pos.x), cz = g_model->cell_of(cf.pos.z);
            for (int dz = -1; dz <= 1 && !light; ++dz)
                for (int dx = -1; dx <= 1 && !light; ++dx)
                    light = g_model->state(cx + dx, cz + dz) == CellState::burning;
        }
        for (const auto& [id, b] : g_bodies)
        {
            if (light)
                break;
            if (IGameObject* o = Level().Objects.net_Find(id))
                light = o->Position().distance_to_sqr(cf.pos) <= 1.f;
        }
        if (!light)
            continue;
        if (ICampfire* z = as_campfire(Level().Objects.net_Find(cf.id)))
        {
            z->campfire_turn_on();
            cf.on = z->campfire_on();
            ++g_campfires_lit;
        }
    }
    // кто-то стоит в горящем костре - нужна модель (набор огня и горящие тела ведёт damage)
    if (!g_model && fire_world_enable)
        for (const CampfireState& cf : g_campfires)
            if (cf.on)
            {
                model();
                break;
            }
    // клиентам: изменения - сразу; все - раз в campfire_sync_period и когда клиентов стало больше
    const u32 clients = Level().Server ? Level().Server->GetClientsCount() : 0;
    const bool all = g_campfire_sync_accum >= g_set.campfire_sync_period || clients > g_campfire_clients;
    g_campfire_clients = clients;
    if (all)
        g_campfire_sync_accum = 0.f;
    send_campfires(all);
}
} // namespace

XRGAMEPLAY_API void ignite(const Fvector& pos, float radius)
{
    world::fire::Model* m = fire_world_enable ? model() : nullptr;
    if (!m)
        return;
    const float cs = g_set.model.cell_size;
    const int r = std::max(0, int(std::ceil(radius / cs)));
    const int cx0 = m->cell_of(pos.x), cz0 = m->cell_of(pos.z);
    for (int dz = -r; dz <= r; ++dz)
        for (int dx = -r; dx <= r; ++dx)
        {
            const float d = _sqrt(float(dx * dx + dz * dz)) * cs;
            if (d > radius + 0.5f * cs)
                continue;
            const float k = radius > 0.f ? 1.f - 0.5f * d / radius : 1.f;
            m->ignite(cx0 + dx, cz0 + dz, pos.y, g_set.explosion_heat * k);
        }
    if (g_set.spread_per_ignition > 0.f)
        m->add_spread(g_set.spread_per_ignition); // net413: поджог - запас новых горящих клеток
    ++g_ignitions;
}

XRGAMEPLAY_API void clear()
{
    if (!server_side())
        return;
    const std::size_t burning = g_model ? g_model->burning() : 0;
    g_model.reset();
    g_model_level = nullptr;
    g_changes.clear();
    g_mirror.clear(); // у хоста зеркало ведёт модель
    g_accum = 0.f;
    g_bodies.clear(); // net416
    g_exposure.clear();
    g_body_mirror.clear();
    if (burning || g_snapshot_burning)
        broadcast({}, true); // клиентам: горящих нет (и тел)
    g_snapshot_burning = g_report_burning = false;
    Msg("* fire: cleared - %u burning put out", u32(burning));
}

XRGAMEPLAY_API void ignite_explosion(const Fvector& pos, float blast_radius)
{
    if (!server_side())
        return;
    load();
    ignite(pos, std::min(blast_radius * g_set.explosion_radius_k, g_set.explosion_radius_max));
    // net417: взрыв у горящего костра - угли в траву вокруг
    for (const CampfireState& cf : g_campfires)
    {
        if (!cf.on || cf.pos.distance_to_sqr(pos) > _sqr(g_set.campfire_scatter_distance))
            continue;
        world::fire::Model* m = model();
        if (!m)
            break;
        for (u32 i = 0; i < g_set.campfire_scatter_count; ++i)
        {
            const float a = ::Random.randF(0.f, PI_MUL_2), r = ::Random.randF(2.f, g_set.campfire_scatter_range);
            const Fvector p{cf.pos.x + _cos(a) * r, cf.pos.y, cf.pos.z + _sin(a) * r};
            for (int dz = -1; dz <= 1; ++dz)
                for (int dx = -1; dx <= 1; ++dx)
                    m->ignite(m->cell_of(p.x) + dx, m->cell_of(p.z) + dz, p.y, g_set.explosion_heat);
        }
        if (g_set.campfire_scatter_spread > 0.f)
            m->add_spread(g_set.campfire_scatter_spread);
        ++g_campfire_scatter;
    }
}

void server_update()
{
    if (!server_side())
        return;
    update_campfires(std::clamp(Device.fTimeDelta, 0.f, 0.1f)); // net417: и без огня
    if (!g_model)
        return;
    world::fire::Model& m = *g_model;
    const world::State& st = world::instance().state();
    world::fire::Weather w;
    Fvector wind;
    wind.setHP(st.wind_direction, 0.f);
    w.wind_x = wind.x;
    w.wind_z = wind.z;
    w.wind_speed = st.wind_speed;
    w.rain = st.rain;
    w.humidity = st.humidity;

    const float dt = std::clamp(Device.fTimeDelta, 0.f, 0.1f);
    g_accum += dt;
    xr_vector<FireCell> sent;
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    u32 steps = 0;
    for (; g_accum >= g_set.step && steps < 3; ++steps)
    {
        g_accum -= g_set.step;
        m.step(g_set.step, w, g_changes);
        for (const world::fire::Change& c : g_changes)
        {
            apply_mirror(c.cx, c.cz, c.y, c.state, c.intensity);
            sent.push_back({c.cx, c.cz, c.y, wire(c.state), u8(std::clamp(c.intensity, 0.f, 1.f) * 255.f)});
        }
    }
    if (t0 && steps) // net413: только кадры с шагом
    {
        frame_census::add_time("fire", "step", frame_census::now_ns() - t0);
        frame_census::add_count("fire", "burning", m.burning());
        frame_census::add_count("fire", "spread_pct", u64(m.spread() * 100.f));
    }
    if (!sent.empty())
        broadcast(sent, false);

    // урон огнём
    g_damage_accum += dt;
    if (g_damage_accum >= g_set.damage_period)
    {
        damage(m, g_damage_accum);
        g_damage_accum = 0.f;
    }
    // снимок горящих: подключившимся позже и потерявшим пакет
    g_snapshot_accum += dt;
    const std::size_t burning = m.burning();
    const bool active = burning || !g_bodies.empty(); // net416: и тела
    if (g_snapshot_accum >= g_set.snapshot_period && (active || g_snapshot_burning))
    {
        g_snapshot_accum = 0.f;
        g_snapshot_burning = active; // погасло - ещё один, пустой
        xr_vector<FireCell> all;
        all.reserve(burning);
        m.for_each_burning([&](int cx, int cz, const world::fire::Cell& c) {
            all.push_back({cx, cz, c.y, FireCellState::burning, u8(std::clamp(c.intensity, 0.f, 1.f) * 255.f)});
        });
        std::sort(all.begin(), all.end(),
            [](const FireCell& a, const FireCell& b) { return a.cx != b.cx ? a.cx < b.cx : a.cz < b.cz; });
        broadcast(all, true);
    }
    g_report_accum += dt;
    if (g_report_accum >= 10.f && (active || g_report_burning))
    {
        g_report_accum = 0.f;
        g_report_burning = active; // погасло - ещё одна строка, потом тихо
        Msg("* fire: burning %u, live %u, burnt %u, spread left %.0f (%.0f%%), refused %llu, ignitions %llu, "
            "bodies %u (lit %llu), campfires %u (lit by fire %llu, scatter %llu), burn hits %llu, packets %llu",
            u32(burning), u32(m.cells()), u32(m.burnt()), m.pool(), m.spread() * 100.f,
            (unsigned long long)m.refused(), (unsigned long long)g_ignitions, u32(g_bodies.size()),
            (unsigned long long)g_bodies_lit, u32(g_campfires.size()), (unsigned long long)g_campfires_lit,
            (unsigned long long)g_campfire_scatter, (unsigned long long)g_hits, (unsigned long long)g_sent);
    }
}

void on_event(NET_Packet& packet)
{
    WorldFire msg;
    if (!mp::protocol::read(packet, msg))
        return;
    if (Level().Server)
        return; // у хоста зеркало ведёт модель
    g_cell_size = msg.cell_size;
    if (msg.snapshot)
    {
        // горящие, которых нет в снимке, - уже не горят
        xr_unordered_map<u64, bool> listed;
        for (const FireCell& c : msg.cells)
            listed[world::fire::cell_key(c.cx, c.cz)] = true;
        for (auto it = g_mirror.begin(); it != g_mirror.end();)
        {
            if (it->second.state == CellState::burning && !listed.count(it->first))
                it = g_mirror.erase(it);
            else
                ++it;
        }
    }
    for (const FireCell& c : msg.cells)
        apply_mirror(c.cx, c.cz, c.y, CellState(u8(c.state)), float(c.intensity) / 255.f);
    if (msg.has_objects) // net416: полный список горящих тел
        g_body_mirror = msg.objects;
    // net417: костры - зажечь или погасить, если у нас иначе
    for (const Campfire& c : msg.campfires)
        if (ICampfire* z = as_campfire(Level().Objects.net_Find(c.id)))
            if (z->campfire_on() != (c.on != 0))
            {
                c.on ? z->campfire_turn_on() : z->campfire_turn_off();
                ++g_campfire_applied;
            }
}

namespace
{
// net414: угли и тление на клетках, сгоревших не раньше ember_time назад, - ближние первыми
void draw_embers(float dt, const Fvector& cam)
{
    const float now = Device.fTimeGlobal, life = std::max(g_set.ember_time, 0.1f);
    while (g_recent_head < g_recent.size() && now - g_recent[g_recent_head].time > life)
        ++g_recent_head;
    if (g_recent_head > 1024 && g_recent_head * 2 > g_recent.size())
    {
        g_recent.erase(g_recent.begin(), g_recent.begin() + g_recent_head);
        g_recent_head = 0;
    }
    struct Candidate
    {
        float d2;
        Fvector p;
        float strength;
    };
    static xr_vector<Candidate> candidates;
    candidates.clear();
    const float max_d2 = g_set.ember_distance * g_set.ember_distance;
    for (u32 i = g_recent_head; i < g_recent.size(); ++i)
    {
        const Recent& r = g_recent[i];
        const Fvector p{(float(world::fire::key_x(r.key)) + 0.5f) * g_cell_size, r.y,
            (float(world::fire::key_z(r.key)) + 0.5f) * g_cell_size};
        const float d2 = p.distance_to_sqr(cam);
        if (d2 <= max_d2)
            candidates.push_back({d2, p, 1.f - (now - r.time) / life});
    }
    if (candidates.size() > g_set.ember_cells_max)
    {
        std::nth_element(candidates.begin(), candidates.begin() + g_set.ember_cells_max, candidates.end(),
            [](const Candidate& a, const Candidate& b) { return a.d2 < b.d2; });
        candidates.resize(g_set.ember_cells_max);
    }
    for (const Candidate& c : candidates)
        fx::emit_embers(c.p, g_cell_size, c.strength * c.strength, dt); // гаснут быстрее к концу
    if (frame_census::enabled())
        frame_census::add_count("fire", "ember_cells", candidates.size());
}

// net414: выжженные пятна - след на статике под блоком (до 8 за кадр; дальше 90 м - ждут: рендер кладёт следы
// только ближе 100 м от камеры). След живёт, как все статические следы (r__wallmark_ttl, на виду - в 10 раз дольше)
void place_scorch(const Fvector& cam)
{
    if (g_scorch_pending.empty() || !g_set.scorch_marks.size())
        return;
    if (!g_scorch_wm)
    {
        g_scorch_wm = xr_new<FactoryPtr<IWallMarkArray>>();
        string256 tmp;
        for (int i = 0, n = _GetItemCount(g_set.scorch_marks.c_str()); i < n; ++i)
            (*g_scorch_wm)->AppendMark(_GetItem(g_set.scorch_marks.c_str(), i, tmp));
    }
    const int b = scorch_cells();
    const float block = float(b) * g_cell_size;
    u32 placed = 0;
    for (u32 i = 0; i < g_scorch_pending.size() && placed < 8;)
    {
        const ScorchBlock& sb = g_scorch_pending[i];
        const Fvector c{(float(world::fire::key_x(sb.key)) + 0.5f) * block, sb.y,
            (float(world::fire::key_z(sb.key)) + 0.5f) * block};
        if (c.distance_to_sqr(cam) > _sqr(90.f))
        {
            ++i;
            continue;
        }
        const Fvector from{c.x, c.y + 2.f, c.z};
        collide::rq_result r;
        if (Level().ObjectSpace.RayPick(from, Fvector{0.f, -1.f, 0.f}, 5.f, collide::rqtStatic, r, nullptr))
        {
            const Fvector point{from.x, from.y - r.range, from.z};
            GEnv.Render->add_StaticWallmark(&**g_scorch_wm, point, block * g_set.scorch_size_k,
                Level().ObjectSpace.GetStaticTris() + r.element, Level().ObjectSpace.GetStaticVerts());
            ++g_scorch_placed;
        }
        g_scorch_pending[i] = g_scorch_pending.back();
        g_scorch_pending.pop_back();
        ++placed;
    }
    if (frame_census::enabled() && placed)
        frame_census::add_count("fire", "scorch_placed", placed);
}

// net416: огонь и дым на горящих телах - по body_bones случайным костям за кадр (кости позы этого кадра: стадия
// particles идёт после poses); без скелета - над центром объекта
void draw_bodies(float dt, const Fvector& cam)
{
    u32 drawn = 0;
    const float max_d2 = g_set.body_draw_distance * g_set.body_draw_distance;
    for (const FireObject& b : g_body_mirror)
    {
        if (drawn >= g_set.body_draw_max)
            break;
        IGameObject* o = Level().Objects.net_Find(b.id);
        if (!o || o->getDestroy() || o->Position().distance_to_sqr(cam) > max_d2)
            continue;
        ++drawn;
        const float intensity = float(b.intensity) / 255.f;
        IKinematics* K = o->Visual() ? o->Visual()->dcast_PKinematics() : nullptr;
        const u16 bones = K ? K->LL_BoneCount() : 0;
        const u32 n = bones ? std::max(1u, g_set.body_bones) : 1;
        for (u32 i = 0; i < n; ++i)
        {
            Fvector p;
            if (bones)
                o->XFORM().transform_tiny(p, K->LL_GetTransform(u16(::Random.randI(0, bones))).c);
            else
                p.set(o->Position()).y += 0.8f;
            fx::emit_fire(p, 0.3f, intensity, dt * g_set.body_flame_rate / float(n), g_set.body_scale);
        }
    }
    if (frame_census::enabled() && drawn)
        frame_census::add_count("fire", "bodies_drawn", drawn);
}

void draw_flames(float dt, const Fvector& cam)
{
    const float max_d2 = g_set.draw_distance * g_set.draw_distance;
    const float lod1 = g_set.lod_distance * g_set.lod_distance, lod2 = 4.f * lod1;
    // net413: кандидаты - ближние все, за lod_distance - каждая 4-я клетка (2x2), за двумя - каждая 16-я (4x4);
    // клетка LOD рисует свой квадрат той же густотой частиц. Не больше draw_cells_max - ближние первыми
    struct Candidate
    {
        float d2;
        Fvector p;
        float intensity;
        u8 lod;
    };
    static xr_vector<Candidate> candidates;
    candidates.clear();
    for (const auto& [key, c] : g_mirror)
    {
        const int cx = world::fire::key_x(key), cz = world::fire::key_z(key);
        const Fvector p{(float(cx) + 0.5f) * g_cell_size, c.y, (float(cz) + 0.5f) * g_cell_size};
        const float d2 = p.distance_to_sqr(cam);
        if (d2 > max_d2)
            continue;
        u8 lod = 1;
        if (d2 > lod2)
            lod = 4;
        else if (d2 > lod1)
            lod = 2;
        if ((cx & (lod - 1)) || (cz & (lod - 1)))
            continue;
        candidates.push_back({d2, p, c.intensity, lod});
    }
    if (candidates.size() > g_set.draw_cells_max)
    {
        std::nth_element(candidates.begin(), candidates.begin() + g_set.draw_cells_max, candidates.end(),
            [](const Candidate& a, const Candidate& b) { return a.d2 < b.d2; });
        candidates.resize(g_set.draw_cells_max);
    }
    for (const Candidate& c : candidates)
    {
        Fvector p = c.p;
        const float half = 0.5f * float(c.lod - 1) * g_cell_size; // центр квадрата LOD
        p.x += half;
        p.z += half;
        fx::emit_fire(p, g_cell_size * float(c.lod), c.intensity, dt * float(c.lod)); // густота 1/lod
    }
    if (frame_census::enabled())
    {
        frame_census::add_count("fire", "drawn_cells", candidates.size());
        frame_census::add_count("fire", "mirror_burning", g_mirror.size());
    }
}
// net530: свет огня - скопления горящих клеток (сетка light_cluster) и горящие тела -> до light_max точечных
// источников без тени, самые сильные и ближние; мерцание - своё у каждого. Источник рендера - и в объёмный туман
void draw_lights(const Fvector& cam)
{
    struct Cluster
    {
        Fvector sum;
        float weight;
        u32 cells;
        u64 key;
    };
    static xr_unordered_map<u64, Cluster> clusters;
    clusters.clear();
    const float max_d2 = g_set.light_distance * g_set.light_distance;
    const float cl = std::max(g_set.light_cluster, 1.f);
    const auto add = [&](const Fvector& p, float w, u32 cells, u64 key) {
        if (p.distance_to_sqr(cam) > max_d2 || w <= 0.f)
            return;
        Cluster& c = clusters[key];
        c.sum.mad(p, w);
        c.weight += w;
        c.cells += cells;
        c.key = key;
    };
    for (const auto& [key, c] : g_mirror)
    {
        const Fvector p{(float(world::fire::key_x(key)) + 0.5f) * g_cell_size, c.y,
            (float(world::fire::key_z(key)) + 0.5f) * g_cell_size};
        const u64 ck = (u64(u32(iFloor(p.x / cl))) << 32) | u64(u32(iFloor(p.z / cl)));
        add(p, std::max(c.intensity, 0.05f), 1, ck);
    }
    for (const FireObject& b : g_body_mirror)
        if (IGameObject* o = Level().Objects.net_Find(b.id); o && !o->getDestroy())
        {
            Fvector p = o->Position();
            p.y += 0.3f;
            add(p, 2.f * float(b.intensity) / 255.f, 2, 0xB0D1000000000000ull | b.id); // тело - своё скопление
        }
    static xr_vector<Cluster> best;
    best.clear();
    for (const auto& [k, c] : clusters)
        best.push_back(c);
    const auto score = [&](const Cluster& c) {
        Fvector p;
        p.div(c.sum, c.weight);
        return c.weight / (1.f + p.distance_to_sqr(cam) / 100.f);
    };
    const u32 n = std::min<u32>(u32(best.size()), g_set.light_max);
    if (best.size() > n)
        std::partial_sort(best.begin(), best.begin() + n, best.end(),
            [&](const Cluster& a, const Cluster& b) { return score(a) > score(b); });
    while (g_fire_lights.size() < n)
    {
        ref_light L = GEnv.Render->light_create();
        L->set_type(IRender_Light::POINT);
        L->set_shadow(false);
        g_fire_lights.push_back(L);
    }
    const float t = Device.fTimeGlobal;
    for (u32 i = 0; i < g_fire_lights.size(); ++i)
    {
        ref_light& L = g_fire_lights[i];
        if (i >= n)
        {
            L->set_active(false);
            continue;
        }
        const Cluster& c = best[i];
        Fvector p;
        p.div(c.sum, c.weight);
        p.y += 0.7f;
        const float strength = c.weight / float(std::max(c.cells, 1u)); // средняя сила
        // мерцание - две синусоиды на своей фазе (по ключу скопления), не шум кадра (не дрожит при 144 Гц)
        const float ph = float(c.key % 1000) * 0.37f;
        const float fl = 1.f - g_set.light_flicker * (0.5f + 0.3f * _sin(t * 9.1f + ph) + 0.2f * _sin(t * 23.7f + ph * 2.f));
        const float k = g_set.light_brightness * std::clamp(strength, 0.2f, 1.f) * std::max(fl, 0.f);
        L->set_position(p);
        L->set_range(std::min(2.5f + g_set.light_range_k * _sqrt(float(c.cells)), g_set.light_range_max));
        L->set_color(g_set.light_color.x * k, g_set.light_color.y * k, g_set.light_color.z * k);
        L->set_active(true);
    }
    if (frame_census::enabled() && n)
        frame_census::add_count("fire", "lights", n);
}
} // namespace

XRGAMEPLAY_API void client_update()
{
    if (!with_visuals() ||
        (g_mirror.empty() && g_recent_head >= g_recent.size() && g_scorch_pending.empty() && g_body_mirror.empty()))
    {
        for (ref_light& L : g_fire_lights) // net530: огня нет - свет гаснет
            L->set_active(false);
        return;
    }
    load();
    const float dt = std::clamp(Device.fTimeDelta, 0.f, 0.05f);
    const Fvector& cam = Device.vCameraPosition;
    if (!g_mirror.empty())
        draw_flames(dt, cam);
    draw_embers(dt, cam);
    place_scorch(cam);
    if (!g_body_mirror.empty())
        draw_bodies(dt, cam);
    draw_lights(cam); // net530
}

void reset()
{
    if (g_model && (g_ignitions || g_hits))
        Msg("* fire: level done - ignitions %llu, burn hits %llu, packets %llu", (unsigned long long)g_ignitions,
            (unsigned long long)g_hits, (unsigned long long)g_sent);
    g_model.reset();
    g_model_level = nullptr;
    g_mirror.clear();
    g_burnt.clear();
    g_snapshot_burning = g_report_burning = false;
    g_recent.clear();
    g_recent_head = 0;
    g_scorch_count.clear();
    if (g_bodies_lit)
        Msg("* fire: bodies set on fire %llu", (unsigned long long)g_bodies_lit);
    g_bodies.clear(); // net416
    g_exposure.clear();
    g_body_mirror.clear();
    g_bodies_dirty = false;
    g_bodies_lit = 0;
    if (g_cf_rain_out || g_cf_wind_out || g_cf_relit) // net731
        Msg("* fire: campfires out by rain %llu, by wind %llu, relit %llu", (unsigned long long)g_cf_rain_out,
            (unsigned long long)g_cf_wind_out, (unsigned long long)g_cf_relit);
    if (g_campfires_lit || g_campfire_scatter || g_campfire_applied)
        Msg("* fire: campfires lit by fire %llu, scatter %llu, applied from server %llu",
            (unsigned long long)g_campfires_lit, (unsigned long long)g_campfire_scatter,
            (unsigned long long)g_campfire_applied);
    g_campfires.clear(); // net417
    g_campfire_sent.clear();
    g_campfire_accum = g_campfire_sync_accum = 0.f;
    g_campfire_clients = 0;
    g_campfires_lit = g_campfire_scatter = g_campfire_applied = 0;
    g_scorch_pending.clear();
    g_fire_lights.clear(); // net530: источники рендера - с уровнем
    if (g_scorch_placed)
        Msg("* fire: scorch marks placed %llu", (unsigned long long)g_scorch_placed);
    g_scorch_placed = 0;
    xr_delete(g_scorch_wm); // фабрика рендера - с уровнем
    g_accum = g_damage_accum = g_snapshot_accum = g_report_accum = 0.f;
    g_ignitions = g_hits = g_sent = 0;
    g_loaded = false;
}
} // namespace fire_world
