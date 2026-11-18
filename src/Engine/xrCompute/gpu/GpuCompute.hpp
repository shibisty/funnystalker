#pragma once
// net1369 (doc/libs_plan.md 3b, C2): GPU-путь xrCompute через Diligent - HLSL compute для задач ВНЕ основного кадра
// (готовые проходы dg_passes не трогает). Универсален для NVIDIA/AMD/Intel и для WARP (тесты). Заголовок без xrCore и
// без заголовков Diligent: объекты - за указателем (Pimpl), как BufferRegistry в dg_buffers.h.
//
// Контракт ядра (C2): StructuredBuffer<T> g_in : register(t0); RWStructuredBuffer<U> g_out : register(u0); точка входа
// [numthreads(group, 1, 1)] void main(uint3 id : SV_DispatchThreadID). Буферы дополняются нулями до кратного group числа
// элементов, поэтому ядро может не проверять границу. Вызов блокирующий (чтение назад); асинхронный забор - C4.
#include "Engine/xrCompute/Compute.hpp"
#include "Engine/xrCompute/gpu/GpuApi.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace Diligent
{
struct IRenderDevice;
struct IDeviceContext;
} // namespace Diligent

namespace xr::compute
{
class GpuCompute final : public IGpuCompute
{
public:
    // device/context чужие (не владеем); nullptr - путь недоступен (available() == false), вызывающий откатывается на ЦП
    GpuCompute(Diligent::IRenderDevice* device, Diligent::IDeviceContext* context);
    ~GpuCompute();
    GpuCompute(const GpuCompute&) = delete;
    GpuCompute& operator=(const GpuCompute&) = delete;

    Backend backend() const { return Backend::Gpu; }
    bool available() const override;

    // count элементов: in (count * in_stride байт) -> out (count * out_stride байт). false - не собралось/не выполнилось
    // (причина в last_error()).
    bool run(const GpuKernelSource& kernel, const void* in, std::uint32_t in_stride, std::size_t count, void* out,
        std::uint32_t out_stride) override;

    const std::string& last_error() const override { return error_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string error_;
};
} // namespace xr::compute
