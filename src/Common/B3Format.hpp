#pragma once
// net378 (B3.1, doc/assets_plan.md): формат level.b3 - данные конвейера ресурсов рядом с уровнем.
//
// Только стандартная библиотека: заголовок читают и инструмент (xrAssetsBuild), и рендер. net380: лежит
// в Common (общие форматы файлов, как LevelStructure.hpp) - рендеру нельзя включать utils (tools/deps).
// Файл - чанки X-Ray (u32 id, u32 размер, тело), как level и level.geom.
//
// Прокси видимого - свой список индексов поверх вершин ТОГО ЖЕ окна исходника (level.geomx для
// видимых с быстрым путём, иначе level.geom): индексы - относительно vbase, как у исходных,
// новых вершин нет. Окно исходника записано целиком: движок сверяет его со своим видимым и,
// если не совпало (уровень пересобран, правка в игре), просто не берёт прокси этого видимого.
//
// net389 (B3.3): деревья - экземпляры (своя матрица) поверх общих сеток, прокси - на уникальную сетку
// (окно level.geom + строка шейдера), а не на видимый. Стволы - подмножество вершин, как у статики;
// крона - без прокси (net391: карточка уже минимум - 2 треугольника, разрежение сдвигает тень; B3_TREE_VERTICES
// оставлен для своих вершин, пока пуст). Чанки 4, 7, 8 необязательные:
// версия прежняя, рендер их пока не читает (потребитель - DG).
#include <cstdint>

