#pragma once
// net378 (B3.1, doc/assets_plan.md): сборка level.b3 - прокси статики уровня, запись и чтение.
#include "Core/xrCore/common/B3Format.hpp" // net380: общий формат (рендер тоже читает)
#include "Proxy.h"
#include "Cluster.h" // net881

#include <map>

namespace xray::assets
{
struct LevelB3
{
    B3Header header{};
    std::vector<B3ProxyVisual> visuals; // по возрастанию visual
    std::vector<u16> indices;           // пул индексов прокси
    // net386 (B3.4.2): материалы строк fsL_SHADERS (пусто - чанка нет); имена - пул как в textures.b3
    std::vector<B3ShaderMaterial> materials;
    std::string material_names;
    // net389 (B3.3): прокси уникальных сеток деревьев (пусто - чанков нет)
    std::vector<B3TreeProxy> trees;   // по возрастанию окна, затем строки шейдера
    std::vector<u16> tree_indices;
    std::vector<u8> tree_vertices;    // b3_tree_vertex_size на вершину
    // net881 (GD1): кластеры статики (пусто - чанков нет)
    std::vector<B3ClusterVisual> cluster_visuals; // по возрастанию visual
    std::vector<B3Cluster> clusters;
    std::vector<u16> cluster_vertices;
    std::vector<u8> cluster_triangles;
    // net948 (FP5.1): LOD статики (пусто - чанков нет)
    std::vector<B3LodVisual> lod_visuals;
    std::vector<u16> lod_indices;
    // net952 (FP6.1): карта высот земли (тело чанка B3_HEIGHTMAP; пусто - чанка нет)
    std::vector<u8> heightmap;
};

struct BuildOptions
{
    ProxyOptions proxy;
    unsigned threads{}; // 0 - по числу ядер
    // net390 (B3.3.2): стволы деревьев - ошибка подбирается по маске тени: proxy.error, /2, /4, /10 - первая,
    // у которой мягкое расхождение маски (ShadowMask.h) по трём направлениям солнца не больше допуска;
    // ни одна не прошла - прокси нет (тонкие ветви при любой ошибке пропадают).
    float tree_shadow_tolerance{ 0.05f };
    u32 tree_mask_resolution{ 128 };
    bool clusters{ true }; // net881 (GD1): кластеры статики (-no_clusters - без них)
    bool lods{ true };     // net948 (FP5.1): LOD статики (-no_lods - без них)
    float lod_errors[b3_lod_levels]{ 0.05f, 0.15f, 0.40f }; // м; уровень берётся, если треугольников <= 80 % прежнего
};

struct BuildStats
{
    u32 visuals{};  // всего в уровне
    u32 proxied{};  // получили прокси
    u32 failed{};   // окно испорчено (индекс за пределами)
    u64 tris{};     // треугольников исходника у получивших прокси
    u64 proxy_tris{};
    float max_error{};
    struct Type
    {
        u32 visuals{};
        u64 tris{}, proxy_tris{};
    };
    std::map<u8, Type> by_type; // VisualType
    // net389: деревья по виду (B3TreeKind) - сетки, экземпляры, треугольники с учётом экземпляров
    struct Tree
    {
        u32 meshes{}, instances{}, proxied{};
        u64 tris{}, proxy_tris{}; // у сеток без прокси proxy_tris = tris
        float max_error{};
        u32 refined{};            // net390: ошибка уменьшена по маске тени
        u32 rejected{};           // net390: маска не сошлась ни при какой ошибке - без прокси
        float max_shadow_diff{};  // net390: наибольшее расхождение маски у записанных прокси
    };
    std::map<u8, Tree> trees;
    // net881: кластеры - видимых, кластеров, треугольников; полнота (средние треугольники/вершины на кластер)
    u32 cluster_visuals{}, clusters{}, cluster_failed{};
    u64 cluster_tris{}, cluster_verts{};
    // net948: LOD - видимых с LOD, треугольники исходника и по уровням (у видимых без уровня - как прежний)
    u32 lod_visuals{};
    u64 lod_tris_src{}, lod_tris[b3_lod_levels]{};
    double seconds{};
};

// Прокси для статики уровня: normal и progressive; net389 - деревья (уникальные сетки: стволы и прочие
// непрозрачные - упрощение, крона - пока без прокси). fast - level.geomx или nullptr.
// sizes - размеры исходников (для заголовка).
LevelB3 build_level_b3(const Level& level, const Geometry& geom, const Geometry* fast, u64 size_level, u64 size_geom,
    u64 size_geomx, const BuildOptions& options, BuildStats& stats);

std::vector<u8> write_level_b3(const LevelB3& b3);
bool read_level_b3(Span file, LevelB3& out, std::string& error);

// Проверка собранного против исходника: окно каждой записи совпадает с видимым, индексы прокси - в
// пределах окна и только из вершин, на которые ссылается исходник. Пусто - всё верно.
std::string verify_level_b3(const LevelB3& b3, const Level& level, const Geometry& geom, const Geometry* fast);

// net389: вид сетки дерева по строке шейдера ("flora\\leaf_wave/trees\\...").
u8 tree_kind(const std::string& shader);
} // namespace xray::assets
