#pragma once
// net434: доступ проходов DG (dg_passes.cpp) к Diligent модуля (dg_diligent.cpp). Только для файлов DG с
// заголовками Diligent.
namespace Diligent
{
struct IRenderDevice;
struct IDeviceContext;
struct IShader;
struct ISampler;
struct IDeviceObject; // net824
struct ISwapChain; // net852
}
struct ID3D11DeviceChild;
struct ID3D11DeviceContext; // net813
struct ID3D12Device; // net852
struct ID3D11SamplerState;
#include <cstdint>

namespace xray::render::dg
{
class TextureRegistry;
class BufferRegistry;

[[nodiscard]] Diligent::IRenderDevice* diligent_device(); // nullptr - не подключён
[[nodiscard]] Diligent::IDeviceContext* diligent_context();
// net1112 (O2): вторая очередь (compute) и синхронизация; определены в dg_diligent.cpp
[[nodiscard]] Diligent::IDeviceContext* async_context();
bool async_gfx_to_compute();
bool async_compute_to_gfx();
bool async_compute_signal(unsigned long long* value); // net1116: сигнал в очереди compute (без ожидания графики)
bool async_gfx_wait(unsigned long long value); // net1116: графика ждёт сигнал на GPU (там, где результат нужен)
// net816: номер контекста (0 - немедленный, дальше отложенные) или -1; net848: контекст движка - сам контекст Diligent
[[nodiscard]] int diligent_context_index(Diligent::IDeviceContext* ctx);
// net851 (A3.5.4.4b): бэкенд Diligent - D3D11. Переходы состояний ресурсов на пути движка: D3D11 - не нужны (NONE),
// D3D12/Vulkan - TRANSITION (Diligent отслеживает состояния)
[[nodiscard]] bool api_d3d11();
// net851: область вывода и обрезка контекста движка (последние pso_set_viewport/scissor) - заново
void pso_raster_restore(Diligent::IDeviceContext* ctx);
// net852: родное устройство D3D12 (только бэкенд D3D12: возможности, форматы); без ссылки, иначе nullptr
[[nodiscard]] ID3D12Device* native_device12();
// net1048: отчёт DRED при потере устройства D3D12 (-dg_dred): причина, последние команды по спискам, адрес сбоя
void dred_check(const char* where);
// net852: цепочка обмена Diligent своего API (окна ImGui); со ссылкой
[[nodiscard]] Diligent::ISwapChain* new_swapchain(void* hwnd, unsigned width, unsigned height, bool fullscreen);
[[nodiscard]] TextureRegistry* texture_registry(); // nullptr - -dg_native_textures
[[nodiscard]] BufferRegistry* buffer_registry(); // net814; nullptr - -dg_native_buffers
// Отпустить объекты проходов (PSO, SRB, буферы) - перед отпусканием устройства Diligent
void passes_release();
// net1099 (GI G2): compute-шейдер из исходника (DXC / кэш, как у проходов DG); false - не собрался (причина в логе)
bool pass_create_cs(Diligent::IRenderDevice* dev, const char* name, const char* entry, const char* source, Diligent::IShader** out);
// mm19: шейдер ступени stage (SHADER_TYPE) для лучей (ray query) - всегда DXC и модель не ниже 6.5; семплеры - отдельно от
// текстур. Кэш байткода - общий. pass_gbuffer2 - раскладка G-буфера (dg::set_gbuffer2)
bool pass_create_ray_shader(Diligent::IRenderDevice* dev, unsigned stage, const char* name, const char* entry, const char* source, Diligent::IShader** out);
[[nodiscard]] bool pass_gbuffer2();

// net805 (A3.5.2.1, dg_pso.cpp): теневой кэш PSO
std::uint16_t tex_format_from_dxgi(int dxgi); // dg_textures.cpp: TEXTURE_FORMAT, 0 - не знаем
// net844: движок отпустил шейдер (rhi::release) - ссылка переходит сюда; в конце кадра PSO с ним снимаются, ссылка
// отпускается (адрес не достанется новому шейдеру, пока в кэше есть PSO с ключом на нём)
void pso_release_shader(Diligent::IShader* shader);
void pso_frame_end(); // снять шейдеры, отпущенные движком, и PSO с ними
void pso_release(); // до отпускания устройства Diligent
void pso_log(); // dg_resources
void pso_draw_init(); // net823: рисование через Diligent - с подключением устройства (net850: только так)
// net877: состояние контекста (PSO, ресурсы, их состояния, буферы) меняли мимо пути вызова рисования движка -
// повторы PSO / буферов / SRB у следующего вызова не пропускать. Зовут проходы DG, ImGui, сдача и сброс контекстов
void state_foreign();
void invalidate_state(Diligent::IDeviceContext* ctx); // net1146: InvalidateState (на Vulkan - с Flush перед ним)
} // namespace xray::render::dg
