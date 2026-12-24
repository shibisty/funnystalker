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
} // namespace xray::render::dg
