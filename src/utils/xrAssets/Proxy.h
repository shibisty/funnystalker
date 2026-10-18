#pragma once
// net378 (B3.1, doc/assets_plan.md): прокси-геометрия видимого - упрощение meshoptimizer.
//
// Прокси - подмножество вершин исходника: новых вершин нет, результат - только индексы (u16,
// относительно начала окна, как у исходных). Упрощается по одной позиции: вершины с одинаковой
// позицией (швы UV и нормалей) свариваются, иначе шов держит сетку как граница. Ошибка -
// абсолютная, в метрах (meshopt_SimplifyErrorAbsolute).
#include "LevelSource.h"

namespace xray::assets
{
struct ProxyOptions
{
    float error{ 0.05f };  // м
    bool lock_border{};    // не двигать край сетки (нет щелей между соседними видимыми, но прокси крупнее)
};

struct ProxyResult
{
    std::vector<u16> indices; // относительно vbase окна
    float error{};            // достигнутая ошибка, м
    u32 hash{};               // FNV-1a индексов окна и позиций их вершин
};

// Окно: вершины vb[vbase .. vbase+vcount), индексы ib[ibase .. ibase+icount) (относительные).
// false - индекс за пределами окна (данные уровня испорчены).
bool build_proxy(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, const ProxyOptions& options,
    ProxyResult& out);

// net948 (FP5.1): LOD для показа - упрощение без сварки по позиции (швы UV/нормалей meshoptimizer держит сам по
// совпадающим позициям), края закреплены; индексы - относительно vbase окна, как у исходных.
// net949: lock_border = false - края тоже упрощаются (щель не больше ошибки; окно выбирается по экранной ошибке < 1 px)
bool build_lod(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w, float error,
    std::vector<u16>& out, float& out_error, bool lock_border = true);

// Хеш окна (как в ProxyResult::hash) - для пересборки по частям.
u32 window_hash(const VertexBuffer& vb, const std::vector<u16>& ib, const GeomWindow& w);
} // namespace xray::assets
