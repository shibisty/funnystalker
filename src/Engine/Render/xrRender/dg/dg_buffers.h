#pragma once
#include <string> // net854
// net422 (B4, DG фаза 2.2, doc/render_plan.md): буферы движка (вершин, индексов, констант) создаёт Diligent.
// Объект Diligent (IBuffer) живёт в реестре, движку отдаётся родной ID3D11Buffer со своей ссылкой - привязка,
// Map/Unmap и рисование пока прежние (D3D11). Освобождение - через release(): движок отпускает свою ссылку,
// реестр - объект Diligent. Без xrCore: файл собирают и модуль DG (dg_diligent.cpp), и xrTests (RT2).
#include <cstdint>
#include <memory>
#include <vector>

struct ID3D11Buffer;
namespace Diligent
{
struct IRenderDevice;
struct IBuffer;
}

namespace xray::render::dg
{
enum class buffer_kind : std::uint8_t
{
    vertex,
    index,
    constant,
};

struct BufferStats
{
    std::uint64_t created{}; // через Diligent
    std::uint64_t failed{}; // Diligent не создал - движок создаёт сам
    std::uint64_t released{};
    std::uint32_t alive{};
    std::uint64_t alive_bytes{};
    std::uint32_t alive_dynamic{};
};

// net423: живые буферы, сгруппированные по виду и размеру (кто остался к концу устройства)
struct BufferGroup
{
    buffer_kind kind{};
    std::uint32_t size{};
    bool dynamic{};
    std::uint32_t count{};
};

class BufferRegistry
{
public:
    explicit BufferRegistry(Diligent::IRenderDevice* device);
    ~BufferRegistry();
    BufferRegistry(const BufferRegistry&) = delete;
    BufferRegistry& operator=(const BufferRegistry&) = delete;

    // Буфер как у dx11BufferUtils: dynamic - USAGE_DYNAMIC + запись ЦП (без начальных данных), иначе DEFAULT.
    // Возвращает родной буфер со ссылкой вызывающего; nullptr - не вышло
    [[nodiscard]] ID3D11Buffer* create(buffer_kind kind, std::uint32_t size, bool dynamic, const void* data,
        const char* name = nullptr);
    // Буфер из реестра: отпустить ссылку вызывающего и объект Diligent, true. Чужой буфер - false (не трогается)
    bool release(ID3D11Buffer* buffer);
    [[nodiscard]] bool owns(ID3D11Buffer* buffer) const;
    // net814: объект Diligent родного буфера из реестра (без ссылки; живёт, пока движок не отпустил); nullptr - чужой
    [[nodiscard]] Diligent::IBuffer* find(ID3D11Buffer* buffer) const;
    // net835: размер буфера из реестра (байт); 0 - чужой
    [[nodiscard]] std::uint32_t bytes(ID3D11Buffer* buffer) const;
    // net845 (A3.5.4.3): движок держит сам IBuffer (rhi::Buffer). create_object - объект со ссылкой вызывающего,
    // реестр ведёт только учёт (размер, вид) без своей ссылки; release_object - снять учёт и отпустить ссылку
    // (false - не из реестра: ссылка всё равно отпущена); object_bytes - 0, если не из реестра
    [[nodiscard]] Diligent::IBuffer* create_object(buffer_kind kind, std::uint32_t size, bool dynamic, const void* data,
        const char* name = nullptr);
    bool release_object(Diligent::IBuffer* buffer);
    [[nodiscard]] std::uint32_t object_bytes(Diligent::IBuffer* buffer) const;
    [[nodiscard]] BufferStats stats() const;
    // net423: живые по группам (вид, размер, динамический), больше count - раньше
    [[nodiscard]] std::vector<BufferGroup> alive_groups() const;
    // net854: имена живых буферов движка (первые max; буферы ещё держит движок - объекты живы)
    [[nodiscard]] std::vector<std::string> alive_names(std::size_t max) const;
    // Отпустить все объекты Diligent (конец устройства); родные буферы, которые ещё держит движок, живут дальше.
    // Возвращает, сколько было живых
    std::uint32_t clear();

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};
} // namespace xray::render::dg
