#pragma once

// mm8 (doc/library_plan.md LW3d): мир библиотеки мувимейкера - рисование в G-буфер (pipeline/r2_lw_draw.cpp).
// Подключать после stdafx.h рендера (нужен RENDER_NAMESPACE).
class CFrustum; // Core/xrCore/cdb/Frustum.h
namespace Diligent
{
struct ITexture;
}

namespace xray::render::RENDER_NAMESPACE
{
class CBackend;

// Подключить видеокарту к модулю мира (dg_library.cpp): буферы - dg_library_gpu.cpp. До первого lw_open.
void lw_draw_connect();
// mm14: шаг мира в кадре (камера рендера -> lw::frame) и геометрия под его буферы. Главный поток, до запуска задач
// каскадов солнца: CRender::Calculate, перед фазами отсечения. Второй вызов в том же кадре ничего не делает.
void lw_frame_step();
// Раз в кадр, в главном проходе G-буфера (R_dsgraph_structure::render_graph, рядом с корзинами GD3).
void lw_draw(CBackend& cmd_list);
// mm14 (LW3е): мир в карту тени каскада солнца - после списков уровня (render_sun::render), на том же списке команд.
// frustum - пирамида каскада (CFrustum), из неё берутся плоскости отбора. lw_shadow_wanted - рисовать ли каскад,
// даже когда списки уровня пусты.
bool lw_shadow_wanted();
void lw_draw_shadow(CBackend& cmd_list, const CFrustum& frustum);
// mm19 (LW12b): проверочный вид мира лучами вместо кадра (команда lw_rt_view): пишет в output перед итоговой сборкой, как
// разбор кадра r_view. false - вид не просили или сцены для лучей нет.
struct LwRayTargets
{
    Diligent::ITexture* color{};    // rt_Color
    Diligent::ITexture* position{}; // rt_Position
    Diligent::ITexture* normal{};   // rt_Normal, может не быть
    Diligent::ITexture* output{};   // rt_Generic_0
};
bool lw_draw_rays(const LwRayTargets& targets);
// Перед сносом рендера: шейдер и геометрия.
void lw_draw_release();
} // namespace xray::render::RENDER_NAMESPACE
