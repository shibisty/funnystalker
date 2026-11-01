#pragma once
// net1095 (VG5): level.vg версии 2 - страницы групп DAG (формат - Common/VgFormat.hpp), запись из LevelVg и сверка.
#include "VgFile.h"

namespace xray::assets
{
struct PagedStats
{
    u32 pages{}, root_pages{}, groups{}, clusters{};
    u64 data_bytes{}, root_bytes{};
    u32 max_page_bytes{}, max_page_vertices{}, max_page_indices{};
};

// Режет запечённые записи на страницы и пишет файл версии 2 потоком (страницы - первыми, затем таблицы). vg не меняется.
// false - не открылся / не записался / страницы больше 4 ГБ / запись неполна (причина в error).
bool write_level_vg_paged_file(const LevelVg& vg, const char* path, PagedStats& stats, std::string& error);

struct LevelVgPaged
{
    VgHeader header{};
    VgInfo2 info{};
    std::vector<VgVisual> visuals;
    std::vector<VgPageCluster> clusters;
    std::vector<u32> groups; // группа -> страница её дочерних кластеров
    std::vector<VgPage> pages;
    Span page_data{}; // указывает внутрь прочитанного файла (копии нет)
};

bool read_level_vg_paged(Span file, LevelVgPaged& out, std::string& error);
// Версия файла по заголовку: 0 - не level.vg, 1 или 2.
u32 level_vg_version(Span file);
// Сверка: таблицы согласованы, индексы страниц в пределах, digest кластеров по содержимому вершин, DAG монотонен,
// дочерние кластеры кластера лежат на странице его группы, корни - в корневых страницах, число листовых треугольников.
bool verify_level_vg_paged(const LevelVgPaged& vg, std::string& error);
} // namespace xray::assets
