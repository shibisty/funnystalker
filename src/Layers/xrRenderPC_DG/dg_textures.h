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
namespace Diligent
{
struct IRenderDevice;
struct ITexture;
}

namespace xray::render::dg
{
struct TextureStats
{
    std::uint64_t wrapped{};
    std::uint64_t failed{}; // Diligent не обернул (формат и т.п.) - текстура работает как раньше
    std::uint64_t repeated{}; // та же текстура уже в реестре
    std::uint64_t dropped{}; // движок отпустил - обёртка снята
    std::uint64_t forgotten{}; // net425: снята по forget()
    std::uint64_t checked{}; // проверок sweep() за всё время
    std::uint32_t alive{};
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
