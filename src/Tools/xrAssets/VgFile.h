#pragma once
// net1082 (VG1b): level.vg - запись, чтение и сверка запечённой сетки. Формат - Common/VgFormat.hpp.
#include "Bake.h"
#include "Core/xrCore/common/B3Format.hpp"
#include "Core/xrCore/common/VgFormat.hpp"

namespace xray::assets
{
struct LevelVg
{
    VgHeader header{};
    std::vector<VgVisual> visuals;
    std::vector<u8> vertices;
    std::vector<u32> indices;
    std::vector<B3Cluster> clusters;
    std::vector<u32> cluster_vertices;
    std::vector<u8> cluster_triangles;
    std::vector<VgClusterDag> dag; // net1083: пусто - DAG нет
};

// Добавляет запечённое окно: плотные кластеры (meshopt_buildMeshlets, 128 / 124, без DAG) и записи пулов.
// position_offset - смещение позиции в вершине. false - в сетке нет индексов или индекс за вершинами.
bool vg_add_visual(LevelVg& out, const BakedVisual& baked, u32 position_offset, const VgVisual& proto, bool dag = true);

// net1367 (C1, xrCompute): запись, собранная vg_add_visual в ПУСТОМ LevelVg (параллельно, по одной на поток), дописывается в
// общий строго по порядку: смещения пулов сдвигаются, содержимое то же, что при последовательном vg_add_visual.
// false - в local нет ровно одной записи или переполнен чанк вершин u32 (как в vg_add_visual).
bool vg_append_local(LevelVg& out, const LevelVg& local);

std::vector<u8> write_level_vg(const LevelVg& vg);
// Потоковая запись без копии всего файла в памяти (уровни по сотням МБ). false - не открылся / не записался.
bool write_level_vg_file(const LevelVg& vg, const char* path);
bool read_level_vg(Span file, LevelVg& out, std::string& error);

// Сверка: версия, пулы согласованы, индексы в пределах, треугольники кластеров дают ровно индексы записи.
// false - причина в error.
// net1084: размах номеров вершин кластера (макс - мин) - движок рисует кластер 16-битными индексами от базовой вершины.
// max_span - наибольший; over - кластеров с размахом >= 65536 (их рисовать нельзя); records_over - записей с такими
void vg_span_stats(const LevelVg& vg, u32& max_span, u64& over, u32& records_over);
bool verify_level_vg(const LevelVg& vg, std::string& error);
} // namespace xray::assets
