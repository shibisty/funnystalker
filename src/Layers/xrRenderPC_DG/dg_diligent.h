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
struct ID3D11DeviceChild;
struct ID3D11SamplerState;
struct D3D11_SAMPLER_DESC;
struct ID3D11Texture2D;
struct D3D11_TEXTURE2D_DESC;
struct D3D11_INPUT_ELEMENT_DESC;
struct ID3D11BlendState;
struct ID3D11RasterizerState;
struct ID3D11DepthStencilState;
struct ID3D11RenderTargetView;
struct ID3D11DepthStencilView;
struct ID3D11DeviceContext;

namespace xray::render::dg
{
// Устройство создано (CHW::CreateDevice, только глобальное): подключить Diligent. Ключ -dg_no_diligent - не подключать.
// net813: deferred[0..count) - пул отложенных контекстов движка: Diligent создаёт свои отложенные контексты и кладёт
// сюда их родные объекты (ссылка - движку); пустые места (Diligent нет, -dg_native_contexts) движок создаёт сам
void on_device_created(ID3D11Device* device, ID3D11DeviceContext* immediate, ID3D11DeviceContext** deferred,
    unsigned count);
// Устройство уничтожается (CHW::DestroyDevice, до освобождения контекстов): отпустить Diligent
void on_device_destroy();
// После Present: конец кадра Diligent (FinishFrame - очередь освобождения, кадр)
void on_frame_end();
[[nodiscard]] bool attached();
// net795: ресурсы Diligent сейчас - в лог (консоль dg_resources): итог при выходе в лог часто не успевает
void log_resources();
// net799 (A3.5.1): шейдер из байт-кода (0 VS, 1 PS, 2 GS, 3 HS, 4 DS, 5 CS) и состояние сэмплера создаёт Diligent;
// родной объект со ссылкой вызывающего (обёртка Diligent отпускается сразу). nullptr - не подключён,
// -dg_native_shaders или Diligent отказал: движок создаёт сам (dx11ResourceCreate.h)
[[nodiscard]] ID3D11DeviceChild* create_shader(int stage, const void* code, size_t size, const char* name);
[[nodiscard]] ID3D11SamplerState* create_sampler(const D3D11_SAMPLER_DESC& desc);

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
// net791 (A3.5.1): цель кадра (2D-текстуру) создаёт Diligent; nullptr - не подключён, -dg_native_textures или
// описание не по силам: движок создаёт сам (CRT::create) и оборачивает (wrap_texture)
[[nodiscard]] ID3D11Texture2D* create_texture2d(const D3D11_TEXTURE2D_DESC& desc, const char* name);
// net795: любая текстура (dx11ResourceCreate.h); nullptr - движок создаёт сам и оборачивает
[[nodiscard]] ID3D11Resource* create_texture(const TextureCreate& c, const char* name);
// net796: вид текстуры из реестра (dx11ResourceCreate.h); nullptr - движок создаёт сам
[[nodiscard]] ID3D11View* create_view(ID3D11Resource* texture, const ViewCreate& v);
// net793 (A3.5.1): текстуру из файла (DDS) создаёт Diligent; nullptr - не подключён, -dg_native_textures или
// формат не по силам: DirectXTex (dx11Texture.cpp) и обёртка
[[nodiscard]] ID3D11Resource* create_texture_immutable(const TextureInit& init, const char* name);

// net805 (A3.5.2.1): теневой кэш PSO. CBackend на каждом вызове рисования (pso_note) отдаёт набор состояний D3D11;
// промах - Diligent строит из него объект конвейера (шейдеры Diligent, входной формат, смешивание/растеризация/
// глубина, топология, форматы целей). Рисование не меняется: проверка, что каждый набор игры переводится в PSO,
// и кэш для A3.5.2.2. r_pso_shadow 1 / ключ -dg_pso_shadow
struct PsoState
{
    ID3D11DeviceChild* vs{}, *ps{}, *gs{}, *hs{}, *ds{}, *cs{};
    const D3D11_INPUT_ELEMENT_DESC* layout{};
    unsigned layout_count{};
    int topology{}; // D3D11_PRIMITIVE_TOPOLOGY
    ID3D11BlendState* blend{};
    ID3D11RasterizerState* raster{};
    ID3D11DepthStencilState* depth{};
    ID3D11RenderTargetView* const* rt{};
    unsigned rt_count{};
    ID3D11DepthStencilView* zb{};
};
[[nodiscard]] bool pso_shadow_on();
void pso_shadow_set(int mode); // 1/2 - включить (сброс счёта; 2 - net808, исходные слоты шейдеров), 0 - итог в лог
void pso_shadow_note(unsigned long long key, const PsoState& s);

// net810 (A3.5.2.2): состояние вызова - из PSO. r_pso_draw 1: после StateManager.Apply() входной формат,
// смешивание, растеризация, глубина ставятся объектами PSO Diligent (исходные слоты, net809) вместо объектов
// движка - картинка обязана не измениться; 2: только сверка описаний D3D11 (PSO против движка), без подмены.
// Шейдеры у PSO - те же родные объекты, их не трогаем. Компьютные вызовы - нет.
// net811: 3 - PSO ставит контекст Diligent (SetPipelineState после ForgetCachedState), немедленный контекст
[[nodiscard]] int pso_draw_mode();
void pso_draw_set(int mode); // 0 - выкл и итог в лог
void pso_draw_apply(unsigned long long key, const PsoState& s, ID3D11DeviceContext* ctx, unsigned stencil_ref,
    unsigned sample_mask);
} // namespace xray::render::dg