namespace xray::assets
{
constexpr std::uint32_t b3_version = 1;

enum B3Chunk : std::uint32_t
{
    B3_HEADER = 1,         // B3Header
    B3_PROXY_VISUALS = 2,  // u32 count + B3ProxyVisual[count]
    B3_PROXY_INDICES = 3,  // u32 count + u16[count] - общий пул индексов прокси
    B3_TREE_PROXIES = 4,     // net389 (B3.3): u32 count + B3TreeProxy[count], по возрастанию окна
    B3_SHADER_MATERIALS = 5, // net386 (B3.4.2): u32 count + B3ShaderMaterial[count] + пул имён текстур
    // net881 (GD1, gpu_driven_plan.md): кластеры статики - чанки 6, 9, 10, 11 (все или ни одного), необязательные
    B3_CLUSTER_VISUALS = 6,    // u32 count + B3ClusterVisual[count], по возрастанию visual
    B3_TREE_INDICES = 7,     // net389: u32 count + u16[count] - пул индексов прокси деревьев
    B3_TREE_VERTICES = 8,    // net389: u32 count + вершины mu_model (32 байта)[count] - карточки кроны
    B3_CLUSTERS = 9,          // net881: u32 count + B3Cluster[count] - по видимым подряд
    B3_CLUSTER_VERTICES = 10, // net881: u32 count + u16[count] - вершины кластеров (относительно vbase окна видимого)
    B3_CLUSTER_TRIANGLES = 11, // net881: u32 count + u8[count] - тройки локальных индексов кластера (count кратно 3)
    // net948 (FP5.1, far_plan.md): LOD статики - окна индексов поверх вершин level.geom (необязательные, оба или ни одного)
    B3_LOD_VISUALS = 12, // u32 count + B3LodVisual[count], по возрастанию visual
    B3_LOD_INDICES = 13, // u32 count + u16[count] - пул индексов LOD (относительно vbase окна)
    // net952 (FP6.1): карта высот и цвета земли уровня (необязательный) - B3Heightmap + u16[w*h] высоты + u32[w*h] цвет
    B3_HEIGHTMAP = 14,
};

// net952 (FP6.1): земля уровня сверху - по треугольникам террейна (шейдеры levels\*): в клетке - наибольшая высота и
// цвет текстуры террейна (sRGB RGBA8, A = 255 - есть земля, 0 - нет). Высота u16: hmin + v / 65534 * (hmax - hmin),
// 0xFFFF - земли нет. Строки - по z (от z0), в строке - по x (от x0).
struct B3Heightmap
{
    float x0, z0;      // угол сетки (мир)
    float cell;        // сторона клетки, м
    std::uint32_t w, h;
    float hmin, hmax;
    std::uint32_t covered; // клеток с землёй
};
static_assert(sizeof(B3Heightmap) == 32);

// net881 (GD1): размер кластера - 128 вершин / 124 треугольника. Вершины в уровне с множеством швов (UV, лайтмап):
// при 64 упор в вершины - Затон 38,6 тыс. кластеров по 43 треугольника; при 128 - 22,1 тыс. по 76. Рисование - выборкой
// вершин (индекс = кластер << 7 | вершина кластера), предел вершин mesh shaders тут не нужен (GD6 - пересобрать)
constexpr std::uint32_t b3_cluster_max_vertices = 128;
constexpr std::uint32_t b3_cluster_max_triangles = 124;

enum B3Source : std::uint8_t
{
    B3_SOURCE_GEOM = 0,  // level.geom
    B3_SOURCE_GEOMX = 1, // level.geomx (быстрый путь: только позиции)
};

enum B3Flags : std::uint32_t
{
    B3_FLAG_LOCK_BORDER = 1u << 0, // края видимых не двигались (без щелей между соседями)
};

#pragma pack(push, 4)
struct B3Header
{
    std::uint32_t version;
    std::uint32_t flags;      // B3Flags
    float error;              // заданная ошибка прокси, м
    std::uint32_t visuals;    // видимых в level (fsL_VISUALS) при сборке
    std::uint64_t size_level; // размеры исходников при сборке - для сообщения «устарел»
    std::uint64_t size_geom;
    std::uint64_t size_geomx;
};
static_assert(sizeof(B3Header) == 40);

struct B3ProxyVisual
{
    std::uint32_t visual;     // индекс видимого в fsL_VISUALS
    std::uint8_t source;      // B3Source
    std::uint8_t flags;       // B3Flags (младшие биты)
    std::uint16_t reserved;
    std::uint32_t vb, vbase, vcount; // окно исходника: буфер вершин, начало, число
    std::uint32_t ib, ibase, icount; // буфер индексов, начало, число (полное окно SWI у progressive)
    std::uint32_t hash;       // FNV-1a индексов окна и позиций их вершин - для пересборки по частям
    std::uint32_t proxy_offset; // в пуле B3_PROXY_INDICES
    std::uint32_t proxy_count;  // индексов (кратно 3)
    float error;              // достигнутая ошибка, м
};
static_assert(sizeof(B3ProxyVisual) == 48);

// net948 (FP5.1): LOD видимого normal - до 3 уровней, упрощение meshoptimizer поверх тех же вершин окна level.geom
// (швы UV/нормалей - по позиции, края закреплены: щелей с соседями нет). Ошибка - абсолютная, м.
constexpr std::uint32_t b3_lod_levels = 3;
struct B3LodLevel
{
    std::uint32_t offset; // в пуле B3_LOD_INDICES
    std::uint32_t count;  // индексов (кратно 3)
    float error;          // достигнутая ошибка, м
};
struct B3LodVisual
{
    std::uint32_t visual;            // индекс видимого в fsL_VISUALS
    std::uint32_t vb, vbase, vcount; // окно level.geom
    std::uint32_t ib, ibase, icount;
    std::uint32_t hash;              // как у B3ProxyVisual
    std::uint32_t levels;            // заполнено уровней (1..b3_lod_levels)
    B3LodLevel lod[b3_lod_levels];
};
static_assert(sizeof(B3LodVisual) == 72);

// net386 (B3.4.2): материал строки fsL_SHADERS уровня - что DG нужно знать о поверхности без текстур.
// Чанк необязательный: level.b3 без него (net378-385) читается как раньше, версия не меняется.
enum B3MaterialClass : std::uint8_t
{
    B3M_OPAQUE = 0,      // default, def_vertex, def_objects_lod, flora\\trunk_wave, прочие def_shaders\\def_*
    B3M_ALPHA_TEST = 1,  // def_aref, def_aref_v
    B3M_FOLIAGE = 2,     // flora\\leaf_wave (альфа-тест, ветер)
    B3M_BLEND = 3,       // def_trans, def_trans_v, def_objects_lod_trans
    B3M_EMISSIVE = 4,    // selflight
    B3M_TERRAIN = 5,     // levels\\<уровень>_<материал> (текстура - terrain\\terrain_<уровень> из папки уровня)
    B3M_WATER = 6,       // effects\\water*
    B3M_DECAL = 7,       // effects\\wallmark*
    B3M_GLOW = 8,        // effects\\glow
    B3M_LIGHT_PLANE = 9, // effects\\lightplanes
    B3M_LOD = 10,        // details\\lod (level_lods - атлас дальних деревьев)
    B3M_OTHER = 11,      // шейдер не опознан
};

enum B3MaterialFlags : std::uint8_t
{
    B3M_LIGHTMAP = 1u << 0,        // в строке есть лайтмапы (lmap#)
    B3M_VERTEX_LIT = 1u << 1,      // освещение в вершинах (def_vertex, *_v)
    B3M_LEVEL_TEXTURE = 1u << 2,   // текстура из папки уровня ($level$: террейн, level_lods)
    B3M_FROM_SOURCE = 1u << 3,     // записи в textures.b3 нет - посчитано по .dds (без переопределений)
    B3M_TEXTURE_MISSING = 1u << 4, // текстуры нет нигде - значения по умолчанию
};

struct B3ShaderMaterial
{
    std::uint32_t shader;       // индекс в fsL_SHADERS (запись на каждый, кроме [0])
    std::uint8_t cls;           // B3MaterialClass
    std::uint8_t flags;         // B3MaterialFlags
    std::uint16_t reserved;
    std::uint32_t texture;      // смещение имени текстуры в пуле за записями (как в textures.b3)
    float albedo[3];            // линейное, как в textures.b3
    float opacity;
    float roughness;
    float metalness;
    std::uint32_t texture_hash; // B3Texture::hash на момент сборки (0 - текстуры нет) - устаревание
};
static_assert(sizeof(B3ShaderMaterial) == 40);

// net389 (B3.3): прокси уникальной сетки дерева.
enum B3TreeKind : std::uint8_t
{
    B3TK_TRUNK = 0,  // flora\\trunk_wave - упрощение, подмножество вершин
    B3TK_LEAF = 1,   // flora\\leaf_wave - крона: прокси нет, в тени - исходник (net391, assets_plan §B3.3)
    B3TK_OPAQUE = 2, // прочие шейдеры деревьев (def_objects_lod) - как ствол
};

enum B3TreeFlags : std::uint8_t
{
    B3TP_OWN_VERTICES = 1u << 0, // индексы - в вершины B3_TREE_VERTICES (vertex_offset), иначе - в окно исходника
};

constexpr std::uint32_t b3_tree_vertex_size = 32; // mu_model_decl: позиция, нормаль, T, B, short4 (UV, ветер)

struct B3TreeProxy
{
    std::uint32_t shader;    // строка fsL_SHADERS (у всех экземпляров сетки одна)
    std::uint8_t kind;       // B3TreeKind
    std::uint8_t flags;      // B3TreeFlags
    std::uint16_t shadow_diff; // net390: расхождение маски тени прокси с исходником (мягкое, 1/10000), 0 - нет прокси
    std::uint32_t vb, vbase, vcount; // окно level.geom (у PM - полное окно SWI)
    std::uint32_t ib, ibase, icount;
    std::uint32_t hash;      // как у B3ProxyVisual
    std::uint32_t instances; // экземпляров на уровне при сборке
    float max_scale;         // наибольший масштаб экземпляра (ошибка в координатах модели = error / max_scale)
    std::uint32_t index_offset, index_count;   // B3_TREE_INDICES; 0 - прокси нет (рисовать исходник)
    std::uint32_t vertex_offset, vertex_count; // B3_TREE_VERTICES (B3TP_OWN_VERTICES), иначе 0
    float error;             // достигнутая ошибка в мире (с max_scale), м
};
static_assert(sizeof(B3TreeProxy) == 64);

// net881 (GD1): кластеры статики уровня (normal; progressive - самое детальное окно SWI). Вершины - те же
// level.geom (окно видимого), кластер - список вершин окна (u16, относительно vbase) и треугольников (u8 тройки).
// Запись на видимый с хешем окна - правка/перенос одного видимого перестраивает только его кластеры.
struct B3ClusterVisual
{
    std::uint32_t visual;         // индекс в fsL_VISUALS
    std::uint32_t vb, vbase, vcount; // окно level.geom
    std::uint32_t ib, ibase, icount; // индексы, взятые в кластеры (progressive - SWI[0]: ibase со смещением)
    std::uint32_t hash;           // window_hash окна (как у прокси)
    std::uint32_t first_cluster;  // в B3_CLUSTERS
    std::uint32_t cluster_count;
    std::uint16_t shader;         // строка fsL_SHADERS
    std::uint8_t type;            // VisualType
    std::uint8_t reserved;
};
static_assert(sizeof(B3ClusterVisual) == 44);

struct B3Cluster
{
    float sphere[4];              // центр (мир - статика в мировых координатах), радиус
    std::int8_t cone_axis[3];     // конус нормалей (SNORM, /127)
    std::int8_t cone_cutoff;      // cos половины угла (SNORM); 127 - отсечения по конусу нет
    std::uint32_t vertex_offset;  // в B3_CLUSTER_VERTICES
    std::uint32_t triangle_offset; // в B3_CLUSTER_TRIANGLES (байт, кратно 3)
    std::uint8_t vertex_count;    // <= b3_cluster_max_vertices
    std::uint8_t triangle_count;  // <= b3_cluster_max_triangles
    std::uint16_t reserved;
    std::uint32_t visual;         // индекс записи B3ClusterVisual
};
static_assert(sizeof(B3Cluster) == 36);
#pragma pack(pop)

// ---------------------------------------------------------------------------------------------
// net385 (B3.4.1): textures.b3 - материал рендера на диффузную текстуру (gamedata/textures/textures.b3).
// Считается по малому мипу (сторона <= 64) исходного DDS: среднее альбедо, альфа, глянец из _bump.
// Шероховатости и металличности в игре нет: шероховатость - временно из глянца (b3_roughness_mapping),
// металличность - 0 (кандидаты помечены флагом, решение - человеком через b3_materials.ltx, B3.4.3).
constexpr std::uint32_t b3_textures_version = 1;
constexpr std::uint32_t b3_roughness_mapping = 1; // 1: roughness = clamp(1 - sqrt(gloss), 0.2, 1)

enum B3TexChunk : std::uint32_t
{
    B3T_HEADER = 1,  // B3TexturesHeader
    B3T_RECORDS = 2, // u32 count + B3Texture[count], по возрастанию имени
    B3T_NAMES = 3,   // пул строк: имя текстуры с нулём, нижний регистр, разделитель '\\', без .dds
};

enum B3TexFlags : std::uint32_t
{
    B3T_THM_ALPHA = 1u << 0,        // .thm flHasAlpha: альфа учитывается (альфа-тест или смешивание)
    B3T_BUMP = 1u << 1,             // глянец - из _bump (.thm bump_name)
    B3T_BUMP_MISSING = 1u << 2,     // в .thm указан bump, файла нет - глянец по умолчанию
    B3T_NO_THM = 1u << 3,           // .thm нет - альфа по формату, модель освещения 0
    B3T_DETAIL = 1u << 4,           // у текстуры есть detail (.thm detail_name)
    B3T_METAL_CANDIDATE = 1u << 5,  // кандидат в металлы (.thm Metal-смесь или папка mtl\\) - на просмотр
    B3T_OVERRIDE = 1u << 6,         // значения из b3_materials.ltx (B3.4.3)
    B3T_CUBE = 1u << 7,             // кубическая: посчитана по грани +X
};

enum B3TexFormat : std::uint8_t
{
    B3TF_UNKNOWN = 0,
    B3TF_BC1,
    B3TF_BC2,
    B3TF_BC3,
    B3TF_BC4,
    B3TF_BC5,
    B3TF_RGBA8, // любой 32-битный RGB(A) по маскам
    B3TF_RGB8,  // 24 бита
    B3TF_L8,
    B3TF_A8,
    B3TF_L8A8,
};

#pragma pack(push, 4)
struct B3TexturesHeader
{
    std::uint32_t version;           // b3_textures_version
    std::uint32_t count;             // записей
    std::uint32_t roughness_mapping; // b3_roughness_mapping при сборке
    std::uint32_t overrides_hash;    // net387: FNV-1a configs/b3_materials.ltx при сборке (0 - файла не было)
};
static_assert(sizeof(B3TexturesHeader) == 16);

struct B3Texture
{
    std::uint32_t name;    // смещение в B3T_NAMES
    std::uint32_t flags;   // B3TexFlags
    float albedo[3];       // среднее, линейное; при альфе - по непрозрачным текселям (альфа >= 0.5)
    float alpha;           // средняя альфа (1 без альфы)
    float opacity;         // доля текселей с альфой >= 0.5 (1 без альфы)
    float gloss;           // средний _bump.x^2 (как S.gloss в sload.h); без bump - def_gloss 2/255
    float roughness;       // из глянца по roughness_mapping; или из b3_materials.ltx
    float metalness;       // 0; 1 - по b3_materials.ltx
    std::uint8_t lighting; // .thm material: 0 OrenNayar-Blin, 1 Blin-Phong, 2 Phong-Metal, 3 Metal-OrenNayar
    std::uint8_t format;   // B3TexFormat исходника
    std::uint8_t width_log2, height_log2; // размер основного мипа
    float lighting_weight; // .thm material_weight
    std::uint32_t hash;    // FNV-1a: размер и заголовок .dds, байты взятого мипа, .thm, мип _bump - устаревание
};
static_assert(sizeof(B3Texture) == 52);
#pragma pack(pop)

// ---------------------------------------------------------------------------------------------
// net392 (B3.5.1): meshes.b3 - прокси частей скелетных моделей (gamedata/meshes/meshes.b3). Статичных OGF
// в ЗП нет (статика вкомпилирована в уровень): модель - кости и части, у части свои вершины (поза привязки)
// и индексы. Прокси - подмножество вершин части (скиннинг тот же), индексы - в вершины части, как у
// исходных; ошибка подобрана по маске тени (ShadowMask.h). Запись находится по пути модели и номеру части
// (порядок частей - как у загрузчика: сама модель, затем OGF_CHILDREN по порядку, в глубину).
constexpr std::uint32_t b3_meshes_version = 1;

enum B3MeshChunk : std::uint32_t
{
    B3MS_HEADER = 1,  // B3MeshesHeader
    B3MS_PARTS = 2,   // u32 count + B3MeshPart[count], по возрастанию пути модели, затем номера части
    B3MS_INDICES = 3, // u32 count + u16[count] - пул индексов прокси
    B3MS_NAMES = 4,   // пул строк: путь модели (относительно meshes, нижний регистр, '\\', без .ogf), текстура, шейдер
};

enum B3MeshPartFlags : std::uint8_t
{
    B3MP_SWI = 1u << 0,        // часть с SWI (skel_pm): окно - полное окно SWI (sw[0])
    B3MP_ALPHA_TEST = 1u << 1, // маска тени - с альфа-тестом текстуры (шейдер *aref*)
    B3MP_NO_PROXY = 1u << 2,   // маска не сошлась ни при какой ошибке - рисовать исходник
};

#pragma pack(push, 4)
struct B3MeshesHeader
{
    std::uint32_t version;   // b3_meshes_version
    std::uint32_t models;    // моделей при сборке
    std::uint32_t parts;     // записей
    float shadow_tolerance;  // допуск мягкого расхождения маски при сборке
};
static_assert(sizeof(B3MeshesHeader) == 16);

struct B3MeshPart
{
    std::uint32_t model;    // смещение пути модели в B3MS_NAMES
    std::uint32_t texture;  // смещение имени текстуры (OGF_TEXTURE)
    std::uint32_t shader;   // смещение имени шейдера
    std::uint16_t part;     // номер части в модели
    std::uint8_t flags;     // B3MeshPartFlags
    std::uint8_t type;      // MT_* части (4 skel_pm, 5 skel_st)
    std::uint32_t vcount;   // вершин части
    std::uint32_t ibase, icount;   // окно в индексах части (у SWI - полное окно)
    std::uint32_t hash;     // FNV-1a индексов окна и позиций их вершин - устаревание
    std::uint32_t index_offset, index_count; // B3MS_INDICES; 0 - прокси нет (B3MP_NO_PROXY)
    float error;            // достигнутая ошибка, м
    std::uint16_t shadow_diff; // мягкое расхождение маски тени, 1/10000
    std::uint16_t reserved;
};
static_assert(sizeof(B3MeshPart) == 48);
#pragma pack(pop)
} // namespace xray::assets
