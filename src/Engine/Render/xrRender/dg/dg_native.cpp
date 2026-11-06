// net862 (G.3 e, doc/architecture_plan.md): родные вызовы бэкенда Windows - fxc (D3DCompile, D3DReflect, D3DDisassemble,
// D3DCreateBlob), профайлер GPU Tracy D3D11, число GPU (NVAPI, AMD AGS). Код движка модуля DG их не видит
// (stdafx без d3d11.h/d3dcompiler.h); на Linux/WASM этот файл не собирается (fxc нет - DXC, профайлер - позже).
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <nvapi.h>
#include <ags_lib/inc/amd_ags.h>
#ifdef TRACY_ENABLE
#include <tracy/TracyD3D11.hpp>
#endif

#include "Engine/Render/xrRender/ShaderReflection.h"
#include "dg_diligent.h"

#include <string>
#include <utility>
#include <vector>

namespace xray::render::dg
{
// ---------------------------------------------------------------------------------------------------------------------
// число GPU (прежде dx11HWCaps.cpp)
namespace
{
u32 GetNVGpuNum()
{
    NvLogicalGpuHandle logicalGPUs[NVAPI_MAX_LOGICAL_GPUS];
    NvU32 logicalGPUCount;
    NvPhysicalGpuHandle physicalGPUs[NVAPI_MAX_PHYSICAL_GPUS];
    NvU32 physicalGPUCount;

    //	int result = NVAPI_OK;

    int iGpuNum = 0;

    NvAPI_Status status;
    status = NvAPI_Initialize();

    if (status != NVAPI_OK)
    {
        Msg("* NVAPI is missing.");
        return iGpuNum;
    }

    // enumerate logical gpus
    status = NvAPI_EnumLogicalGPUs(logicalGPUs, &logicalGPUCount);
    if (status != NVAPI_OK)
    {
        Msg("* NvAPI_EnumLogicalGPUs failed!");
        return iGpuNum;
        // error
    }

    // enumerate physical gpus
    status = NvAPI_EnumPhysicalGPUs(physicalGPUs, &physicalGPUCount);
    if (status != NVAPI_OK)
    {
        Msg("* NvAPI_EnumPhysicalGPUs failed!");
        return iGpuNum;
        // error
    }

    Msg("* NVidia MGPU: Logical(%d), Physical(%d)", physicalGPUCount, logicalGPUCount);

    //	Assume that we are running on logical GPU with most physical GPUs connected.
    for (u32 i = 0; i < logicalGPUCount; ++i)
    {
        status = NvAPI_GetPhysicalGPUsFromLogicalGPU(logicalGPUs[i], physicalGPUs, &physicalGPUCount);
        if (status == NVAPI_OK)
            iGpuNum = _max(iGpuNum, physicalGPUCount);
    }

    if (iGpuNum > 1)
        Msg("* NVidia MGPU: %d-Way SLI detected.", iGpuNum);

    return iGpuNum;
}

u32 GetATIGpuNum()
{
    constexpr int AGS_VERSION = AGS_MAKE_VERSION(AMD_AGS_VERSION_MAJOR, AMD_AGS_VERSION_MINOR, AMD_AGS_VERSION_PATCH);

    AGSConfiguration config
    {
        /*.allocCallback =*/ [](size_t size) -> void* { return xr_malloc(size); },
        /*.freeCallback  =*/ [](void* ptr)   -> void  { xr_free(ptr); }
    };
    AGSContext* ags{};
    AGSGPUInfo gpuInfo{};

    auto status = agsInitialize(AGS_VERSION, &config, &ags, &gpuInfo);
    if (status != AGS_SUCCESS)
        return 1;

    D3D_FEATURE_LEVEL featureLevels[] =
    {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };
    AGSDX11DeviceCreationParams creationParams
    {
        /*.pAdapter       =*/ nullptr,
        /*.DriverType     =*/ D3D_DRIVER_TYPE_UNKNOWN,
        /*.Software       =*/ nullptr,
        /*.Flags          =*/ 0,
        /*.pFeatureLevels =*/ featureLevels,
        /*.FeatureLevels  =*/ UINT(std::size(featureLevels)),
        /*.SDKVersion     =*/ D3D11_SDK_VERSION,
    };

    AGSDX11ExtensionParams extensionParams{ L"OpenXRay", L"OpenXRay Engine", 1602, 1602 };
    extensionParams.crossfireMode = AGS_CROSSFIRE_MODE_EXPLICIT_AFR; // don't mess drivers

    AGSDX11ReturnedParams returnedParams{};
    status = agsDriverExtensionsDX11_CreateDevice(ags, &creationParams, &extensionParams, &returnedParams);
    if (status != AGS_SUCCESS)
    {
        Msg("! AMD AGS: Unable to get CrossFire GPU count (%d)", status);
        agsDeInitialize(ags);
        return 1;
    }

    const u32 crossfireGpuCount = returnedParams.crossfireGPUCount;
    agsDriverExtensionsDX11_DestroyDevice(ags, returnedParams.pDevice, nullptr, returnedParams.pImmediateContext, nullptr);

    Msg("* AMD AGS: %d-Way CrossFire detected.", crossfireGpuCount);
    agsDeInitialize(ags);
    return crossfireGpuCount;
}
} // namespace

unsigned gpu_count()
{
    return _max(GetNVGpuNum(), GetATIGpuNum());
}

// ---------------------------------------------------------------------------------------------------------------------
// fxc
namespace
{
class FxcInclude final : public ID3DInclude
{
public:
    FxcInclude(IncludeReader reader, void* user) : m_reader(reader), m_user(user) {}

    HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) override
    {
        std::vector<char> buf;
        if (!m_reader || !m_reader(name, buf, m_user))
            return E_FAIL;
        buf.push_back(0); // как прежний includer: с нулём в конце
        char* copy = xr_alloc<char>(buf.size());
        CopyMemory(copy, buf.data(), buf.size());
        *data = copy;
        *bytes = UINT(buf.size() - 1);
        return S_OK;
    }
    HRESULT __stdcall Close(LPCVOID data) override
    {
        void* p = const_cast<void*>(data); // xr_free берёт указатель по ссылке (обнуляет)
        xr_free(p);
        return S_OK;
    }

private:
    IncludeReader m_reader;
    void* m_user;
};
} // namespace

bool compile_fxc(const char* source, size_t size, const char* entry, const char* profile,
    const std::vector<std::pair<std::string, std::string>>& macros, IncludeReader reader, void* user, unsigned flags,
    std::vector<unsigned char>* bytecode, std::string& errors, bool& dx9compatibility)
{
    std::vector<D3D_SHADER_MACRO> defs;
    defs.reserve(macros.size() + 1);
    for (const auto& m : macros)
        defs.push_back({m.first.c_str(), m.second.c_str()});
    defs.push_back({nullptr, nullptr});
    FxcInclude inc(reader, user);
    ID3DBlob* code = nullptr;
    ID3DBlob* err = nullptr;
    HRESULT hr = D3DCompile(source, size, "", defs.data(), &inc, entry, profile, flags, 0, &code, &err);
    if (FAILED(hr) && err && strstr(static_cast<const char*>(err->GetBufferPointer()), "error X3523"))
    {
        // прежний CRender::shader_compile: синтаксис DX9 - повтор в режиме совместимости
        err->Release();
        err = nullptr;
        flags |= D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY;
        hr = D3DCompile(source, size, "", defs.data(), &inc, entry, profile, flags, 0, &code, &err);
    }
    errors.clear();
    if (err)
    {
        errors.assign(static_cast<const char*>(err->GetBufferPointer()), err->GetBufferSize());
        err->Release();
    }
    if (FAILED(hr) || !code)
    {
        if (errors.empty())
        {
            char buf[64];
            xr_sprintf(buf, "D3DCompile hr=0x%08x", unsigned(hr));
            errors = buf;
        }
        if (code)
            code->Release();
        return false;
    }
    dx9compatibility = (flags & D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY) != 0;
    if (bytecode)
    {
        const auto* p = static_cast<const unsigned char*>(code->GetBufferPointer());
        bytecode->assign(p, p + code->GetBufferSize());
    }
    code->Release();
    return true;
}

bool disassemble(const void* code, size_t size, std::string& out)
{
    ID3DBlob* text = nullptr;
    if (FAILED(D3DDisassemble(code, size, FALSE, nullptr, &text)) || !text)
        return false;
    out.assign(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize());
    text->Release();
    return true;
}

ID3D10Blob* make_blob(const void* data, size_t size)
{
    ID3DBlob* blob = nullptr;
    if (FAILED(D3DCreateBlob(size, &blob)) || !blob)
        return nullptr;
    CopyMemory(blob->GetBufferPointer(), data, size);
    return blob;
}

