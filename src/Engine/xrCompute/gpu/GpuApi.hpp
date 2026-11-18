#pragma once
// net1370 (C4): интерфейс GPU-пути без заголовков Diligent - диспетчер и тесты работают с ним (в тестах - подставной GPU).
#include <cstddef>
#include <cstdint>
#include <string>

namespace xr::compute
{
struct GpuKernelSource
{
    std::string name; // для журнала и кэша
    std::string hlsl; // полный текст (библиотеки + ядро); пусто - у ядра нет GPU-версии
    std::string entry{ "main" };
    std::uint32_t group{ 64 }; // numthreads.x
};

class IGpuCompute
{
public:
    virtual ~IGpuCompute() = default;
    virtual bool available() const = 0;
    // count элементов: in (count * in_stride байт) -> out (count * out_stride байт); false - причина в last_error()
    virtual bool run(const GpuKernelSource& kernel, const void* in, std::uint32_t in_stride, std::size_t count, void* out,
        std::uint32_t out_stride) = 0;
    virtual const std::string& last_error() const = 0;
};
} // namespace xr::compute
