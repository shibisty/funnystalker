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
struct D3D11_TEXTURE2D_DESC;
namespace Diligent
{
struct IRenderDevice;
struct ITexture;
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
};

class TextureRegistry
{
public:
    explicit TextureRegistry(Diligent::IRenderDevice* device);
    ~TextureRegistry();
    TextureRegistry(const TextureRegistry&) = delete;
    TextureRegistry& operator=(const TextureRegistry&) = delete;

    // Обернуть только что созданную текстуру (пока её больше никто не держит). true - в реестре
    bool wrap(ID3D11Resource* native);
    // net791 (A3.5.1): создать 2D-текстуру (цель кадра) самим Diligent - описание D3D11 переводится в TextureDesc.
    // Возвращает родную текстуру со ссылкой вызывающего, в реестре (снятие - как у обёрток: sweep/forget); nullptr -
    // не по силам (формат, качество MSAA, не DEFAULT) - движок создаёт сам
    [[nodiscard]] ID3D11Texture2D* create2d(const D3D11_TEXTURE2D_DESC& desc, const char* name = nullptr);
    // net795: общее - родная текстура со ссылкой вызывающего, в реестре; nullptr - не по силам (движок сам)
    [[nodiscard]] ID3D11Resource* create(const TextureCreate& c, const char* name = nullptr);
    // net793 (A3.5.1): неизменяемая текстура с начальными данными (файл DDS) - 2D/куб/массив/объём. Родная
    // текстура со ссылкой вызывающего, в реестре; nullptr - не по силам (формат), создаёт DirectXTex
    [[nodiscard]] ID3D11Resource* create_immutable(const TextureInit& init, const char* name = nullptr);
    // net796: вид текстуры из реестра через Diligent; родной вид со ссылкой вызывающего (обёртка вида Diligent
    // отпускается сразу - вид живёт ссылкой движка); nullptr - текстура не в реестре или вид не по силам
    [[nodiscard]] ID3D11View* create_view(ID3D11Resource* native, const ViewCreate& v);
    // Обёртка текстуры, без ссылки; nullptr - нет. Только из главного потока (sweep() может её снять)
    [[nodiscard]] Diligent::ITexture* find(ID3D11Resource* native) const;
    // Проверить до budget записей (по кругу); снять обёртки отпущенных движком. Возвращает, сколько снято
    std::uint32_t sweep(std::uint32_t budget);
    // net425: снять обёртку сразу (движок вот-вот отпустит текстуру: цель при смене разрешения) - не ждать sweep(),
    // чтобы видеопамять старой цели не жила лишние кадры. true - обёртка была
    bool forget(ID3D11Resource* native);
    // Сколько проверять за кадр: весь реестр за ~30 кадров, не меньше 32
    [[nodiscard]] std::uint32_t sweep_budget() const;
    [[nodiscard]] TextureStats stats() const;
    // Снять все обёртки (конец устройства); родные текстуры, которые держит движок, живут дальше. Сколько было
    std::uint32_t clear();

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};
} // namespace xray::render::dg
