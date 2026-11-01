#pragma once
// net1078 (VG0, doc/gpu_driven_plan.md 3d): перепись запекания тесселяции в сетку. Сухой прогон: считает, сколько
// треугольников и памяти дало бы подразбиение статики уровня с запеканием смещения по карте высот материала
// (формула - dx11/tess.h dg_pom_tess_disp, без зависимости от камеры: полная доля вблизи). Ничего не пишет.
#include "LevelSource.h"
#include "TexturesB3.h" // ReadFile

#include <string>
#include <vector>

namespace xray::assets
{
struct VgOptions
{
    float edge_m{ 0.05f };      // целевая длина ребра, м
    float scale{ 1.f };         // r_pom_scale
    float gain{ 1.f };          // r_pom_tess_gain
    float cap_m{ 0.05f };       // r_pom_tess_maxm: предел смещения, м (0 - без предела)
    float relief_min_m{ 0.01f }; // net1079: рельеф участка меньше - не делится (оставляем пикселю, POM); было 0.002 по текстуре целиком
    float depth[8]{ 1.2f, 0.8f, 0.45f, 0.6f, 0.7f, 0.6f, 0.3f, 1.f }; // ps_r_pom_m_depth: brick, concrete, metal, tile, wood, plaster, glass, other
    unsigned max_factor{ 64 };  // r_pom_tess_max
    unsigned height_side{ 256 }; // мип карты высот для статистики
    float min_edge_texels{ 2.f }; // net1079: ребро не мельче N текселей карты высот в мире
};

// net1080: карта высот материала и слот строки fsL_SHADERS - общее для переписи и запекания
struct VgHeight
{
    bool found{};
    float spread{};        // p95 - p5 по альфе всей текстуры, 0..1
    std::string bump;
    u32 full_w{}, full_h{}; // размер карты (основной мип)
    u32 w{}, h{};           // выбранный мип
    std::vector<u8> alpha;  // альфа выбранного мипа
};

struct VgSlot
{
    u8 cls{ 11 }; // B3M_OTHER
    std::string texture;
    int pom_cls{ 7 };
    float depth{ 1.f };
    VgHeight height;
    bool opaque_bump{};
};

struct VgMaterials
{
    std::vector<VgSlot> slots; // индекс = номер строки шейдера уровня
    u32 missing_height{};
};

// Разброс высот (p95 - p5, 0..1) карты в uv-следе треугольника; след больше текстуры - разброс всей карты.
float vg_local_spread(const VgHeight& h, const float uv[3][2]);

VgMaterials vg_load_materials(const Level& level, const ReadFile& read_textures, const ReadFile& read_level,
    const ReadFile& read_configs, const VgOptions& options);

struct VgBucket
{
    u32 visuals{};
    u64 src_tris{};
    u64 dense_tris{}; // после подразбиения по целевой длине ребра
};

struct VgTexture
{
    std::string texture; // основная текстура
    std::string cls;     // класс POM (brick...)
    float depth{};       // глубина класса × авто
    float spread{};      // разброс высот карты (p95 - p5), доля 0..1
    float max_disp_m{};  // наибольшее смещение, м (разброс × шкала развёртки, с пределом)
    VgBucket b;
    bool relief{};
};

struct VgStats
{
    VgBucket relief;    // непрозрачные с картой высот и заметным рельефом - подразбиваются
    VgBucket flat;      // с картой высот, рельеф мал - не делятся
    VgBucket no_height; // непрозрачные без карты высот (в рантайме - Phong, если нормали расходятся)
    VgBucket terrain;   // террейн (B3M_TERRAIN): основа - карта высот, отдельный вопрос
    VgBucket other;     // прочие классы (альфа-тест, листва, стекло...)
    std::vector<VgTexture> textures; // по убыванию dense_tris
    // net1079: треугольники по рельефу УЧАСТКА (смещение в uv-следе): <2 мм, 2-5 мм, 5-10 мм, 1-2 см, 2-5 см, предел
    static constexpr int bins = 6;
    u64 bin_src[bins]{};
    u64 bin_dense[bins]{};
    u32 missing_height{};
    double seconds{};
};

VgStats vg_census(const Level& level, const Geometry& geom, const ReadFile& read_textures, const ReadFile& read_level,
    const ReadFile& read_configs, const VgOptions& options);

// Оценка памяти плотной сетки: вершина 32 байта на ~0,5 вершины на треугольник + индексы u32 (до кластеров и DAG).
inline double vg_bytes(u64 tris) { return double(tris) * (0.5 * 32.0 + 12.0); }
} // namespace xray::assets
