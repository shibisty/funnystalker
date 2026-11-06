#pragma once
// net1080 (VG1b, doc/gpu_driven_plan.md 3d): запекание тесселяции в сетку. Треугольник с рельефом делится решёткой по
// своей форме (ряды от длиннейшего ребра к вершине, ряды сшиваются полосой), вершины интерполируются целиком (все
// элементы объявления), смещение - по формуле dx11/tess.h (dg_pom_tess_disp) вдоль нормали вершины, с затуханием у
// рёбер исходного треугольника (общие рёбра соседей остаются на прямой - без трещин).
#include "Displace.h"

namespace xray::assets
{
struct BakeOptions
{
    VgOptions vg;
    float fade_m{ 0.15f }; // r_pom_tess_fade: затухание смещения у рёбер исходного треугольника, м
};

struct BakeChecks
{
    u64 subdivided{};      // исходных треугольников, разбитых решёткой
    u64 copied{};          // оставленных как есть
    u64 flipped{};         // треугольников решётки с нормалью против исходной
    u64 non_finite{};      // вершин с нечисловой позицией
    double max_area_err{}; // наибольшее расхождение площади решётки и исходного треугольника (доля)
    float max_disp{};      // наибольшее смещение, м
};

struct BakedVisual
{
    u32 stride{};
    std::vector<u8> vertices;  // stride байт на вершину, объявление - как у окна исходника
    std::vector<u32> indices;
    u64 src_tris{};
    BakeChecks checks;
};

// Запекает окно видимого. false - окно за буфером или нет позиции.
bool bake_visual(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const VgSlot& slot,
    const BakeOptions& options, BakedVisual& out);
} // namespace xray::assets
