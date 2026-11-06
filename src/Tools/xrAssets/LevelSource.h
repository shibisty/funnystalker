#pragma once
// net378 (B3.1): чтение уровня без движка - level (шейдеры, видимые, секторы), level.geom и
// level.geomx (буферы вершин и индексов, SWI). Только стандартная библиотека: байты файла
// приходят снаружи (инструмент читает с диска, тесты - из памяти, движок - через свою FS).
// Форматы - как у рендера: r2_loader.cpp (LoadBuffers, LoadSWIs, LoadVisuals), FVisual.cpp,
// FProgressive.cpp, FTreeVisual.cpp, FHierrarhyVisual.cpp.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace xray::assets
{
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

struct Span
{
    const u8* data{};
    size_t size{};
};

struct Chunk
{
    u32 id{};
    Span body;
};

// Чанки подряд в span (u32 id, u32 размер). Обрезанный хвост - ошибка (false).
bool read_chunks(Span s, std::vector<Chunk>& out);
// Первый чанк с id или пустой span (data == nullptr).
Span find_chunk(Span s, u32 id);

// Типы видимых (xrCore/FMesh.hpp, MT_*).
enum VisualType : u8
{
    VT_NORMAL = 0,
    VT_HIERARCHY = 1,
    VT_PROGRESSIVE = 2,
    VT_LOD = 6,
    VT_TREE_ST = 7,
    VT_TREE_PM = 11,
};

// Окно геометрии видимого (OGF_GCONTAINER): буфер вершин, начало, число; буфер индексов, начало, число.
struct GeomWindow
{
    u32 vb{}, vbase{}, vcount{};
    u32 ib{}, ibase{}, icount{};
    bool valid{};
};

struct SlideWindow // FSlideWindow: смещение в индексах от ibase, треугольники, вершины
{
    u32 offset{};
    u16 tris{};
    u16 verts{};
};

struct Visual
{
    u32 index{};
    u8 type{};
    u16 shader{};
    float box[6]{};    // min, max
    float sphere[4]{}; // центр, радиус
    GeomWindow geom;   // level.geom
    GeomWindow fast;   // level.geomx (OGF_FASTPATH)
    std::vector<SlideWindow> swi;      // OGF_SWIDATA
    std::vector<SlideWindow> fast_swi; // OGF_FASTPATH / OGF_SWIDATA
    u32 swi_container{ ~0u };          // OGF_SWICONTAINER (деревья PM): индекс в SWI уровня
    std::vector<u32> children;         // OGF_CHILDREN_L
    float tree_xform[16]{};            // net389: OGF_TREEDEF2 (деревья) - матрица экземпляра (Fmatrix)
    bool has_tree_xform{};
};

// net389: наибольший масштаб матрицы экземпляра дерева (длина осей i, j, k); 1 - не дерево.
float tree_scale(const Visual& v);

struct Level
{
    std::vector<std::string> shaders; // "шейдер/текстуры", [0] - зарезервирован (пустой)
    std::vector<Visual> visuals;
    std::vector<u32> sector_roots;    // корневой видимый каждого сектора
};

// net1080: элемент объявления вершины (D3DVERTEXELEMENT9) - для запекания, где вершины интерполируются целиком
struct VertexElement
{
    u16 offset{};
    u8 type{};        // D3DDECLTYPE
    u8 usage{};       // D3DDECLUSAGE: POSITION 0, NORMAL 3, TEXCOORD 5, TANGENT 6, BINORMAL 7
    u8 usage_index{};
};

struct VertexBuffer
{
    u32 count{};
    std::vector<VertexElement> elements; // net1080
    u32 stride{};
    u32 position_offset{}; // D3DDECLUSAGE_POSITION, float3
    u32 uv_offset{};       // net390: D3DDECLUSAGE_TEXCOORD 0 (uv_type - D3DDECLTYPE: FLOAT2 1, SHORT2 6, SHORT4 7)
    u8 uv_type{ 0xFF };    // 0xFF - нет
    const u8* data{};      // внутри байтов файла - файл должен жить, пока жив Geometry
};

struct Geometry
{
    std::vector<VertexBuffer> vb;
    std::vector<std::vector<u16>> ib;
    std::vector<std::vector<SlideWindow>> swis; // fsL_SWIS
};

bool parse_level(Span file, Level& out, std::string& error);
bool parse_geometry(Span file, Geometry& out, std::string& error);

// Позиция вершины i буфера (без выравнивания - через memcpy).
void vertex_position(const VertexBuffer& vb, u32 i, float out[3]);

// net390: UV вершины i (первая пара TEXCOORD 0). short-форматы умножаются на short_scale (деревья:
// 1 / FTreeVisual_quant = 1/2048, как consts в tree-шейдерах). false - UV нет или формат другой.
bool vertex_uv(const VertexBuffer& vb, u32 i, float short_scale, float out[2]);

// Окно, из которого строится прокси видимого: быстрый путь, если он есть (и fast != nullptr), для
// progressive - полное окно SWI (sw[0]). false - у видимого нет своей геометрии (иерархия, LOD) или
// окно выходит за буферы.
struct SourceWindow
{
    GeomWindow window;
    bool fast{};
};
bool source_window(const Visual& v, const Geometry& geom, const Geometry* fast, SourceWindow& out);
} // namespace xray::assets
