#pragma once
// net881 (GD1, doc/gpu_driven_plan.md): кластеры видимого - meshoptimizer (meshopt_buildMeshlets), 128 вершин /
// 124 треугольника (B3Format.hpp); вершины - окна исходника (u16 относительно vbase), треугольники - u8 тройки. Новых вершин нет.
#include "LevelSource.h"
#include "Core/xrCore/common/B3Format.hpp"

namespace xray::assets
{
struct ClusterResult
{
    std::vector<B3Cluster> clusters;  // vertex_offset / triangle_offset - внутри vertices / triangles ниже, visual - 0
    std::vector<u16> vertices;        // относительно vbase окна
    std::vector<u8> triangles;
    u32 hash{};                       // window_hash окна
};

// Индексы ib[index_offset .. +index_count) (относительно vbase окна w) - в кластеры. false - индекс за окном.
bool build_clusters(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, u32 index_offset,
    u32 index_count, ClusterResult& out);

// Окно индексов видимого для кластеров - окно source_window (у progressive - уже самое детальное окно SWI).
bool cluster_indices(const Visual& v, const GeomWindow& w, u32& index_offset, u32& index_count);
} // namespace xray::assets
