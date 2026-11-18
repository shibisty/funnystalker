#pragma once
// net1375 (NG2a, doc/ng_plan.md §6c): плоский список источников для кластеров света NG + эталонная раскладка по кластерам на ЦП.
// Алгоритм сетки - по Spartan Engine (MIT, Copyright (c) 2015-2026 Panos Karabelas): лог-срезы по z, AABB кластера в view-пространстве,
// сфера-AABB и конус-AABB. Подробности и лицензия - licenses/spartan-engine.txt.

namespace xray::render::RENDER_NAMESPACE
{
class light_Package; // net1395
}

namespace xray::render::RENDER_NAMESPACE::ng
{
constexpr u32 CLUSTER_X = 16;
constexpr u32 CLUSTER_Y = 9;
constexpr u32 CLUSTER_Z = 24;
constexpr u32 CLUSTER_MAX_LIGHTS = 64;

enum : u32
{
    NGL_POINT = 1u << 1,
    NGL_SPOT = 1u << 2,
    NGL_SHADOW = 1u << 3,
    NGL_PENDING = 1u << 4, // ждёт результата OCCQ (LP_pending)
};

struct NgLight
{
    Fvector pos; // мир
    float range;
    Fvector dir; // мир, для spot
    float cone_half; // рад, для spot
    float intensity; // макс. канал цвета * яркость
    u32 flags;
};

extern int ps_ng_pipeline; // консоль `ng_pipeline` (NG3a): 0 - как DG, 1 - точечные лампы без тени идут по спискам кластеров
extern int ps_ng_shadow_cache; // консоль `ng_shadow_cache` (net1395/1397): 1 - раз в 120 кадров в лог, сколько затенённых ламп годны к повтору карты (сухой прогон); 2 - кэш карт теней включён
// net1397/1398 (NG4a-2/3): кэш статического слоя карт теней групп ламп (слой 0 атласа). batch - лампы одной группы (одна smap_ID)
int shadow_cache_lookup(const xr_vector<light*>& batch); // слот кэша, если слой статики этой группы уже лежит в кэше; иначе -1
bool shadow_cache_capture_wanted(const xr_vector<light*>& batch); // группа не менялась с прошлого кадра - стоит нарисовать слой статики и положить в кэш
void shadow_cache_store(const xr_vector<light*>& batch); // слой 0 атласа (только статика) - в кэш
void shadow_cache_stats_frame(); // конец кадра света: раз в 120 кадров итог в лог
void shadow_cache_probe(const light_Package& LP); // зовёт render_lights после упорядочивания затенённых ламп
extern int ps_ng_light_stress_shadow; // консоль `ng_light_stress_shadow` (net1394): 1 - прожекторы стенда с тенью (только с `ng_light_stress_spot 1`)
extern int ps_ng_light_stress_spot; // консоль `ng_light_stress_spot` (net1389): 1 - лампы стенда не точечные, а прожекторы без тени (NG3a-4)
extern int ps_ng_light_stress; // консоль `ng_light_stress` (net1384): N фиктивных точечных ламп без тени перед камерой - стенд цены света (DG и NG видят одни и те же лампы)
void stress_release(); // ClearEnv: погасить и освободить лампы стенда
extern int ps_ng_cluster_debug; // консоль `ng_cluster_debug`: 0 выкл, 1 эталон ЦП в лог, 2 + GPU-проход и сверка

void register_light_nodes(); // из register_builtin_nodes
void gather_lights(); // узел NG после rp_light_vis
const xr_vector<NgLight>& lights();
} // namespace xray::render::RENDER_NAMESPACE::ng
