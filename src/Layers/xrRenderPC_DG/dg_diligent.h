#pragma once
// net421 (B4, DG фаза 2.1, doc/render_plan.md): Diligent поверх устройства D3D11 модуля DG. Рендер DG пока целиком
// прежний (R4); Diligent подключается к тому же устройству и тому же немедленному контексту
// (IEngineFactoryD3D11::AttachToD3D11Device) - дальше обёртки ресурсов переезжают на него по одной (фаза 2.2).
// Типов Diligent здесь нет: заголовок включают общие файлы рендера (dx11HW.cpp) под XR_RENDER_DG.
#include "dg_buffers.h" // net422
#include "dg_textures.h" // net424

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Resource;

namespace xray::render::dg
{
// Устройство создано (CHW::CreateDevice, только глобальное): подключить Diligent. Ключ -dg_no_diligent - не подключать
void on_device_created(ID3D11Device* device, ID3D11DeviceContext* immediate);
// Устройство уничтожается (CHW::DestroyDevice, до освобождения контекстов): отпустить Diligent
void on_device_destroy();
// После Present: конец кадра Diligent (FinishFrame - очередь освобождения, кадр)
void on_frame_end();
[[nodiscard]] bool attached();

// net422 (фаза 2.2): буфер движка создаёт Diligent (dg_buffers.h). nullptr - Diligent не подключён, ключ
// -dg_native_buffers или не вышло: движок создаёт буфер сам (dx11BufferUtils.cpp)
[[nodiscard]] ID3D11Buffer* create_buffer(buffer_kind kind, unsigned size, bool dynamic, const void* data);
// true - буфер из Diligent, отпущен; false - чужой, движок отпускает сам
bool release_buffer(ID3D11Buffer* buffer);

// net424 (фаза 2.2 (б)): только что загруженную текстуру - в обёртку Diligent (dg_textures.h). Ничего не меняет
// для движка; ключ -dg_native_textures - не оборачивать. Снятие обёрток - сам модуль (on_frame_end)
void wrap_texture(ID3D11Resource* texture);
// net425: движок сейчас отпустит текстуру (цель в CRT::destroy) - снять обёртку сразу, не ждать прохода
void forget_texture(ID3D11Resource* texture);
} // namespace xray::render::dg
