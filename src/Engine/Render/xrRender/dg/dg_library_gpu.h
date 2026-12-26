#pragma once

// mm8 (doc/library_plan.md LW3d): буферы мира библиотеки мувимейкера на видеокарте (Diligent).
//
// Три буфера потока данных (xrCore/common/LibraryOwner.hpp): 0 - вершины (MeshVertex, 24 байта), 1 - индексы (u32),
// 2 - матрицы расстановок (12 float; структурный буфер, вершинный шейдер lw_static читает его из t8).
// Буфер растёт созданием нового и копированием прежнего на видеокарте; записи - UpdateBuffer немедленного контекста.
// Всё зовётся из потока рендера (lw::frame и команды консоли lw_*). На D3D11 буферов нет: путь рисования мира -
// D3D12 / Vulkan (индексы 32 бита, см. dg::pso_index32).
namespace Diligent
{
struct IBuffer;
struct IBufferView;
struct ITextureView;
} // namespace Diligent

namespace xray::render::dg
{
bool lw_gpu_resize(int pool, unsigned units);
void lw_gpu_write(int pool, unsigned at, const void* data, unsigned count);
// Раз в кадр после записей: буферы - в состояние чтения (вершины, индексы, ресурс шейдера) немедленным контекстом;
// вызовы мира могут записываться в отложенный список, а он переходов не делает.
void lw_gpu_flush();
void lw_gpu_release();
[[nodiscard]] Diligent::IBuffer* lw_gpu_vertices(); // nullptr - буфера нет
[[nodiscard]] Diligent::IBuffer* lw_gpu_indices();
[[nodiscard]] Diligent::IBufferView* lw_gpu_instances();
// Меняется, когда объект буфера заменён (рост, закрытие мира): геометрию движка (ref_geom) надо собрать заново.
[[nodiscard]] unsigned lw_gpu_generation();

// mm16 (LW12a): трассировка лучей. Буферы вершин и индексов заводятся годными как вход структур ускорения, когда
// трассировка у устройства включена. lw_gpu_rt_caps - что оно умеет: бит 1 - трассировка включена, 2 - лучи из любого
// шейдера (ray query), 4 - свои шейдеры лучей; limits (три числа, можно nullptr) - сколько экземпляров берёт общая
// структура, сколько треугольников и частей - структура сетки.
// lw_gpu_blas_build - структура ускорения сетки из буферов мира: вершины v0..v0+nv, parts - count троек (первый
// индекс в буфере индексов, индексов, вид: 1 - непрозрачная часть, 2 - стекло и наклейки (о каждом треугольнике луч
// спрашивают ровно раз), 0 - прочее). 1 - построена (bytes - два числа: сколько байт занимает
// структура и сколько видеокарта держит под неё - D3D12 отдаёт память отдельного ресурса страницами по 64 КБ; 0 -
// устройство не говорит), 0 - не построена и не будет, -1 - в этом шаге рабочей памяти построения не хватило:
// повторить после lw_gpu_flush. Построенная структура от буферов больше не зависит (их рост её не трогает).
[[nodiscard]] unsigned lw_gpu_rt_caps(unsigned* limits);
[[nodiscard]] int lw_gpu_blas_build(unsigned long long id, unsigned v0, unsigned nv, const unsigned* parts, unsigned count, unsigned long long* bytes);
void lw_gpu_blas_drop(unsigned long long id);
// mm19: адрес структуры сетки в видеопамяти (D3D12); 0 - структуры нет. Лучи читают вершины и индексы как буферы шейдера -
// они заводятся годными для этого вместе с трассировкой
[[nodiscard]] unsigned long long lw_gpu_blas_address(unsigned long long id);
// Состояния буферов мира меняли мимо этого файла (проход лучей): lw_gpu_flush следующего шага вернёт их
void lw_gpu_touch();
[[nodiscard]] int lw_gpu_texture_arrays(); // сколько массивов текстур заведено

// mm9 (LW3e): текстуры - массивы слоёв одного формата (1 - BC1, 3 - BC3, 7 - BC7) и размера с полной цепочкой уровней.
// Массив заводится целиком; уровень слоя пишется блоками (UpdateTexture немедленного контекста).
bool lw_gpu_tex_array(int array, int format, unsigned width, unsigned height, unsigned mips, unsigned layers);
void lw_gpu_tex_write(int array, unsigned layer, unsigned mip, unsigned width, unsigned height, const void* data, unsigned bytes);
void lw_gpu_tex_drop(int array);                      // mm24: массива больше нет
[[nodiscard]] unsigned long long lw_gpu_memory();     // mm24: своя память видеокарты, байт; 0 - неизвестно
// Вид массива пиксельному шейдеру (Texture2DArray). Нет такого массива - заглушка 4 x 4 (real = false); nullptr -
// нет и заглушки (буферы мира ещё не заведены).
[[nodiscard]] Diligent::ITextureView* lw_gpu_texture(int array, bool& real);
} // namespace xray::render::dg
