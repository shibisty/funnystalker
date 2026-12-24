#pragma once

// mm8 (doc/library_plan.md LW3d): мир библиотеки мувимейкера - рисование в G-буфер (pipeline/r2_lw_draw.cpp).
// Подключать после stdafx.h рендера (нужен RENDER_NAMESPACE).
namespace xray::render::RENDER_NAMESPACE
{
class CBackend;

// Подключить видеокарту к модулю мира (dg_library.cpp): буферы - dg_library_gpu.cpp. До первого lw_open.
void lw_draw_connect();
// Раз в кадр, в главном проходе G-буфера (R_dsgraph_structure::render_graph, рядом с корзинами GD3).
void lw_draw(CBackend& cmd_list);
// Перед сносом рендера: шейдер и геометрия.
void lw_draw_release();
} // namespace xray::render::RENDER_NAMESPACE
