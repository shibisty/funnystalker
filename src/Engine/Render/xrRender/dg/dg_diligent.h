#pragma once
// net421 (B4, DG фаза 2.1, doc/render_plan.md): Diligent поверх устройства D3D11 модуля DG. Рендер DG пока целиком
// прежний (R4); Diligent подключается к тому же устройству и тому же немедленному контексту
// (IEngineFactoryD3D11::AttachToD3D11Device) - дальше обёртки ресурсов переезжают на него по одной (фаза 2.2).
// Типов Diligent здесь нет: заголовок включают общие файлы рендера (dx11HW.cpp) под XR_RENDER_DG.
#include "dg_buffers.h" // net422
#include "dg_textures.h" // net424
#include <functional> // net861
#include <string> // net856
#include <utility>
#include <vector>

struct ID3D11Device;
struct ID3D10Blob; // net862: ID3DBlob (d3dcommon.h)
namespace Diligent
{
struct IQuery; // net842
struct ISampler; // net843
struct IShader; // net844
struct IBuffer; // net845
struct ITexture; // net847
struct ITextureView;
struct IBufferView;
struct IDeviceContext; // net848
struct IRenderDevice; // net849
struct IPipelineResourceSignature; // net888
struct IShaderResourceBinding;
} // namespace Diligent
namespace xray::render::rhi
{
struct ShaderReflection; // net856
struct SamplerDesc; // net857
struct Texture2DDesc; // net858
struct Box;
struct InputElementDesc; // net860
} // namespace xray::render::rhi
struct ImDrawData; // net830
struct ID3D11View; // net835
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;
struct ID3D11SamplerState;
struct ID3D11Buffer;
struct ID3D11Resource;
struct ID3D11DeviceChild;
struct ID3D11SamplerState;
struct ID3D11Texture2D;
struct ID3D11BlendState;
struct ID3D11RasterizerState;
struct ID3D11DepthStencilState;
struct ID3D11RenderTargetView;
struct ID3D11DepthStencilView;
struct ID3D11DeviceContext;
struct ID3D11UnorderedAccessView; // net824

