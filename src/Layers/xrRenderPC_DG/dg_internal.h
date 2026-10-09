#pragma once
// net434: доступ проходов DG (dg_passes.cpp) к Diligent модуля (dg_diligent.cpp). Только для файлов DG с
// заголовками Diligent.
namespace Diligent
{
struct IRenderDevice;
struct IDeviceContext;
}

namespace xray::render::dg
{
class TextureRegistry;
class BufferRegistry;

[[nodiscard]] Diligent::IRenderDevice* diligent_device(); // nullptr - не подключён
[[nodiscard]] Diligent::IDeviceContext* diligent_context();
[[nodiscard]] TextureRegistry* texture_registry(); // nullptr - -dg_native_textures
// Отпустить объекты проходов (PSO, SRB, буферы) - перед отпусканием устройства Diligent
void passes_release();
} // namespace xray::render::dg
