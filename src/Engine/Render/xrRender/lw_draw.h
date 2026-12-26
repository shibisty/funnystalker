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
// mm20 (LW12c): тень от солнца лучами (команда lw_rt_sun). lw_sun_rays - один проход в начале накопления света солнца
// (render_sun::flush, главный поток, G-буфер готов): sun_dir - куда светит солнце. lw_sun_ready - тень этого кадра готова:
// накопление (accum_direct_cascade) вместо каскадов один раз рисует весь экран шейдером lw_sun, карты тени остаются туману и
// прочим, кто их читает.
struct LwSunTargets
{
    Diligent::ITexture* position{}; // rt_Position
    Diligent::ITexture* normal{};   // rt_Normal, может не быть
    u32 width{}, height{};          // их размер
};
void lw_sun_rays(const LwSunTargets& targets, const Fvector3& sun_dir);
bool lw_sun_ready();
ShaderElement* lw_sun_element();
// mm22 (LW12d): кадр лучами с накоплением (команды lw_path, lw_shot).
// lw_path_step - перед небом кадра: нужен ли кадр лучами и начинается ли накопление заново (камера, мир или настройки не те,
// что были). true - начинается: нарисовать небо в lw_path_sky_target() (до кривой экрана, на весь кадр) и позвать
// lw_path_begin. width, height - размер кадра окна. lw_path_draw - после обычной сборки: досчитать, сколько положено за
// кадр, и показать накопленное вместо неё; false - кадра лучами нет.
struct LwPathWorld
{
    Diligent::ITexture* exposure{}; // t_LUM_dest: с чем нарисовано небо
    Diligent::ITexture* env{};      // dg::sky_env, может не быть
    Diligent::ITexture* clouds{};   // dg::clouds_shadow, может не быть
    float cloud_at[2]{}, cloud_size{};
};
bool lw_path_step(u32 width, u32 height);
const ref_rt& lw_path_sky_target();
void lw_path_begin(const LwPathWorld& world);
bool lw_path_draw(Diligent::ITexture* low, Diligent::ITexture* high, Diligent::ITexture* fog, Diligent::ITexture* exposure);
void lw_path_numbers(float fog[4], float fog2[2], float tint[4], float grade[4]); // r2.cpp
// Перед сносом рендера: шейдер и геометрия.
void lw_draw_release();
} // namespace xray::render::RENDER_NAMESPACE
