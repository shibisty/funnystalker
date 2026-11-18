// net1369 (C2): см. GpuCompute.hpp. Без предкомпилированного заголовка и без xrCore (как dg_buffers.cpp): собирается и в
// xrTests, и в модуле DG.
#include "Engine/xrCompute/gpu/GpuCompute.hpp"

#include "BasicTypes.h"
#include "Buffer.h"
#include "BufferView.h"
#include "DeviceContext.h"
#include "PipelineState.h"
#include "RefCntAutoPtr.hpp"
#include "RenderDevice.h"
#include "Shader.h"
#include "ShaderResourceBinding.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <unordered_map>
#include <vector>

using namespace Diligent;

namespace xr::compute
{
struct GpuCompute::Impl
{
    struct Kernel
    {
        RefCntAutoPtr<IPipelineState> pso;
        RefCntAutoPtr<IShaderResourceBinding> srb;
    };

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    std::unordered_map<std::string, Kernel> kernels;
};

GpuCompute::GpuCompute(IRenderDevice* device, IDeviceContext* context) : impl_(new Impl)
{
    impl_->device = device;
    impl_->context = context;
}

GpuCompute::~GpuCompute() = default;

bool GpuCompute::available() const
{
    return impl_->device && impl_->context;
}

namespace
{
RefCntAutoPtr<IBuffer> make_buffer(IRenderDevice* dev, const char* name, Uint64 bytes, USAGE usage, BIND_FLAGS bind, CPU_ACCESS_FLAGS cpu,
    BUFFER_MODE mode, Uint32 stride, const void* data)
{
    BufferDesc d;
    d.Name = name;
    d.Size = bytes;
    d.Usage = usage;
    d.BindFlags = bind;
    d.CPUAccessFlags = cpu;
    d.Mode = mode;
    d.ElementByteStride = stride;
    BufferData init;
    init.pData = data;
    init.DataSize = data ? bytes : 0;
    RefCntAutoPtr<IBuffer> b;
    dev->CreateBuffer(d, data ? &init : nullptr, &b);
    return b;
}
} // namespace

bool GpuCompute::run(const GpuKernelSource& k, const void* in, std::uint32_t in_stride, std::size_t count, void* out, std::uint32_t out_stride)
{
    error_.clear();
    if (!available())
    {
        error_ = "no device";
        return false;
    }
    if (!count || !in || !out || !in_stride || !out_stride || !k.group)
    {
        error_ = "bad arguments";
        return false;
    }
    IRenderDevice* dev = impl_->device;
    IDeviceContext* ctx = impl_->context;

    // ядро: кэш по имени и тексту
    const std::string key = k.name + "#" + std::to_string(std::hash<std::string>{}(k.hlsl)) + "#" + k.entry;
    auto it = impl_->kernels.find(key);
    if (it == impl_->kernels.end())
    {
        ShaderCreateInfo ci;
        ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        ci.Source = k.hlsl.c_str();
        ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
        ci.Desc.UseCombinedTextureSamplers = true;
        ci.Desc.Name = k.name.c_str();
        ci.EntryPoint = k.entry.c_str();
        RefCntAutoPtr<IDataBlob> log;
        RefCntAutoPtr<IShader> cs;
        dev->CreateShader(ci, &cs, &log);
        if (!cs)
        {
            error_ = std::string("shader '") + k.name + "' failed: " +
                (log && log->GetSize() ? static_cast<const char*>(log->GetConstDataPtr()) : "(no log)");
            return false;
        }
        ComputePipelineStateCreateInfo pci;
        pci.PSODesc.Name = k.name.c_str();
        pci.PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE;
        pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC;
        pci.pCS = cs;
        Impl::Kernel kern;
        dev->CreateComputePipelineState(pci, &kern.pso);
        if (!kern.pso)
        {
            error_ = std::string("pipeline '") + k.name + "' not created";
            return false;
        }
        kern.pso->CreateShaderResourceBinding(&kern.srb, true);
        if (!kern.srb)
        {
            error_ = std::string("SRB '") + k.name + "' not created";
            return false;
        }
        it = impl_->kernels.emplace(key, std::move(kern)).first;
    }
    Impl::Kernel& kern = it->second;

    // буферы, дополненные до кратного group числа элементов
    const std::size_t groups = (count + k.group - 1) / k.group;
    const std::size_t padded = groups * k.group;
    std::vector<std::uint8_t> in_padded(padded * in_stride, 0);
    std::memcpy(in_padded.data(), in, count * in_stride);

    RefCntAutoPtr<IBuffer> b_in = make_buffer(dev, "xrCompute in", in_padded.size(), USAGE_DEFAULT, BIND_SHADER_RESOURCE, CPU_ACCESS_NONE,
        BUFFER_MODE_STRUCTURED, in_stride, in_padded.data());
    RefCntAutoPtr<IBuffer> b_out = make_buffer(dev, "xrCompute out", Uint64(padded) * out_stride, USAGE_DEFAULT, BIND_UNORDERED_ACCESS,
        CPU_ACCESS_NONE, BUFFER_MODE_STRUCTURED, out_stride, nullptr);
    const Uint64 out_bytes = Uint64(count) * out_stride;
    RefCntAutoPtr<IBuffer> b_rb = make_buffer(dev, "xrCompute readback", out_bytes, USAGE_STAGING, BIND_NONE, CPU_ACCESS_READ, BUFFER_MODE_UNDEFINED, 0,
        nullptr);
    if (!b_in || !b_out || !b_rb)
    {
        error_ = "buffers not created";
        return false;
    }
    IShaderResourceVariable* v_in = kern.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_in");
    IShaderResourceVariable* v_out = kern.srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out");
    if (!v_in || !v_out)
    {
        error_ = "kernel has no g_in / g_out";
        return false;
    }
    v_in->Set(b_in->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);
    v_out->Set(b_out->GetDefaultView(BUFFER_VIEW_UNORDERED_ACCESS), SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);

    ctx->SetPipelineState(kern.pso);
    ctx->CommitShaderResources(kern.srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->DispatchCompute(DispatchComputeAttribs{ Uint32(groups), 1, 1 });
    ctx->CopyBuffer(b_out, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, b_rb, 0, out_bytes, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->WaitForIdle();
    void* p = nullptr;
    ctx->MapBuffer(b_rb, MAP_READ, MAP_FLAG_NONE, p);
    if (!p)
    {
        error_ = "readback map failed";
        return false;
    }
    std::memcpy(out, p, size_t(out_bytes));
    ctx->UnmapBuffer(b_rb, MAP_READ);
    return true;
}
} // namespace xr::compute
