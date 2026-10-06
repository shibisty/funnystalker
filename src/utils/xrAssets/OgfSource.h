#pragma once
// net392 (B3.5.1, doc/assets_plan.md): части OGF без движка - вершины (поза привязки), индексы, SWI, текстура
// и шейдер. Форматы - как у загрузчиков: SkeletonX.cpp (_Load: vertBoned1W..4W, CS-номера 1..4 и старые
// OGF_VERTEXFORMAT_FVF_*L), FVisual.cpp (FVF: позиция, нормаль, цвета, UV), FProgressive / FSkinned (SWI).
// Только стандартная библиотека.
#include "LevelSource.h"

#include <string>
#include <vector>

namespace xray::assets
{
struct OgfPart
{
    u8 type{};                // MT_* (4 skel_pm, 5 skel_st, 0 normal, 2 progressive)
    std::string texture, shader;
    VertexBuffer vb;          // данные - внутри байтов файла (файл должен жить, пока жива часть)
    std::vector<u16> indices; // OGF_INDICES целиком
    GeomWindow window;        // vb, ib - 0; vcount - все вершины; ibase / icount - полное окно SWI или все индексы
    u32 swi_count{};
    u32 lowest_tris{};        // самое грубое окно SWI (без SWI - все треугольники)
};

// Части в порядке загрузчика: сама модель (если у неё есть геометрия), затем OGF_CHILDREN по порядку, в глубину.
// skipped - частей с неизвестным форматом вершин (OGF_VERTEXFORMAT_FVF_NL и прочие). false - файл испорчен.
bool parse_ogf(Span file, std::vector<OgfPart>& parts, u32& skipped, std::string& error);

// Путь модели: нижний регистр, '\\', без .ogf ("actors\\stalker_hero\\stalker_hero_1").
std::string normalize_model_name(std::string name);
} // namespace xray::assets
