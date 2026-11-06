#pragma once
// net1098 (GI, doc/gi_plan.md, G1): ресурсы динамического непрямого света - разреженное поле расстояний (SDF) по образцу
// AMD FidelityFX Brixelizer 1.0 (SDK v1.1.4, MIT): каскады вложенных кубов по 64 кирпича (кирпич 8x8x8, R8_UNORM) в общем
// 3D-атласе. G1 - только ресурсы и сведения о геометрии (источник - запечённая статика level.vg); построение SDF - G2.
// Типов Diligent здесь нет (как в dg_passes.h).
#include <cstdint>

namespace Diligent
{
struct IBuffer;
struct ITexture;
} // namespace Diligent

namespace xray::render::dg
{
// Постоянные образца (ffx_brixelizer_host_gpu_shared.h): размеры не менять без шейдеров G2
constexpr unsigned kGiMaxCascades = 24;
constexpr unsigned kGiCascadeBricks = 64; // кирпичей по ребру каскада
constexpr unsigned kGiBrickVoxels = 8; // вокселей по ребру кирпича
constexpr unsigned kGiAtlasSize = 512; // вокселей по ребру атласа (64 кирпича)
constexpr unsigned kGiMaxBricks = 1u << 18;

struct GiConfig
{
    unsigned cascades{3}; // число каскадов (1..8); воксель каскада k = voxel * 2^k
    float voxel{0.25f}; // метры, самый мелкий каскад
    unsigned scratch_mb{256}; // рабочий буфер построения (счётчики, ссылки кирпич-треугольник)
    int debug{}; // net1099: 1 - статистика построения, 2 - ещё сверка атласа с расчётом на CPU
};

// Сведения о статике уровня, из которой строится SDF (level.vg)
struct GiGeometryStats
{
    unsigned instances{}; // записи (визуалы)
    unsigned clusters{};
    std::uint64_t leaf_triangles{}; // лист - полная детализация
    std::uint64_t root_triangles{}; // корни DAG - самая грубая детализация
    float aabb_min[3]{};
    float aabb_max[3]{};
};

// Создаёт ресурсы каскадов; false - ресурсов не вышло (причина в логе), D3D11 - всегда false. Повторный вызов пересоздаёт
bool gi_init(const GiConfig& cfg, const GiGeometryStats& stats);
void gi_release();
[[nodiscard]] bool gi_active();
void gi_shutdown(); // net1099: ещё и шейдеры, PSO, константы проходов - до отпускания устройства
// net1099 (G2a): сведения о каскадах и треугольники статики внутри куба каскада (мировые позиции, 9 float на треугольник)
[[nodiscard]] unsigned gi_cascade_count();
[[nodiscard]] float gi_cascade_voxel(unsigned k); // м
[[nodiscard]] float gi_cascade_extent(unsigned k); // м по ребру куба
// center - центр куба каскада (кратен кирпичу); заменяет набор каскада, 0 треугольников - освободить
bool gi_upload_triangles(unsigned k, const float* xyz9, unsigned triangles, const float center[3]);
// net1099 (G2b/G2c): вокселизация треугольников каскадов в кирпичи и расстояния в атлас (по проходам: clear, count, alloc, fill, sdf).
// Один раз после gi_upload_triangles всех каскадов; ждёт GPU и пишет статистику в лог
bool gi_build(unsigned only = 0xFFFFFFFFu); // only - один каскад (пересборка при смещении камеры), иначе все
[[nodiscard]] bool gi_cascade_center(unsigned k, float out[3]); // центр куба каскада (кратен кирпичу)
// net1101: ресурсы для отладочного вида (dg_gi_view): атлас, карты кирпичей первых каскадов (до 4, только построенные подряд)
struct GiViewResources
{
    Diligent::ITexture* atlas{};
    Diligent::IBuffer* map[4]{};
    float corner[4][3]{};
    float voxel[4]{};
    unsigned cascades{};
    Diligent::ITexture* radiance{}; // net1105 (G4): кэш излучения (RGBA16F, ячейка = 2x2x2 вокселя, a = 1 - ячейка у поверхности)
    Diligent::ITexture* albedo{}; // net1105: альбедо ячеек, снятое с G-буфера (a = 1 - видели)
};
[[nodiscard]] bool gi_view_resources(GiViewResources& r);
// net1105 (G4): общий HLSL выборки SDF (карты кирпичей, атлас, sdf_world); ждёт cbuffer с g_corner[4] (xyz угол, w воксель) и g_p.x - каскадов
[[nodiscard]] const char* gi_sdf_hlsl();
// net1105 (G4): освещение кэша излучения. Каждый кадр: захват альбедо ячеек с G-буфера камеры, затем прямой свет (солнце с мягкой тенью
// по SDF) и свет неба (видимость неба лучами по SDF) для всех ячеек у поверхности: radiance = albedo * (солнце + небо)
struct GiLightParams
{
    unsigned width{}, height{}; // G-буфер
    float proj[4]{}; // _11, _22, _31, _32
    float right[3]{}, up[3]{}, fwd[3]{}, cam[3]{};
    float to_sun[3]{0.f, 1.f, 0.f}; // единичный вектор на солнце
    float sun[3]{}; // цвет солнца
    float sky[3]{}; // свет неба (ambient + hemi)
    float albedo_default{0.35f}; // ячейкам, которых камера ещё не видела
    int diffuse{}; // net1106 (G5): 0 - зонды не считать; 1 - отскок (промах = 0); 2, 3 - полный свет (промах = небо), для отладки
    unsigned frame{}; // номер кадра (поворот и дрожь лучей зондов)
    unsigned light_split{1}; // net1121: свет кэша - за кадр 1/N кирпичей каждого каскада (по кругу), 1 - все
};
bool gi_light_run(Diligent::ITexture* position, Diligent::ITexture* normal, Diligent::ITexture* albedo, const GiLightParams& p);
// net1106 (G5): экранные зонды (по зонду на 8x8 пикселей): rgb - освещённость (среднее излучение по полусфере вокруг нормали),
// pg: xyz - нормаль в мире, w - z вида (< 0 - зонда нет). Текстуры последнего кадра
struct GiProbeResources
{
    Diligent::ITexture* irradiance{};
    Diligent::ITexture* geometry{};
    unsigned w{}, h{}; // зондов
};
[[nodiscard]] bool gi_probe_resources(GiProbeResources& r);
} // namespace xray::render::dg
