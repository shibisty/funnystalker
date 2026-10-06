#pragma once
// net390 (B3.3.2, doc/assets_plan.md): маска тени сетки на ЦП - ортографическая проекция вдоль направления
// солнца с альфа-тестом по текстуре (как проход карты тени листвы). Проверка прокси деревьев без рендера:
// маска исходника против маски прокси в одном кадре. Только стандартная библиотека.
#include "LevelSource.h"
#include "Proxy.h" // net392: подбор ошибки прокси по маске

#include <array>
#include <vector>

namespace xray::assets
{
// Альфа текстуры (ближайший тексел, повтор по краям).
struct AlphaMap
{
    u32 width{}, height{};
    std::vector<u8> alpha;
};
AlphaMap alpha_from_rgba(u32 width, u32 height, const std::vector<u8>& rgba);

struct MaskMesh
{
    std::vector<float> positions; // xyz на вершину
    std::vector<float> uvs;       // uv на вершину; пусто - сетка непрозрачная
    std::vector<u32> indices;
    const AlphaMap* alpha{};      // nullptr - непрозрачная
    u8 alpha_ref{ 200 };          // тень листвы: shadow_direct_base_aref, 200 (Blender_tree_deferred.cpp)
};

// Окно сетки дерева: все вершины окна (позиция, UV: short * 1/2048 - consts tree-шейдеров) и треугольники -
// исходные (indices == nullptr) или прокси (индексы относительно vbase).
MaskMesh tree_mask_mesh(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const u16* indices,
    u32 index_count);
// net392: то же для любой сетки; uv_short_scale - множитель short-UV (FLOAT2 - не нужен).
MaskMesh mask_mesh(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const u16* indices,
    u32 index_count, float uv_short_scale);

// Кадр маски: оси u, v поперёк направления света, начало и шаг (по вершинам сетки, на которую строится кадр;
// прокси рисуется в кадре исходника).
struct MaskFrame
{
    float axis_u[3]{}, axis_v[3]{};
    float u0{}, v0{}, texel{ 1.f };
    u32 width{}, height{};
};
// dir - куда светит солнце (единичный); resolution - пикселей по большей стороне.
MaskFrame mask_frame(const MaskMesh& m, const float dir[3], u32 resolution);

// Тень сетки: mask (width * height) - 1 там, где хоть один треугольник закрывает центр пикселя (с альфа-тестом).
void rasterize_mask(const MaskFrame& f, const MaskMesh& m, std::vector<u8>& mask);

struct MaskDiff
{
    u32 source{}, proxy{}, both{}; // пикселей в тени
    float hard{};                  // (только у исходника + только у прокси) / тень исходника
    float soft{};                  // то же по средним блоков block x block (тень размыта фильтром): сумма |s - p| / сумма s
    float coverage{};              // тень прокси / тень исходника
};
MaskDiff compare_masks(const MaskFrame& f, const std::vector<u8>& source, const std::vector<u8>& proxy, u32 block);

// Направления солнца для проверки: высота 35, 60 и 85 градусов, азимут 0, 120, 240 (ось Y - вверх).
std::vector<std::array<float, 3>> sun_directions();

// net392: прокси с ошибкой, подобранной по маске тени (net390 - стволы, net392 - части моделей). Ошибки -
// по убыванию (в координатах сетки); берётся первая, у которой мягкое расхождение по трём направлениям
// (sun_directions, кадр resolution, блок resolution / 32) не больше tolerance. false - ни одна не сошлась
// или окно испорчено (out.built различает).
struct ShadowFit
{
    ProxyResult proxy;
    float shadow_diff{}; // мягкое расхождение взятого прокси
    u32 step{};          // номер взятой ошибки
    bool built{ true };  // false - build_proxy отказал (индекс за окном)
    bool rejected{};     // все ошибки испробованы - маска не сошлась
};
bool fit_proxy_by_shadow(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const MaskMesh& source,
    const ProxyOptions& base, const float* errors, size_t error_count, float tolerance, u32 resolution, ShadowFit& out);
} // namespace xray::assets
