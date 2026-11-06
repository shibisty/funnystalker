#pragma once
// net424 (B4, DG фаза 2.2 (б), doc/render_plan.md): текстуры движка в обёртках Diligent. Текстура создаётся
// по-старому (DirectXTex, dx11Texture.cpp) и сразу оборачивается (CreateTexture1D/2D/3DFromD3DResource) - объект
// Diligent знает её формат, размеры, виды. Освобождения движок не сообщает (pSurface делят surface_get, seqDATA,
// цели): при обёртке запоминается, сколько ссылок на родную текстуру держит сам Diligent, и sweep() раз в кадр
// проверяет часть реестра - осталось столько же, значит движок отпустил всё, обёртка снимается (и с ней текстура).
// Без xrCore: файл собирают и модуль DG (dg_diligent.cpp), и xrTests (RT2).
#include <cstdint>
#include <memory>

struct ID3D11Resource;
struct ID3D11Texture2D;
struct ID3D11View;
struct ID3D11ShaderResourceView;
namespace xray::render::rhi
{
struct Texture2DDesc; // net858
} // namespace xray::render::rhi
namespace Diligent
{
struct IRenderDevice;
struct ITexture;
struct ITextureView;
}

namespace xray::render::dg
{
// net793 (A3.5.1): текстура из файла (DDS) - начальные данные по подресурсам (срез массива, мип - как в D3D11)
struct TextureSubData
{
    const void* data{};
    std::uint32_t row_pitch{};
    std::uint32_t slice_pitch{}; // у объёмной - шаг между слоями глубины
};
struct TextureInit
{
    std::uint32_t width{}, height{}, depth{1}, array_size{1}, mip_levels{1};
    int dxgi_format{}; // DXGI_FORMAT
    bool cube{}, volume{};
    const TextureSubData* subs{}; // array_size * mip_levels
};

// net795 (A3.5.1): любая текстура движка (1D/2D/3D, массив, куб) по полям описания D3D11 - создание через
// Diligent вместо HW.pDevice->CreateTexture*D (dx11ResourceCreate.h)
struct TextureCreate
{
    int dimension{2}; // 1, 2, 3
    std::uint32_t width{}, height{1}, depth{1}, array_size{1}, mip_levels{1};
    int dxgi_format{};
    std::uint32_t samples{1}, quality{};
    int usage{}; // D3D11_USAGE
    std::uint32_t bind{}, cpu_access{}, misc{}; // D3D11_BIND_*, D3D11_CPU_ACCESS_*, D3D11_RESOURCE_MISC_*
    const TextureSubData* subs{}; // nullptr или array_size * mip_levels
};

// net796 (A3.5.1): вид текстуры (SRV/RTV/DSV/UAV) - по полям описания вида D3D11
struct ViewCreate
{
    int kind{}; // 0 SRV, 1 RTV, 2 DSV, 3 UAV
    int dimension{}; // 1 - 1D, 2 - 1D массив, 3 - 2D, 4 - 2D массив, 5 - 3D, 6 - куб, 7 - массив кубов; 0 - как у текстуры
    int dxgi_format{}; // 0 - формат текстуры
    std::uint32_t first_mip{}, mips{}; // mips 0 - все оставшиеся
    std::uint32_t first_slice{}, slices{}; // срезы массива / слои глубины (3D RTV/UAV); slices 0 - все оставшиеся
};

struct TextureStats
{
    std::uint64_t wrapped{};
    std::uint64_t failed{}; // Diligent не обернул (формат и т.п.) - текстура работает как раньше
    std::uint64_t repeated{}; // та же текстура уже в реестре
    std::uint64_t dropped{}; // движок отпустил - обёртка снята
    std::uint64_t forgotten{}; // net425: снята по forget()
    std::uint64_t checked{}; // проверок sweep() за всё время
    std::uint32_t alive{};
    std::uint64_t created{}; // net791 (A3.5.1): создана самим Diligent
    std::uint64_t create_failed{}; // net791: формат/вид не по силам - движок создаёт сам
    std::uint64_t loaded{}; // net793: текстура из файла создана самим Diligent
    std::uint64_t load_failed{}; // net793: не по силам (формат) - создаёт DirectXTex
    std::uint64_t views{}; // net796: видов создано Diligent
    std::uint64_t views_native{}; // net796: текстура не в реестре или вид не по силам - D3D11
    std::uint32_t views_alive{}; // net816: виды Diligent в реестре (для SRB)
    std::uint64_t views_dropped{};
    std::uint64_t views_adopted{}; // net817: родной SRV не от Diligent - вид Diligent с тем же описанием
    std::uint64_t views_wrapped_late{}; // net818: текстура вида обёрнута при первой привязке через SRB
    std::uint64_t adopted{}; // net841: текстура прохода DG (создана Diligent вне реестра) отдана движку
};

// net835 (A3.5.3.5d/e): описание текстуры и вида - у реестра (снято один раз при регистрации), движку - без GetDesc
// родного объекта (на D3D12/Vulkan его не будет). dim: 1/2/3 - 1D/2D/3D; поля - как у описаний D3D11
struct NativeTexInfo
{
    int dim{};
    std::uint32_t width{}, height{}, depth{}, mips{}, array{}, format{}, samples{}, quality{}, usage{}, bind{}, cpu{},
        misc{};
};
// kind: 0 SRV, 1 RTV, 2 DSV, 3 UAV; format/dimension - DXGI_FORMAT и *_DIMENSION вида D3D11; texture - без ссылки
struct NativeViewInfo
{
    Diligent::ITexture* texture{}; // net847
    int kind{};
    std::uint32_t format{}, dimension{};
};

// net847 (A3.5.4.3e2): движок держит сами объекты Diligent (rhi::Texture = ITexture, rhi::SRV/RTV/... = ITextureView).
// Реестр больше не сопоставляет родные указатели: он создаёт объекты (ссылка вызывающего), ведёт счётчики и отвечает на
// вопросы движка об описании (в виде D3D11 - TexInfo/dx11RhiOps.h) по описанию Diligent. find/find_view/adopt_view -
// тождественны (оставлены для проходов DG и PSO)
class TextureRegistry
{
public:
    explicit TextureRegistry(Diligent::IRenderDevice* device);
    ~TextureRegistry();
    TextureRegistry(const TextureRegistry&) = delete;
    TextureRegistry& operator=(const TextureRegistry&) = delete;