// прежде R_constant_table::reflect_d3d (dx11r_constants.cpp): всё, что движок берёт из D3DReflect, - в
// rhi::ShaderReflection
bool reflect_bytecode_d3d(const void* code, size_t size, rhi::ShaderReflection& out)
{
    out = {};
    ID3D11ShaderReflection* pReflection = nullptr;
    if (FAILED(D3DReflect(code, size, IID_ID3D11ShaderReflection, reinterpret_cast<void**>(&pReflection))) ||
        !pReflection)
        return false;
    D3D11_SHADER_DESC ShaderDesc{};
    pReflection->GetDesc(&ShaderDesc);
    for (u32 iBuf = 0; iBuf < ShaderDesc.ConstantBuffers; ++iBuf)
    {
        ID3D11ShaderReflectionConstantBuffer* pTable = pReflection->GetConstantBufferByIndex(iBuf);
        if (!pTable)
            continue;
        D3D11_SHADER_BUFFER_DESC cb_desc{};
        pTable->GetDesc(&cb_desc);
        // net510: StructuredBuffer/tbuffer рефлексия тоже отдаёт «буфером констант» (D3D_CT_RESOURCE_BIND_INFO) - это
        // ресурс, не константы
        if (cb_desc.Type != D3D_CT_CBUFFER)
            continue;
        rhi::SrConstantBuffer& cb = out.cbuffers.emplace_back();
        cb.name = cb_desc.Name ? cb_desc.Name : "";
        cb.size = cb_desc.Size;
        cb.slot = iBuf;
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        if (SUCCEEDED(pReflection->GetResourceBindingDescByName(cb_desc.Name, &bind)))
            cb.slot = bind.BindPoint;
        for (u32 i = 0; i < cb_desc.Variables; ++i)
        {
            ID3D11ShaderReflectionVariable* pVar = pTable->GetVariableByIndex(i);
            if (!pVar)
                continue;
            D3D11_SHADER_VARIABLE_DESC VarDesc{};
            pVar->GetDesc(&VarDesc);
            ID3D11ShaderReflectionType* pType = pVar->GetType();
            if (!pType)
                continue;
            D3D11_SHADER_TYPE_DESC TypeDesc{};
            pType->GetDesc(&TypeDesc);
            rhi::SrVariable& v = cb.vars.emplace_back();
            v.name = VarDesc.Name ? VarDesc.Name : "";
            v.type_name = TypeDesc.Name ? TypeDesc.Name : "";
            v.offset = VarDesc.StartOffset;
            v.elements = TypeDesc.Elements;
            v.rows = u8(TypeDesc.Rows);
            v.cols = u8(TypeDesc.Columns);
            switch (TypeDesc.Type)
            {
            case D3D_SVT_FLOAT: v.type = rhi::SrType::Float; break;
            case D3D_SVT_INT: v.type = rhi::SrType::Int; break;
            case D3D_SVT_BOOL: v.type = rhi::SrType::Bool; break;
            default: v.type = rhi::SrType::Other; break;
            }
            switch (TypeDesc.Class)
            {
            case D3D_SVC_SCALAR: v.cls = rhi::SrClass::Scalar; break;
            case D3D_SVC_VECTOR: v.cls = rhi::SrClass::Vector; break;
            case D3D_SVC_MATRIX_ROWS: v.cls = rhi::SrClass::MatrixRows; break;
            case D3D_SVC_MATRIX_COLUMNS: v.cls = rhi::SrClass::MatrixColumns; break;
            case D3D_SVC_STRUCT: v.cls = rhi::SrClass::Struct; break;
            case D3D_SVC_OBJECT: v.cls = rhi::SrClass::Object; break;
            default: v.cls = rhi::SrClass::Other; break;
            }
        }
    }
    for (u32 i = 0; i < ShaderDesc.BoundResources; ++i)
    {
        D3D11_SHADER_INPUT_BIND_DESC ResDesc{};
        pReflection->GetResourceBindingDesc(i, &ResDesc);
        rhi::SrResource& r = out.resources.emplace_back();
        r.name = ResDesc.Name ? ResDesc.Name : "";
        r.bind_point = ResDesc.BindPoint;
        r.bind_count = ResDesc.BindCount;
        switch (ResDesc.Type)
        {
        case D3D_SIT_TEXTURE: r.type = rhi::SrResourceType::Texture; break;
        case D3D_SIT_SAMPLER: r.type = rhi::SrResourceType::Sampler; break;
        case D3D_SIT_UAV_RWTYPED: r.type = rhi::SrResourceType::UavTyped; break;
        default: r.type = rhi::SrResourceType::Other; break;
        }
    }
    pReflection->Release();
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// профайлер GPU (прежде CHW::profiler_ctx и TracyD3D11NamedZone в коде движка)
namespace
{
#ifdef TRACY_ENABLE
tracy::D3D11Ctx* g_tracy = nullptr;
#endif
} // namespace

void gpu_profiler_create()
{
#ifdef TRACY_ENABLE
    if (g_tracy)
        return;
    ID3D11Device* dev = native_device(); // net849: только бэкенд D3D11
    ID3D11DeviceContext* imm = nullptr;
    if (dev)
        dev->GetImmediateContext(&imm);
    if (dev && imm)
        g_tracy = tracy::CreateD3D11Context(dev, imm);
    if (imm)
        imm->Release();
#endif
}

void gpu_profiler_destroy()
{
#ifdef TRACY_ENABLE
    if (g_tracy)
        tracy::DestroyD3D11Context(g_tracy);
    g_tracy = nullptr;
#endif
}

void gpu_profiler_collect()
{
#ifdef TRACY_ENABLE
    if (g_tracy)
        g_tracy->Collect();
#endif
}

void* gpu_zone_begin(const void* srcloc)
{
#ifdef TRACY_ENABLE
    if (g_tracy && srcloc)
        return new tracy::D3D11ZoneScope(g_tracy, static_cast<const tracy::SourceLocationData*>(srcloc), true);
#else
    (void)srcloc;
#endif
    return nullptr;
}

void gpu_zone_end(void* zone)
{
#ifdef TRACY_ENABLE
    delete static_cast<tracy::D3D11ZoneScope*>(zone);
#else
    (void)zone;
#endif
}
} // namespace xray::render::dg
