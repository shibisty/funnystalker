#pragma once

// mm19 (doc/library_plan.md LW12b): мир библиотеки мувимейкера для лучей.
//
// Общая структура сцены (TLAS): экземпляр на расстановку, структуры сеток - lw_gpu_blas_build (dg_library_gpu.h). Описания
// экземпляров пишет вычислительный шейдер из буфера матриц, что уже лежит на видеокарте: у процессора - только список групп
// (сотни тысяч расстановок поимённо, как в BuildTLAS Diligent, - это десятки миллисекунд). Сборка - родным вызовом D3D12.
// Таблица материалов - строка на часть сетки; во что попал луч: строка InstanceID() + GeometryIndex().
// Общая часть шейдеров луча (lw_trace, lw_surface) - kLwRayCommon в dg_library_rt.cpp.
// Всё зовётся из потока рендера. Только D3D12 с ray query.
#include <vector>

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

// mm22 (LW12d): кадр лучами с накоплением. Путь выходит из камеры через случайную точку пикселя, на каждой поверхности собирает
// свет солнца и ламп (с тенью) и уходит дальше - отражается или проходит лист насквозь; ушёл из мира - взял свет неба.
// Среднее по путям и есть кадр: тени мягкие, свет от стен и земли, края сглажены - сами собой, лишь бы путей хватило.
//
// Порядок: lw_rt_path_begin - начать накопление заново (сменилась камера, мир, настройки): запоминает всё, чем кадр освещён, -
// небо, облака, экспозицию, - чтобы картинка не плыла, пока копится; lw_rt_path_trace - сделать за кадр столько рядов, сколько
// помещается в budget_ms; lw_rt_path_show - показать накопленное; lw_rt_path_read - забрать пиксели.
struct LwRtPathInputs
{
    unsigned width{}, height{}; // размер накопления; scale x scale его точек на пиксель окна
    unsigned scale{1};
    Diligent::ITexture* sky{};      // небо кадра до кривой экрана (RGBA16F); живёт у вызвавшего до следующего begin
    Diligent::ITexture* exposure{}; // 1x1: с чем небо нарисовано
    Diligent::ITexture* env{};      // куб неба (dg::sky_env); может не быть
    Diligent::ITexture* clouds{};   // тень облаков (dg::clouds_shadow); может не быть
    float cam[3]{}, right[3]{}, up[3]{}, fwd[3]{}; // камера в мире движка
    float proj[4]{};                               // _11, _22, _31, _32; дрожание не берётся
    float tmin{0.1f};
    float to_sun[3]{};     // к солнцу, единичной длины
    float sun[3]{};        // его цвет в числах движка
    float spread{};        // тангенс половины углового размера
    float dome[3]{};       // куб неба -> видимое небо в числах движка
    float sun_power{1.f}, sky_power{1.f}, lamp_power{0.f};
    float tint[4]{1.f, 1.f, 1.f, 1.f}, grade[4]{1.f, 0.f, 0.f, 0.f}; // dg_skylight, dg_skylight2
    float cloud_at[2]{}, cloud_size{};                               // карта тени облаков: центр (x, z) и сторона, м; 0 - нет
    float fog[4]{}, fog2[2]{}, fog_far[2]{}, haze[4]{};              // туман сборки кадра: dg_fog, dg_fog2, fog_params (w, x), цвет и доля неба
    float tone[2]{1.f, 1.f};                                         // dg_tonemap
    int bounces{6};
    float limit{8.f}; // предел одного отражённого вклада, в долях самого яркого источника
    bool sharp{true}; // вырез листьев - по самой подробной текстуре (LW16)
    int anisotropy{8};
    float spot{0.5f}; // во сколько раз пятно пикселя меньше настоящего: кадр копится, и текстуры можно брать резче
};
[[nodiscard]] bool lw_rt_path_begin(const LwRtPathInputs& in);
// fog - объёмный туман этого кадра (может не быть). samples - сколько путей на пиксель нужно всего. -> сколько их уже во всех пикселях
unsigned lw_rt_path_trace(Diligent::ITexture* fog, float budget_ms, unsigned samples);
// rt_Generic_0 и rt_Generic_1; exposure - нынешняя экспозиция кадра (t_LUM_dest)
bool lw_rt_path_show(Diligent::ITexture* low, Diligent::ITexture* high, Diligent::ITexture* exposure);
struct LwRtPathImage
{
    unsigned width{}, height{};
    std::vector<unsigned short> half; // RGBA половинной точности, строка за строкой
};
// linear: true - линейный свет с экспозицией (EXR), false - то, что видно на экране, 0..1. Ждёт видеокарту.
bool lw_rt_path_read(bool linear, Diligent::ITexture* exposure, LwRtPathImage& out);
struct LwRtPathState
{
    unsigned samples{}, width{}, height{}; // путей на пиксель сделано
    double seconds{};                      // с начала накопления
    double gpu_ms{};                       // видеокарты на один путь во всех пикселях
    unsigned lamps{};
};
[[nodiscard]] LwRtPathState lw_rt_path_state();
void lw_rt_path_drop();                      // накопление больше не нужно - отпустить память
[[nodiscard]] unsigned lw_rt_scene_version(); // растёт с каждой сборкой сцены
} // namespace xray::render::dg