    // net841: текстура прохода DG отдаётся движку - только счётчик
    Diligent::ITexture* adopt(Diligent::ITexture* texture);
    // создать текстуру (описание D3D11 -> TextureDesc); ссылка вызывающего; nullptr - не по силам (формат, флаги)
    [[nodiscard]] Diligent::ITexture* create2d(const rhi::Texture2DDesc& desc, const char* name = nullptr); // net858
    [[nodiscard]] Diligent::ITexture* create(const TextureCreate& c, const char* name = nullptr);
    [[nodiscard]] Diligent::ITexture* create_immutable(const TextureInit& init, const char* name = nullptr);
    // вид текстуры; ссылка вызывающего; nullptr - описание не по силам
    [[nodiscard]] Diligent::ITextureView* create_view(Diligent::ITexture* texture, const ViewCreate& v);
    [[nodiscard]] Diligent::ITextureView* find_view(Diligent::ITextureView* view) const { return view; }
    [[nodiscard]] Diligent::ITextureView* adopt_view(Diligent::ITextureView* view, int& why)
    {
        why = view ? 0 : 2;
        return view;
    }
    [[nodiscard]] Diligent::ITexture* find(Diligent::ITexture* texture) const { return texture; }
    // описание в виде D3D11 (форматы DXGI, флаги D3D11_BIND_*) - из описания Diligent
    [[nodiscard]] bool info(Diligent::ITexture* texture, NativeTexInfo& out) const;
    [[nodiscard]] bool view_info(Diligent::ITextureView* view, NativeViewInfo& out) const;
    // прежний учёт по ссылкам не нужен: объекты держит движок
    std::uint32_t sweep(std::uint32_t) { return 0; }
    bool forget(Diligent::ITexture*) { return false; }
    [[nodiscard]] std::uint32_t sweep_budget() const { return 0; }
    [[nodiscard]] TextureStats stats() const;
    std::uint32_t clear() { return 0; }

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};
} // namespace xray::render::dg
