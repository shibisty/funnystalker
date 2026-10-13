#pragma once
// net434: доступ проходов DG (dg_passes.cpp) к Diligent модуля (dg_diligent.cpp). Только для файлов DG с
// заголовками Diligent.
namespace Diligent
{
struct IRenderDevice;
struct IDeviceContext;
struct IShader;
}
struct ID3D11DeviceChild;
struct ID3D11DeviceContext; // net813
#include <cstdint>

namespace xray::render::dg
{
class TextureRegistry;
class BufferRegistry;

[[nodiscard]] Diligent::IRenderDevice* diligent_device(); // nullptr - не подключён
[[nodiscard]] Diligent::IDeviceContext* diligent_context();
// net813: контекст Diligent за родным контекстом движка (немедленный или отложенный); nullptr - нет
[[nodiscard]] Diligent::IDeviceContext* diligent_context_for(ID3D11DeviceContext* native);
[[nodiscard]] TextureRegistry* texture_registry(); // nullptr - -dg_native_textures
// Отпустить объекты проходов (PSO, SRB, буферы) - перед отпусканием устройства Diligent
void passes_release();

// net805 (A3.5.2.1, dg_pso.cpp): теневой кэш PSO
std::uint16_t tex_format_from_dxgi(int dxgi); // dg_textures.cpp: TEXTURE_FORMAT, 0 - не знаем
// шейдер, созданный Diligent (create_shader): объект Diligent держится, пока движок держит родной
void pso_register_shader(ID3D11DeviceChild* native, Diligent::IShader* shader);
void pso_frame_end(); // снять шейдеры, отпущенные движком, и PSO с ними (часть реестра за кадр)
void pso_release(); // до отпускания устройства Diligent
void pso_log(); // dg_resources
} // namespace xray::render::dg
