#pragma once
// net1082 (VG1b, doc/gpu_driven_plan.md 3d): формат level.vg - запечённая плотная сетка статики (тесселяция в геометрии).
//
// Отдельный файл рядом с уровнем (level.vg или level.vg_<вариант>): варианты с разной длиной ребра лежат рядом и не
// трогают level.b3. Только стандартная библиотека. Файл - чанки X-Ray (u32 id, u32 размер, тело).
// Вершины - сырые байты исходной вершины (stride и объявление - из level.geom, vb записи), позиция уже со смещением.
// Индексы u32 - относительно начала вершин записи. Кластеры - без DAG (VG1a строится поверх): индексы вершин u32
// относительно начала вершин записи.
#include <cstdint>

namespace xray::assets
{
constexpr std::uint32_t vg_magic = 0x31424756; // 'VGB1'
constexpr std::uint32_t vg_version = 1;
constexpr std::uint32_t vg_version_paged = 2; // net1095 (VG5): страницы групп DAG, потоковая подгрузка
constexpr std::uint32_t vg_formula_version = 1; // формула смещения (tess.h dg_pom_tess_disp) и раскладка решётки

enum VgChunk : std::uint32_t
{
    VG_HEADER = 1,           // VgHeader
    VG_VISUALS = 2,          // u32 count + VgVisual[count], по возрастанию visual
    VG_VERTICES = 3,         // u32 count (вершин) + байты (stride записи на вершину, записи подряд)
    VG_INDICES = 4,          // u32 count + u32[count]
    VG_CLUSTERS = 5,         // u32 count + B3Cluster[count]; B3Cluster::visual - индекс записи VgVisual
    VG_CLUSTER_VERTICES = 6, // u32 count + u32[count]
    VG_CLUSTER_TRIANGLES = 7, // u32 count + u8[count]
    // net1083 (VG1a): необязательный, по записи на каждый кластер VG_CLUSTERS (иначе все кластеры - листья, уровень 0)
    VG_CLUSTER_DAG = 8, // u32 count + VgClusterDag[count]
    // net1095 (VG5, формат версии 2): геометрия лежит страницами. Порядок чанков: VG_HEADER, VG2_PAGE_DATA (первым -
    // пишется потоком, размер дописывается), затем таблицы. Движок читает таблицы в память, страницы - по смещению
    VG2_INFO = 16,      // VgInfo2
    VG2_PAGE_DATA = 17, // байты страниц подряд (без u32 count); смещение страницы - от начала тела чанка
    VG2_CLUSTERS = 18,  // u32 count + VgPageCluster[count]
    VG2_GROUPS = 19,    // u32 count + u32[count]: страница, где лежат дочерние кластеры группы
    VG2_PAGES = 20      // u32 count + VgPage[count]
};

#pragma pack(push, 1)
struct VgHeader
{
    std::uint32_t magic;           // vg_magic
    std::uint32_t version;         // vg_version
    std::uint32_t formula_version; // vg_formula_version
    std::uint32_t visuals;         // записей VgVisual
    float edge_cm;                 // целевая длина ребра при запекании, см
    float relief_min_cm;           // рельеф участка ниже - не делился, см
    float min_edge_texels;         // ребро не мельче N текселей карты высот
    float cap_cm;                  // предел смещения, см
    float scale, gain;             // r_pom_scale, r_pom_tess_gain при запекании
    std::uint32_t max_factor;
    std::uint64_t size_level;      // исходники при сборке - для сообщения «устарел»
    std::uint64_t size_geom;
    std::uint64_t src_triangles;   // исходных треугольников этих видимых
    std::uint64_t triangles;       // запечённых
};
static_assert(sizeof(VgHeader) == 76);

struct VgVisual
{
    std::uint32_t visual;       // индекс в fsL_VISUALS
    std::uint32_t vb;           // буфер вершин level.geom (раскладка и stride)
    std::uint32_t stride;
    std::uint32_t hash;         // window_hash исходного окна
    std::uint32_t vertex_offset; // байт от начала VG_VERTICES (stride у записей разный)
    std::uint32_t vertex_count;
    std::uint32_t first_index;  // в VG_INDICES
    std::uint32_t index_count;
    std::uint32_t first_cluster; // в VG_CLUSTERS
    std::uint32_t cluster_count;
    std::uint32_t src_triangles;
    std::uint16_t shader;       // строка fsL_SHADERS
    std::uint8_t type;
    std::uint8_t reserved;
};
static_assert(sizeof(VgVisual) == 48);

// net1083 (VG1a): DAG уровней детализации. Кластеры уровня N+1 - упрощённые группы (около 4) кластеров уровня N; вершины -
// подмножество вершин записи (новых нет). Выбор кластера на GPU: рисуется, если ошибка кластера, спроецированная по его
// lod_sphere, не больше порога, а ошибка родителя (по parent_sphere) - больше. Монотонность: parent_error >= error,
// parent_sphere содержит lod_sphere; у корней parent_error = FLT_MAX.
struct VgClusterDag
{
    float lod_sphere[4];    // общая сфера группы, из которой получен кластер (у листа - его сфера), центр + радиус
    float error;            // м, ошибка упрощения кластера (у листа 0), накопленная вверх
    float parent_sphere[4]; // сфера группы-родителя
    float parent_error;     // м; FLT_MAX - корень
    std::uint32_t level;    // 0 - лист (плотная сетка запекания)
};
static_assert(sizeof(VgClusterDag) == 44);

// ---------------------------------------------------------------------------------------------------------------------
// net1095 (VG5): формат версии 2. VG_VISUALS - как в версии 1 (vertex_offset / first_index не используются; first_cluster
// и cluster_count - диапазон кластеров записи в VG2_CLUSTERS, кластеры записи идут подряд). Вершин и индексов записи
// в файле нет: каждая страница - самостоятельный кусок геометрии.
//
// Группа DAG G: дочерние кластеры (уровня n), из которых упрощением получены кластеры-родители (уровня n+1). Страница
// хранит дочерние кластеры целых групп (группа не делится между страницами) - чтобы уточнить кластер P достаточно
// одной страницы группы, из которой P получен (group_in). Корни (parent_error = FLT_MAX) - в корневых страницах,
// которые движок держит в памяти всегда. Номера вершин и индексы страницы - местные (u16).
struct VgInfo2
{
    std::uint32_t pages;
    std::uint32_t groups;
    std::uint32_t clusters;
    std::uint32_t root_pages;
    std::uint64_t page_data_bytes;
    std::uint64_t root_bytes;
    std::uint32_t max_page_bytes;
    std::uint32_t max_page_vertices;
    std::uint32_t max_page_indices;
    std::uint32_t reserved;
};
static_assert(sizeof(VgInfo2) == 48);

constexpr std::uint32_t vg_no_group = 0xFFFFFFFFu;
constexpr std::uint32_t vg_page_root = 1u; // флаг VgPage::flags: корневая страница

struct VgPageCluster
{
    float sphere[4];        // граница кластера (центр, радиус)
    std::int8_t cone_axis[3];
    std::int8_t cone_cutoff;
    float lod_sphere[4];
    float error;
    float parent_sphere[4];
    float parent_error;     // FLT_MAX - корень
    std::uint32_t level;
    std::uint32_t record;   // запись VgVisual
    std::uint32_t group_in; // группа, из которой получен кластер (его дочерние кластеры - на странице группы); vg_no_group - лист
    std::uint32_t page;     // страница, где лежат вершины и индексы кластера
    std::uint32_t first_index; // в индексах страницы
    std::uint32_t index_count;
    std::uint32_t digest;   // FNV-1a по содержимому вершин треугольников (сверка сборщика с источником)
};
static_assert(sizeof(VgPageCluster) == 88);

struct VgPage
{
    std::uint64_t offset;   // от начала тела VG2_PAGE_DATA
    std::uint32_t bytes;    // вершины (vertex_count * stride записи), затем индексы u16, выровнено на 4
    std::uint32_t vertex_count;
    std::uint32_t index_count;
    std::uint32_t first_cluster; // в VG2_CLUSTERS; кластеры страницы подряд
    std::uint32_t cluster_count;
    std::uint32_t record;
    std::uint32_t flags;    // vg_page_root
    std::uint32_t reserved;
};
static_assert(sizeof(VgPage) == 40);
#pragma pack(pop)
} // namespace xray::assets