namespace xray::render::dg
{
// net848 (A3.5.4.3f): устройство и контексты создаёт Diligent (фабрика бэкенда -r_api) на адаптере движка. Движку -
// родное устройство D3D11 (со ссылкой: пока проверки возможностей, DirectXTex) и контексты Diligent со ссылками движка:
// contexts[0..deferred) - отложенные, contexts[deferred] - немедленный (CHW::IMM_CTX_ID). false - устройства нет
// (модуль DG без Diligent не работает; подключения к устройству движка - on_device_created / -dg_native_device - нет)
// net849: устройство движка - сам IRenderDevice (со ссылкой движка). net861 (G.3 e): адаптер выбирает бэкенд (первый
// аппаратный в списке Diligent - тот же порядок, что у DXGI EnumAdapters1); у движка объектов DXGI нет
// net1110 (O2): immediate-контекст отдельной очереди compute (-dg_async, D3D12); nullptr - нет, асинхронные проходы идут в основной очереди
[[nodiscard]] Diligent::IDeviceContext* async_context();
// net1112 (O2): синхронизация очередей через IFence (по одному на направление, значения растут). Обе - ставят сигнал в
// очереди-источнике (с Flush) и ожидание в очереди-приёмнике на GPU, поток не блокируют. false - второй очереди нет
bool async_gfx_to_compute(); // команды compute после этого вызова видят всё, что графика записала до него
bool async_compute_to_gfx(); // команды графики после этого вызова видят всё, что compute записала до него
[[nodiscard]] bool create_device(bool debug, Diligent::IRenderDevice** device, Diligent::IDeviceContext** contexts,
    unsigned deferred);
// net861: сведения об адаптере устройства (для журнала и CHWCaps); false - устройства нет
struct AdapterInfo
{
    unsigned vendor{};
    unsigned device{};
    char name[128]{};
    unsigned long long local_memory{}; // байты (выделенная видеопамять)
};
[[nodiscard]] bool adapter_info(AdapterInfo& info);
// net861: проверка оборудования (r2_test_hw, CHW не глобальный) - уровень функций родного устройства бэкенда
// (D3D_FEATURE_LEVEL), 0 - устройства нет
[[nodiscard]] unsigned probe_feature_level();
// net862 (G.3 e): профайлер GPU (Tracy D3D11 на родном немедленном контексте; D3D12/Vulkan - пока нет) - бэкенд.
// Зона - DG_GPU_ZONE(имя_переменной, "имя") (место - tracy::SourceLocationData вызывающего)
void gpu_profiler_create();
void gpu_profiler_destroy();
void gpu_profiler_collect();
[[nodiscard]] void* gpu_zone_begin(const void* srcloc);
void gpu_zone_end(void* zone);
class GpuZone
{
    void* m_zone;

public:
    explicit GpuZone(const void* srcloc) : m_zone(gpu_zone_begin(srcloc)) {}
    ~GpuZone() { gpu_zone_end(m_zone); }
    GpuZone(const GpuZone&) = delete;
    GpuZone& operator=(const GpuZone&) = delete;
};
// net862: число GPU (SLI/CrossFire: NVAPI, AMD AGS) - бэкенд; 0 - не определено
[[nodiscard]] unsigned gpu_count();
// net862: отражение байт-кода DXBC через D3DReflect (только сверка -dg_refl_check); false - не вышло
bool reflect_bytecode_d3d(const void* code, size_t size, rhi::ShaderReflection& out);
// net862: дизассемблер fxc (D3DDisassemble) - текст
bool disassemble(const void* code, size_t size, std::string& out);
// net862: блоб с копией данных (ID3DBlob d3dcommon.h; создаёт бэкенд - D3DCreateBlob), со ссылкой вызывающего
[[nodiscard]] ID3D10Blob* make_blob(const void* data, size_t size);
// net861: отчёт слоя отладки о живых объектах устройства (D3D11 ReportLiveDeviceObjects) - в журнал; без слоя - строка
void report_live_objects(const char* when, Diligent::IRenderDevice* device);
// net849 (A3.5.4.4a): возможности устройства для движка (CHW). feature_level - D3D_FEATURE_LEVEL (на D3D12/Vulkan -
// 11_0); двойная точность и SAD4 - на D3D11 родными проверками внутри бэкенда
struct DeviceCaps
{
    unsigned feature_level{};
    bool compute{};
    bool doubles{};
    bool sad4{};
    bool ext_doubles{};
};
[[nodiscard]] bool device_caps(DeviceCaps& caps);
// net849: родное устройство D3D11 - только бэкенд D3D11 (Tracy, отчёт слоя отладки); без ссылки, иначе nullptr
[[nodiscard]] ID3D11Device* native_device(Diligent::IRenderDevice* device = nullptr); // nullptr - устройство слоя
// net849: поддержка формата (биты D3D11_FORMAT_SUPPORT_*) окончательно: сведения Diligent, что они не покрывают
// (DISPLAY и т.п.) - родная проверка бэкенда D3D11
[[nodiscard]] bool format_supported(int dxgi_format, unsigned d3d11_bits);
// net848: родной контекст D3D11 за контекстом Diligent - только бэкенд D3D11 (Tracy, DirectXTex CaptureTexture);
// без ссылки; на D3D12/Vulkan - nullptr
[[nodiscard]] ID3D11DeviceContext* native_context(Diligent::IDeviceContext* ctx);
// net836 (A3.5.3.5f): поддержка формата (D3D11_FORMAT_SUPPORT_*) - по сведениям Diligent о формате; -1 - бит не
// переводится (DISPLAY и т.п.) или Diligent нет: движок спрашивает D3D11
// net838: только 1 (подтверждено) или -1 (спросить D3D11) - отказ Diligent не окончателен (typeless-глубина)
[[nodiscard]] int format_support(int dxgi_format, unsigned d3d11_bits);
// net836: Map/Unmap текстуры (подресурс 0) контекстом Diligent (r_pso_draw 7, текстура в реестре): запись с DISCARD
// (видео) или чтение (снимок экрана). nullptr - не вышло, движок делает родной Map
[[nodiscard]] void* map_texture(Diligent::IDeviceContext* ctx, Diligent::ITexture* texture, bool read, unsigned& row_pitch);
void unmap_texture(Diligent::IDeviceContext* ctx, Diligent::ITexture* texture);
// net928: чтение без WaitForIdle - вызывающий уже знает (забор), что GPU копию закончил
[[nodiscard]] void* map_texture_ready(Diligent::IDeviceContext* ctx, Diligent::ITexture* texture, unsigned& row_pitch);
// net835 (A3.5.3.5d/e): описания ресурсов движка - из реестров Diligent (снято при регистрации), не GetDesc родного
// объекта. false / 0 - объект не в реестре (движок спрашивает сам)
[[nodiscard]] bool texture_info(Diligent::ITexture* texture, NativeTexInfo& out); // net847: по описанию Diligent
[[nodiscard]] bool view_info(Diligent::ITextureView* view, NativeViewInfo& out);
[[nodiscard]] unsigned buffer_bytes(Diligent::IBuffer* buffer); // net845: rhi::Buffer
// net832 (A3.5.3.5b): вид описания состояния движка. net850: реестр описаний снят - описание в самом объекте
// (rhi::StateObject, net843)
enum class state_kind : unsigned char
{
    blend,
    raster,
    depth,
    sampler,
};
// net831 (A3.5.3.5): забор (IFence) для точек синхронизации кадра. fence_create: nullptr - Diligent нет
// (net842: -dg_native_queries снят). fence_signal - следующее значение в очередь немедленного контекста;
// fence_wait - ждать значения (false - время вышло)
[[nodiscard]] void* fence_create();
unsigned long long fence_signal(void* fence);
[[nodiscard]] bool fence_wait(void* fence, unsigned long long value, unsigned sleep_ms, unsigned long long timeout_ms);
void fence_release(void* fence);
// net926: значение забора уже пройдено GPU (без ожидания)
[[nodiscard]] bool fence_done(void* fence, unsigned long long value);
// net831: область вывода и обрезка - контекстом Diligent (r_pso_draw 7); false - родной вызов
[[nodiscard]] bool pso_set_viewport(Diligent::IDeviceContext* ctx, float x, float y, float w, float h, float zmin, float zmax);
[[nodiscard]] bool pso_set_scissor(Diligent::IDeviceContext* ctx, int l, int t, int r, int b);
// net830 (A3.5.3.4): ImGui через Diligent (dg_imgui.cpp) - бэкенд рендера ImGui на объектах и контексте Diligent,
// окна вне главного - цепочки обмена Diligent. imgui_init: false - Diligent нет / -dg_native_imgui (imgui_impl_dx11)
[[nodiscard]] bool imgui_init();
[[nodiscard]] bool imgui_on();
void imgui_shutdown();
void imgui_new_frame();
void imgui_render(ImDrawData* data);
// net1144: цель интерфейса (ImGui/RmlUi) - явно, без глубины: на Vulkan PSO и привязанные цели сверяются, а цели движка
// ставятся лениво (ApplyRTandZB перед вызовом движка) - к рисованию интерфейса в контексте могло не быть ни одной.
// rt - вид движка (rhi::RTV) или nullptr - задний буфер движка
void ui_bind_target(Diligent::ITextureView* rt);
void imgui_invalidate(); // сброс устройства: объекты пересоздаются в imgui_new_frame

// net965 (U2, doc/ui_plan.md): новый интерфейс (RmlUi) через Diligent (dg_rml.cpp). Ручки - u64, 0 - нет.
// Вершина - 20 байт (как Rml::Vertex: float2 позиция, RGBA8 с умноженной альфой, float2 uv).
[[nodiscard]] bool rml_init(); // объекты создаются при первом вызове; false - Diligent нет
void rml_shutdown(); // снос устройства: все сетки и текстуры
u64 rml_geometry(const void* vertices, u32 vertex_count, const int* indices, u32 index_count);
void rml_release_geometry(u64 geometry);
u64 rml_texture_rgba(const u8* rgba_premultiplied, int width, int height);
u64 rml_texture_view(void* diligent_view, bool premultiplied); // чужой вид (текстура движка), не владеем
void rml_release_texture(u64 texture);
void rml_begin(int width, int height);
void rml_transform(const float* column_major_4x4);
void rml_scissor(bool enable, int x, int y, int width, int height);
void rml_draw(u64 geometry, float translate_x, float translate_y, u64 texture);
void rml_end();
// net829 (A3.5.3.3) / net842 (A3.5.4.3): запросы движка - объекты Diligent (rhi::Query = IQuery): окклюзия и метки
// времени. create_query - запрос со ссылкой движка (nullptr - тип не по силам: событие/DISJOINT - их нет в модуле DG).
// query_begin/end: false - нет контекста. query_get: -1 нет запроса, 0 не готов, 1 готов (u64/u32; у метки времени -
// частота, 0 - непрерывность нарушена). release_query - отпустить ссылку движка (вместо _RELEASE)
[[nodiscard]] Diligent::IQuery* create_query(int type); // rhi::QueryType
[[nodiscard]] bool query_begin(Diligent::IQuery* q);
[[nodiscard]] bool query_end(Diligent::IQuery* q);
[[nodiscard]] int query_get(Diligent::IQuery* q, void* data, unsigned size, unsigned long long* frequency = nullptr);
void release_query(Diligent::IQuery* q);
// net828 (A3.5.3.3): запись в буфер движка через контекст Diligent (MapBuffer). buffer_handle - объект Diligent
// буфера из реестра (запомнить при создании; nullptr - буфер не Diligent). map_buffer: nullptr - не вышло / не режим 7,
// движок делает родной Map; иначе - unmap_buffer тем же контекстом
[[nodiscard]] void* buffer_handle(Diligent::IBuffer* buffer); // net845: сам буфер
[[nodiscard]] void* map_buffer(Diligent::IDeviceContext* ctx, void* handle, bool discard);
void unmap_buffer(Diligent::IDeviceContext* ctx, void* handle);
// net852 (A3.5.4.4c): потоки движка (динамические вершины/индексы, запись кольцом NO_OVERWRITE). Участок
// [offset, offset+size): D3D11 - MapBuffer (указатель на участок); D3D12/Vulkan - буфер DEFAULT (динамическая память
// Diligent там - своя у контекста и кадра, а движок пишет в немедленном и рисует и в отложенных, кольцо живёт между
// кадрами): запись в память слоя, unmap_stream - UpdateBuffer участка немедленным контекстом
[[nodiscard]] void* map_stream(Diligent::IDeviceContext* ctx, void* handle, unsigned offset, unsigned size, bool discard);
void unmap_stream(Diligent::IDeviceContext* ctx, void* handle, unsigned offset, unsigned size);
// net1022: поток уничтожается (сброс устройства пересоздаёт потоки) - убрать из списка потоков и памяти записи слоя
void stream_forget(void* handle);
// net856 (G.3 b): отражение шейдера Diligent (ресурсы, буферы констант) -> rhi::ShaderReflection; false - нет отражения
bool reflect_shader(Diligent::IShader* shader, rhi::ShaderReflection& out);
// net856 (G.3 c): проба компиляции исходника HLSL через DXC (SM 6.0, D3D12) - совместимость шейдеров движка с DXC
// (путь Vulkan/WebGPU: DXC -> SPIR-V). Результат не используется; false - не собралось (errors - вывод компилятора)
using IncludeReader = bool (*)(const char* name, std::vector<char>& out, void* user);
bool dxc_probe(const char* source, size_t size, const char* entry, const char* profile,
    const std::vector<std::pair<std::string, std::string>>& macros, IncludeReader reader, void* user, std::string& errors);
// net859: то же с байт-кодом (bytecode != nullptr); dxc_mode - шейдеры движка через DXC (-dg_dxc, D3D12)
bool compile_dxc(const char* source, size_t size, const char* entry, const char* profile,
    const std::vector<std::pair<std::string, std::string>>& macros, IncludeReader reader, void* user,
    std::vector<unsigned char>* bytecode, std::string& errors);
// net864: на D3D12 - по умолчанию (-dg_fxc / -dg_dxc_check / нет dxcompiler.dll - fxc)
[[nodiscard]] bool dxc_mode();
// net864 (H.2): наибольшая модель шейдеров устройства D3D12 (0x66 = 6.6); 0 - не D3D12
[[nodiscard]] unsigned shader_model_max();
// net867 (H.3 шаг 4): ступень шейдеров D3D12 - модель для DXC (6.6 при устройстве 6.6+, иначе 6.0; -dg_sm 6x - явно)
// и возможности устройства; sm == 0 - не D3D12. Макросы DG_SM (hex, "66"), DG_WAVE, DG_FP16, DG_INT64, DG_BINDLESS
struct ShaderTier
{
    unsigned sm{};
    bool wave{};
    bool fp16{}; // родные 16 бит есть у устройства (-enable-16bit-types не включён: half движка - 32 бита)
    bool int64{};
    bool bindless{}; // ResourceBindingTier 3 и SM 6.6 (ResourceDescriptorHeap)
};
[[nodiscard]] const ShaderTier& shader_tier();
[[nodiscard]] const std::vector<std::pair<std::string, std::string>>& shader_tier_macros();
// net862: fxc (D3DCompile) - бэкенд; flags - D3DCOMPILE_*; при X3523 - повтор с ENABLE_BACKWARDS_COMPATIBILITY
// (dx9compatibility = true). reader - include, как у compile_dxc
bool compile_fxc(const char* source, size_t size, const char* entry, const char* profile,
    const std::vector<std::pair<std::string, std::string>>& macros, IncludeReader reader, void* user, unsigned flags,
    std::vector<unsigned char>* bytecode, std::string& errors, bool& dx9compatibility);
// net855: можно ли писать команды отложенными контекстами параллельно (D3D11 - да; D3D12/Vulkan - net865: да, кроме -dg_st)
[[nodiscard]] bool mt_record_allowed();
// net827 (A3.5.3.2): цепочку обмена создаёт Diligent (flip, 2 буфера, ожидание кадра - внутри Present). net861 (G.3 e):
// родной цепочки у движка нет - режим, размер, показ, гамма - здесь. false - не вышло
[[nodiscard]] bool create_swapchain(void* hwnd, unsigned width, unsigned height, bool windowed);
[[nodiscard]] bool swapchain_by_diligent();
struct SwapchainInfo
{
    unsigned width{};
    unsigned height{};
    int format{}; // DXGI_FORMAT заднего буфера
    bool windowed{true};
};
[[nodiscard]] bool swapchain_info(SwapchainInfo& info);
// исход показа кадра (net861: вместо HRESULT DXGI)
enum class PresentResult
{
    ok,
    occluded, // окно закрыто - не рисовать до видимости
    device_reset,
    device_removed,
    failed
};
// показ кадра цепочкой Diligent (D3D11 - результат родного Present, патч Diligent GetLastPresentResult)
PresentResult present(unsigned sync);
// проверка без показа (DXGI_PRESENT_TEST) - после occluded/device_removed
PresentResult present_test();
// полноэкранный режим цепочки (активация/деактивация окна)
void set_fullscreen(bool fullscreen);
// сброс движка: режим и размер (SetFullscreenState + ResizeTarget), затем буферы (resize_swapchain)
void swapchain_mode(bool windowed, unsigned width, unsigned height);
// отпустить виды целей в контекстах Diligent и ResizeBuffers (Diligent Resize)
void resize_swapchain(unsigned width, unsigned height);
// net861: гамма выхода (только полноэкранный режим, иначе false - движок ставит гамму окна через SDL). curve(x, rgb):
// x - положение точки 0..1, rgb - значения 0..1 (бэкенд переводит в диапазон выхода)
[[nodiscard]] bool set_output_gamma(const std::function<void(float, float*)>& curve);
// net841: задний буфер цепочки Diligent (индекс 0) - со ссылкой вызывающего, в реестре; nullptr - движок сам (GetBuffer)
[[nodiscard]] Diligent::ITexture* back_buffer(unsigned index); // net847: ITexture цепочки
// ссылки контекстов Diligent на виды целей (задний буфер) - до ResizeBuffers / сброса
void release_bound_targets();
// net826: -r_api; net864: по умолчанию d3d12, d3d11 - наследие и откат (после create_device - бэкенд устройства)
[[nodiscard]] const char* render_api();
// Устройство уничтожается (CHW::DestroyDevice, до освобождения контекстов): отпустить Diligent
void on_device_destroy();
// После Present: конец кадра Diligent (FinishFrame - очередь освобождения, кадр)
void on_frame_end();
[[nodiscard]] bool attached();
// net795: ресурсы Diligent сейчас - в лог (консоль dg_resources): итог при выходе в лог часто не успевает
void log_resources();
// net799 (A3.5.1): шейдер из байт-кода (0 VS, 1 PS, 2 GS, 3 HS, 4 DS, 5 CS) и состояние сэмплера создаёт Diligent;
// родной объект со ссылкой вызывающего (обёртка Diligent отпускается сразу). nullptr - не подключён,
// Diligent отказал (net844: родного пути нет, -dg_native_shaders снят)
// net844 (A3.5.4.3): сам IShader Diligent со ссылкой вызывающего (rhi::*Shader); nullptr - не вышло
[[nodiscard]] Diligent::IShader* create_shader(int stage, const void* code, size_t size, const char* name);
// net843 (A3.5.4.3): сэмплер - сам ISampler Diligent со ссылкой вызывающего (rhi::SamplerState); nullptr - не вышло
[[nodiscard]] Diligent::ISampler* create_sampler(const rhi::SamplerDesc& desc); // net857

// net422 / net845 (A3.5.4.3): буфер движка - сам IBuffer Diligent со ссылкой вызывающего (rhi::Buffer); nullptr - не
// вышло. release_buffer - снять учёт и отпустить ссылку (rhi::release)
[[nodiscard]] Diligent::IBuffer* create_buffer(buffer_kind kind, unsigned size, bool dynamic, const void* data,
    const char* name = nullptr); // net854: имя (cbuffer шейдера) - для учёта живых при конце устройства
void release_buffer(Diligent::IBuffer* buffer);

// net424 (фаза 2.2 (б)): только что загруженную текстуру - в обёртку Diligent (dg_textures.h). Ничего не меняет
// для движка; ключ -dg_native_textures - не оборачивать. Снятие обёрток - сам модуль (on_frame_end)
// net847: родных текстур в модуле DG нет - обёртывать нечего (wrap_texture снят); forget_texture - ничего не делает
void forget_texture(Diligent::ITexture* texture);
// net791 (A3.5.1): цель кадра (2D-текстуру) создаёт Diligent; nullptr - не подключён, -dg_native_textures или
// описание не по силам: движок создаёт сам (CRT::create) и оборачивает (wrap_texture)
[[nodiscard]] Diligent::ITexture* create_texture2d(const rhi::Texture2DDesc& desc, const char* name); // net858
// net795: любая текстура (dx11ResourceCreate.h); nullptr - движок создаёт сам и оборачивает
[[nodiscard]] Diligent::ITexture* create_texture(const TextureCreate& c, const char* name); // net847
// net796: вид текстуры из реестра (dx11ResourceCreate.h); nullptr - движок создаёт сам
[[nodiscard]] Diligent::ITextureView* create_view(Diligent::ITexture* texture, const ViewCreate& v); // net847
// net839 (A3.5.4.0): вид создан родным D3D11, потому что его описание не переводится (буфер, только чтение
// глубины и т.п.) - счётчик и первые случаи в лог ("dg census")
void note_view_unmapped(Diligent::ITexture* resource, int kind, int d3d_view_dimension, int dxgi_format);
// net793 (A3.5.1): текстуру из файла (DDS) создаёт Diligent; nullptr - не подключён, -dg_native_textures или
// формат не по силам: DirectXTex (dx11Texture.cpp) и обёртка
[[nodiscard]] Diligent::ITexture* create_texture_immutable(const TextureInit& init, const char* name); // net847

// net820 (A3.5.2.5): таблица привязок контекста движка - что движок поставил (SRV, буферы констант, сэмплеры) по
// стадиям VS, PS, GS, HS, DS, CS и регистрам, со своими ссылками. Ведёт её движок рядом с каждым родным XSSet*
// (dx11BindTable.h); SRB берёт ресурсы отсюда, а не чтением из контекста
struct BindTable
{
    static constexpr unsigned stages = 6, srvs = 128, cbs = 14, samplers = 16;
    Diligent::ITextureView* srv[stages][srvs]{}; // net847
    Diligent::IBufferView* bsrv[stages][srvs]{}; // net847: виды буферов проходов (трава GPU t8/t9)
    Diligent::IBuffer* cb[stages][cbs]{}; // net845
    Diligent::ISampler* smp[stages][samplers]{}; // net843: объекты Diligent
    // net821: верхняя граница занятых регистров
    unsigned hw_srv[stages]{}, hw_cb[stages]{}, hw_smp[stages]{};
    // net824: UAV вычислительной стадии (родной вызов движка делается всегда - снять UAV до чтения ресурса как SRV)
    static constexpr unsigned uavs = 8;
    Diligent::ITextureView* uav[uavs]{}; // net847
    // net878: растёт при каждом изменении таблицы (bind_note_*) - SRB с тем же поколением таблицы заполнен теми же
    // объектами, их можно не собирать для сравнения
    unsigned long long version{1};
};
// net805 (A3.5.2.1): кэш PSO. CBackend на каждом вызове рисования (pso_note) отдаёт набор состояний движка; промах -
// Diligent строит из него объект конвейера (шейдеры, входной формат, смешивание/растеризация/глубина, топология,
// маска выборок, форматы целей). net850: теневой режим (r_pso_shadow) снят
struct PsoState
{
    Diligent::IShader* vs{}, *ps{}, *gs{}, *hs{}, *ds{}, *cs{}; // net844: объекты Diligent
    const rhi::InputElementDesc* layout{}; // net860
    unsigned layout_count{};
    int topology{}; // D3D_PRIMITIVE_TOPOLOGY (d3dcommon.h)
    // net843: объекты состояний движка (rhi::StateObject: описание D3D11 внутри) - ключ и описание для PSO
    const void* blend{};
    const void* raster{};
    const void* depth{};
    Diligent::ITextureView* const* rt{}; // net847
    unsigned rt_count{};
    Diligent::ITextureView* zb{};
    // net814: буферы вызова (слот 0 и индексы) - для рисования через контекст Diligent (r_pso_draw 4)
    Diligent::IBuffer* vb{}; // net845
    unsigned vb_stride{};
    Diligent::IBuffer* ib{};
    const BindTable* binds{}; // net820: привязки движка этого контекста
    unsigned sample_mask{0xFFFFFFFFu}; // net850: маска выборок движка (StateManager) - в PSO
};

// net810..net850 (A3.5.2.2-4): PSO, буферы вызова и ресурсы (SRB из таблицы привязок) ставит контекст Diligent;
// вызов рисования - тоже он (pso_draw_*). 0 - вызов не рисуется (нет PSO, лишние слоты входного формата); 1 - всё
// поставлено; 2 - буферы и PSO стоят, SRB не вышел (счётчики «not committed»). Режимы r_pso_draw 1-6 сняты в net850
int pso_draw_apply(unsigned long long key, const PsoState& s, Diligent::IDeviceContext* ctx, unsigned stencil_ref);
// net814 (A3.5.2.4): вызов рисования через контекст Diligent (после pso_draw_apply == true и constants.flush)
void pso_draw_indexed(Diligent::IDeviceContext* ctx, unsigned index_count, unsigned start_index, int base_vertex,
    unsigned instances);
void pso_draw(Diligent::IDeviceContext* ctx, unsigned vertex_count, unsigned start_vertex);
void pso_index32(bool on); // mm8 (LW3d): pso_draw_indexed этого потока - с индексами 32 бита (мир библиотеки)
// net1054 (T6): цена тесселяции - рисование с HS/DS: вызовов и патчей (треугольников исходной сетки) за кадр; прошлый кадр - tess_patches_last()
void tess_note(unsigned patches);
unsigned long long tess_patches_last();

// net824 (A3.5.2.6): остальное, что движок делал контекстом D3D11 напрямую, - через контекст Diligent.
// Трава GPU: косвенный вызов (после pso_draw_apply == 1; буфер аргументов - из реестра объектов проходов);
// false - буфер не известен, вызов - движка
[[nodiscard]] bool pso_draw_indexed_indirect(Diligent::IDeviceContext* ctx, Diligent::IBuffer* args, unsigned args_offset);
// net882 (GD2, gpu_driven_plan.md): много вызовов одним косвенным (multi-draw indirect) - после pso_draw_apply == 1.
// args - count записей D3D12_DRAW_INDEXED_ARGUMENTS (5 x u32: индексов, экземпляров, первый индекс, база вершин,
// первый экземпляр), копируются в кольцо аргументов кадра. Только D3D12/Vulkan и немедленный контекст; false - не
// нарисовано (вызывающий рисует по одному)
[[nodiscard]] bool pso_draw_indexed_multi(Diligent::IDeviceContext* ctx, const void* args, unsigned count);
// net891 (GD3): вызовы корзины по счётчику из буфера (отбор на GPU)
[[nodiscard]] bool pso_draw_indexed_count(Diligent::IDeviceContext* ctx, Diligent::IBuffer* args, unsigned first,
    unsigned max_draws, Diligent::IBuffer* counts, unsigned count_offset);

// net888 (GD2.3, dg_bindless.cpp): bindless-материалы статики. Материал - 64 байта: номера текстур в таблице g_tex
// (s_base, s_bump, s_bumpX, s_detail, s_detailBump, s_detailBumpX, s_hemi; ~0u - нет), масштаб детальной, материал
// освещения (L_material, как apply_lmaterial)
struct BindlessMaterial
{
    unsigned tex[7];
    float dt_scale;
    float mtl;
    unsigned reserved[7];
};
static_assert(sizeof(BindlessMaterial) == 64, "BindlessMaterial: 64 bytes");
struct BindlessStats
{
    unsigned slots{}, materials{};
    unsigned long long uploads{};
};
[[nodiscard]] bool bindless_supported(); // D3D12 + Features.BindlessResources, сигнатура создана
[[nodiscard]] unsigned bindless_texture_slot(Diligent::ITextureView* view); // ~0u - нет места / не поддержано
bool bindless_upload_materials(const BindlessMaterial* m, unsigned count);
bool bindless_set_trees(Diligent::IBufferView* view); // net899 (GD5): g_tree - данные деревьев
[[nodiscard]] BindlessStats bindless_stats();
[[nodiscard]] Diligent::IPipelineResourceSignature* bindless_signature();
[[nodiscard]] Diligent::IShaderResourceBinding* bindless_srb();
void bindless_reset();
void bindless_release();
[[nodiscard]] bool multi_draw_supported(); // net882: D3D12/Vulkan (на D3D11 - нет)
// вычисления: PSO вычислений и SRB (с UAV) - контекстом Diligent (r_pso_draw >= 5); true - Dispatch делает pso_dispatch
[[nodiscard]] bool pso_compute_apply(unsigned long long key, const PsoState& s, Diligent::IDeviceContext* ctx);
void pso_dispatch(Diligent::IDeviceContext* ctx, unsigned x, unsigned y, unsigned z);
// цели, очистки, копии (r_pso_draw 7): false - вид/текстура не из реестра, делает движок
[[nodiscard]] bool pso_set_targets(Diligent::IDeviceContext* ctx, Diligent::ITextureView* const* rt, unsigned count,
    Diligent::ITextureView* zb);
[[nodiscard]] bool pso_clear_rt(Diligent::IDeviceContext* ctx, Diligent::ITextureView* rt, const float* rgba);
// net846 (A3.5.4.3e): снять цели контекстом Diligent (цель станет входом)
void pso_unbind_targets(Diligent::IDeviceContext* ctx);
// net846: отложенный контекст -> немедленный (список команд), сброс состояния контекста в конце кадра, метки GPU
// (имя - для отладчиков) - всё, что движок раньше звал у контекста D3D11 сам
void submit_deferred(Diligent::IDeviceContext* deferred, Diligent::IDeviceContext* immediate); // net848: через Diligent
void context_clear(Diligent::IDeviceContext* ctx);
void gpu_mark_begin(Diligent::IDeviceContext* ctx, const wchar_t* name);
void gpu_mark_end(Diligent::IDeviceContext* ctx);
// net846: опасности чтения/записи, которые на D3D11 снимает только перепривязка (UAV вычислений до чтения как SRV,
// SRV до записи как UAV) - забота бэкенда: на D3D11 - родной вызов здесь, на D3D12/Vulkan - барьеры (не нужен).
// stage: 0 VS, 1 PS, 2 GS, 3 HS, 4 DS, 5 CS
void hazard_cs_uav(Diligent::IDeviceContext* ctx, unsigned start, unsigned n, Diligent::ITextureView* const* uav,
    const unsigned* counts);
void hazard_srv(Diligent::IDeviceContext* ctx, unsigned stage, unsigned start, unsigned n,
    Diligent::ITextureView* const* srv);
// net847: виды буферов (t8/t9 травы)
void hazard_buffer_srv(Diligent::IDeviceContext* ctx, unsigned stage, unsigned start, unsigned n,
    Diligent::IBufferView* const* srv);
[[nodiscard]] bool pso_clear_zb(Diligent::IDeviceContext* ctx, Diligent::ITextureView* zb, bool depth, bool stencil,
    float z, unsigned char s);
[[nodiscard]] bool pso_copy_resource(Diligent::IDeviceContext* ctx, Diligent::ITexture* dst, Diligent::ITexture* src);
[[nodiscard]] bool pso_copy_region(Diligent::IDeviceContext* ctx, Diligent::ITexture* dst, unsigned dst_sub, unsigned x,
    unsigned y, unsigned z, Diligent::ITexture* src, unsigned src_sub, const rhi::Box* box); // net858
[[nodiscard]] bool pso_resolve(Diligent::IDeviceContext* ctx, Diligent::ITexture* dst, unsigned dst_sub, Diligent::ITexture* src,
    unsigned src_sub, int dxgi_format);
} // namespace xray::render::dg

// net862: зона GPU профайлера (Tracy) в коде движка - место (SourceLocationData) у вызывающего, зона - у бэкенда
#ifdef TRACY_ENABLE
#define DG_GPU_ZONE(var, name)                                                                                        \
    static constexpr tracy::SourceLocationData TracyConcat(__dg_gpu_srcloc, TracyLine){                               \
        name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0};                                                      \
    xray::render::dg::GpuZone var(&TracyConcat(__dg_gpu_srcloc, TracyLine))
#else
#define DG_GPU_ZONE(var, name) ((void)0)
#endif
