#pragma once
// net858 (G.3 d, часть 2, doc/architecture_plan.md): описания ресурсов и видов - свои, без d3d11.h. Имена полей и
// значения - как у D3D11 (код движка пишет их через псевдонимы D3D_* из CommonTypes.h). Форматы - DXGI_FORMAT
// из dxgiformat.h (на Windows - SDK; на Linux/WASM - Microsoft DirectX-Headers, MIT): значения нужны настоящие,
// их пишут файлы DDS.
#include <cstdint>
#if defined(_WIN32)
#include <dxgiformat.h>
#include <dxgicommon.h>
#else
#include <directx/dxgiformat.h> // DirectX-Headers
#include <directx/dxgicommon.h>
#endif

namespace xray::render::rhi
{
enum Usage : int
{
    USAGE_DEFAULT = 0,
    USAGE_IMMUTABLE = 1,
    USAGE_DYNAMIC = 2,
    USAGE_STAGING = 3
};

enum BindFlag : unsigned
{
    BIND_VERTEX_BUFFER = 0x1,
    BIND_INDEX_BUFFER = 0x2,
    BIND_CONSTANT_BUFFER = 0x4,
    BIND_SHADER_RESOURCE = 0x8,
    BIND_STREAM_OUTPUT = 0x10,
    BIND_RENDER_TARGET = 0x20,
    BIND_DEPTH_STENCIL = 0x40,
    BIND_UNORDERED_ACCESS = 0x80
};

enum CpuAccessFlag : unsigned
{
    CPU_ACCESS_WRITE = 0x10000,
    CPU_ACCESS_READ = 0x20000
};

enum ResourceMiscFlag : unsigned
{
    RESOURCE_MISC_GENERATE_MIPS = 0x1,
    RESOURCE_MISC_SHARED = 0x2,
    RESOURCE_MISC_TEXTURECUBE = 0x4,
    RESOURCE_MISC_DRAWINDIRECT_ARGS = 0x10,
    RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS = 0x20,
    RESOURCE_MISC_BUFFER_STRUCTURED = 0x40,
    RESOURCE_MISC_RESOURCE_CLAMP = 0x80,
    RESOURCE_MISC_SHARED_KEYEDMUTEX = 0x100,
    RESOURCE_MISC_GDI_COMPATIBLE = 0x200
};

enum Map : int
{
    MAP_READ = 1,
    MAP_WRITE = 2,
    MAP_READ_WRITE = 3,
    MAP_WRITE_DISCARD = 4,
    MAP_WRITE_NO_OVERWRITE = 5
};

struct Texture1DDesc
{
    unsigned Width;
    unsigned MipLevels;
    unsigned ArraySize;
    DXGI_FORMAT Format;
    rhi::Usage Usage;
    unsigned BindFlags;
    unsigned CPUAccessFlags;
    unsigned MiscFlags;
};

struct Texture2DDesc
{
    unsigned Width;
    unsigned Height;
    unsigned MipLevels;
    unsigned ArraySize;
    DXGI_FORMAT Format;
    DXGI_SAMPLE_DESC SampleDesc;
    rhi::Usage Usage;
    unsigned BindFlags;
    unsigned CPUAccessFlags;
    unsigned MiscFlags;
};

struct Texture3DDesc
{
    unsigned Width;
    unsigned Height;
    unsigned Depth;
    unsigned MipLevels;
    DXGI_FORMAT Format;
    rhi::Usage Usage;
    unsigned BindFlags;
    unsigned CPUAccessFlags;
    unsigned MiscFlags;
};

struct BufferDesc
{
    unsigned ByteWidth;
    rhi::Usage Usage;
    unsigned BindFlags;
    unsigned CPUAccessFlags;
    unsigned MiscFlags;
    unsigned StructureByteStride;
};

struct SubresourceData
{
    const void* pSysMem;
    unsigned SysMemPitch;
    unsigned SysMemSlicePitch;
};

struct MappedSubresource
{
    void* pData;
    unsigned RowPitch;
    unsigned DepthPitch;
};

struct Box
{
    unsigned left;
    unsigned top;
    unsigned front;
    unsigned right;
    unsigned bottom;
    unsigned back;
};

enum SrvDimension : int
{
    SRV_DIMENSION_UNKNOWN = 0,
    SRV_DIMENSION_BUFFER = 1,
    SRV_DIMENSION_TEXTURE1D = 2,
    SRV_DIMENSION_TEXTURE1DARRAY = 3,
    SRV_DIMENSION_TEXTURE2D = 4,
    SRV_DIMENSION_TEXTURE2DARRAY = 5,
    SRV_DIMENSION_TEXTURE2DMS = 6,
    SRV_DIMENSION_TEXTURE2DMSARRAY = 7,
    SRV_DIMENSION_TEXTURE3D = 8,
    SRV_DIMENSION_TEXTURECUBE = 9,
    SRV_DIMENSION_TEXTURECUBEARRAY = 10,
    SRV_DIMENSION_BUFFEREX = 11
};

enum RtvDimension : int
{
    RTV_DIMENSION_UNKNOWN = 0,
    RTV_DIMENSION_BUFFER = 1,
    RTV_DIMENSION_TEXTURE1D = 2,
    RTV_DIMENSION_TEXTURE1DARRAY = 3,
    RTV_DIMENSION_TEXTURE2D = 4,
    RTV_DIMENSION_TEXTURE2DARRAY = 5,
    RTV_DIMENSION_TEXTURE2DMS = 6,
    RTV_DIMENSION_TEXTURE2DMSARRAY = 7,
    RTV_DIMENSION_TEXTURE3D = 8
};

enum DsvDimension : int
{
    DSV_DIMENSION_UNKNOWN = 0,
    DSV_DIMENSION_TEXTURE1D = 1,
    DSV_DIMENSION_TEXTURE1DARRAY = 2,
    DSV_DIMENSION_TEXTURE2D = 3,
    DSV_DIMENSION_TEXTURE2DARRAY = 4,
    DSV_DIMENSION_TEXTURE2DMS = 5,
    DSV_DIMENSION_TEXTURE2DMSARRAY = 6
};

enum UavDimension : int
{
    UAV_DIMENSION_UNKNOWN = 0,
    UAV_DIMENSION_BUFFER = 1,
    UAV_DIMENSION_TEXTURE1D = 2,
    UAV_DIMENSION_TEXTURE1DARRAY = 3,
    UAV_DIMENSION_TEXTURE2D = 4,
    UAV_DIMENSION_TEXTURE2DARRAY = 5,
    UAV_DIMENSION_TEXTURE3D = 8
};

enum DsvFlag : unsigned
{
    DSV_READ_ONLY_DEPTH = 0x1,
    DSV_READ_ONLY_STENCIL = 0x2
};

struct ViewMip
{
    unsigned MipSlice;
};
struct ViewMipArray
{
    unsigned MipSlice;
    unsigned FirstArraySlice;
    unsigned ArraySize;
};
struct ViewMs
{
    unsigned UnusedField_NothingToDefine;
};
struct ViewMsArray
{
    unsigned FirstArraySlice;
    unsigned ArraySize;
};
struct ViewMips
{
    unsigned MostDetailedMip;
    unsigned MipLevels;
};
struct ViewMipsArray
{
    unsigned MostDetailedMip;
    unsigned MipLevels;
    unsigned FirstArraySlice;
    unsigned ArraySize;
};
struct ViewCubeArray
{
    unsigned MostDetailedMip;
    unsigned MipLevels;
    unsigned First2DArrayFace;
    unsigned NumCubes;
};
struct ViewBuffer
{
    union
    {
        unsigned FirstElement;
        unsigned ElementOffset;
    };
    union
    {
        unsigned NumElements;
        unsigned ElementWidth;
    };
};
struct ViewBufferEx
{
    unsigned FirstElement;
    unsigned NumElements;
    unsigned Flags;
};
struct ViewTex3DRtv
{
    unsigned MipSlice;
    unsigned FirstWSlice;
    unsigned WSize;
};

struct ShaderResourceViewDesc
{
    DXGI_FORMAT Format;
    SrvDimension ViewDimension;
    union
    {
        ViewBuffer Buffer;
        ViewMips Texture1D;
        ViewMipsArray Texture1DArray;
        ViewMips Texture2D;
        ViewMipsArray Texture2DArray;
        ViewMs Texture2DMS;
        ViewMsArray Texture2DMSArray;
        ViewMips Texture3D;
        ViewMips TextureCube;
        ViewCubeArray TextureCubeArray;
        ViewBufferEx BufferEx;
    };
};

struct RenderTargetViewDesc
{
    DXGI_FORMAT Format;
    RtvDimension ViewDimension;
    union
    {
        ViewBuffer Buffer;
        ViewMip Texture1D;
        ViewMipArray Texture1DArray;
        ViewMip Texture2D;
        ViewMipArray Texture2DArray;
        ViewMs Texture2DMS;
        ViewMsArray Texture2DMSArray;
        ViewTex3DRtv Texture3D;
    };
};

struct DepthStencilViewDesc
{
    DXGI_FORMAT Format;
    DsvDimension ViewDimension;
    unsigned Flags;
    union
    {
        ViewMip Texture1D;
        ViewMipArray Texture1DArray;
        ViewMip Texture2D;
        ViewMipArray Texture2DArray;
        ViewMs Texture2DMS;
        ViewMsArray Texture2DMSArray;
    };
};

struct UnorderedAccessViewDesc
{
    DXGI_FORMAT Format;
    UavDimension ViewDimension;
    union
    {
        ViewBufferEx Buffer;
        ViewMip Texture1D;
        ViewMipArray Texture1DArray;
        ViewMip Texture2D;
        ViewMipArray Texture2DArray;
        ViewTex3DRtv Texture3D;
    };
};
} // namespace xray::render::rhi
