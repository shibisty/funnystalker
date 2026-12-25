#pragma once

// mm19 (doc/library_plan.md LW12b): мир библиотеки мувимейкера для лучей.
//
// Общая структура сцены (TLAS): экземпляр на расстановку, структуры сеток - lw_gpu_blas_build (dg_library_gpu.h). Описания
// экземпляров пишет вычислительный шейдер из буфера матриц, что уже лежит на видеокарте: у процессора - только список групп
// (сотни тысяч расстановок поимённо, как в BuildTLAS Diligent, - это десятки миллисекунд). Сборка - родным вызовом D3D12.
// Таблица материалов - строка на часть сетки; во что попал луч: строка InstanceID() + GeometryIndex().
// Общая часть шейдеров луча (lw_trace, lw_surface) - kLwRayCommon в dg_library_rt.cpp.
// Всё зовётся из потока рендера. Только D3D12 с ray query.
namespace Diligent
{
struct ITexture;
struct ITopLevelAS;
} // namespace Diligent

namespace xray::render::lw
{
struct RtScene;
}

namespace xray::render::dg
{
// Собрать сцену заново. Зовётся после lw_gpu_flush. bytes - видеопамять структуры сцены и таблиц. false - не вышло, сцены нет.
[[nodiscard]] bool lw_rt_scene_build(const lw::RtScene& scene, unsigned long long* bytes);
void lw_rt_scene_drop(); // сцены больше нет; буферы и конвейеры остаются
void lw_rt_release();    // всё, перед сносом устройства
[[nodiscard]] Diligent::ITopLevelAS* lw_rt_scene(); // nullptr - сцены нет

// Проверочный вид: пиксель кадра находит луч из камеры, материал - по таблице. Рисует в output вместо кадра
// (как dg::frame_view, там же в кадре). mode: 1 - цвет, 2 - нормали, 3 - глубина, 4 - расхождение с G-буфером,
// 5 - шероховатость, металл и затенение (mm21).
// Раз в несколько кадров считает на видеокарте, какая доля пикселей сошлась с G-буфером, и пишет это в лог.
struct LwRtViewInputs
{
    int mode{};
    Diligent::ITexture* color{};    // rt_Color
    Diligent::ITexture* position{}; // rt_Position
    Diligent::ITexture* normal{};   // rt_Normal (может не быть при gbuffer_opt)
    Diligent::ITexture* output{};   // rt_Generic_0
    bool gbuffer_opt{};
    float cam[3]{}, right[3]{}, up[3]{}, fwd[3]{}; // камера в мире движка
    float proj[4]{};                               // _11, _22, _31, _32 проекции (с дрожанием)
    float tmin{0.1f}, tmax{10000.f};               // ближняя и дальняя плоскости
    int anisotropy{8};                             // как у выборки G-буфера
    float mip_bias{};
    float normal_shift{}; // на сколько метров вдоль нормали сдвинута глубина G-буфера: 0 - она из буфера глубины
    float rough[2]{0.85f, 0.25f}; // mm21: шероховатость при блеске 0 и 1 (dg_pbr_rough0, dg_pbr_rough1)
    unsigned frame{};
};
bool lw_rt_view(const LwRtViewInputs& in);

// mm20 (LW12c): тень от солнца лучами. Из каждой точки G-буфера - rays лучей к диску солнца; в output (R16F с записью из
// шейдера) - доля солнца, что до точки дошла: 1 - светит целиком, 0 - закрыто. Полутень получается сама: у края тени закрыта
// часть диска. Шум меняется по пикселю и кадру, кадры сводит TAA. После прохода output - в состоянии чтения шейдером.
struct LwRtSunInputs
{
    Diligent::ITexture* position{}; // rt_Position
    Diligent::ITexture* normal{};   // rt_Normal (может не быть при gbuffer_opt)
    Diligent::ITexture* output{};
    bool gbuffer_opt{};
    float cam[3]{}, right[3]{}, up[3]{}, fwd[3]{}; // камера в мире движка
    float proj[4]{};                               // _11, _22, _31, _32 проекции (с дрожанием)
    float to_sun[3]{};                             // к солнцу, в мире движка, единичной длины
    int rays{1};
    float spread{}; // тангенс половины углового размера солнца
    bool all{true}; // тень отбрасывает всё видимое; false - только то, что отбрасывает её в игре (низкая трава - нет)
    int anisotropy{8};
    float mip_bias{};
    unsigned frame{};
};
bool lw_rt_sun(const LwRtSunInputs& in);
} // namespace xray::render::dg
