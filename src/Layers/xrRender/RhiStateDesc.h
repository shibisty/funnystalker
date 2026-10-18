#pragma once
// net857 (G.3 d, doc/architecture_plan.md): описания состояний смешивания, растеризации, глубины/трафарета и
// сэмплера - свои, без d3d11.h. Имена полей и числовые значения перечислений - как у D3D11 (код движка пишет их через
// псевдонимы D3D_* из CommonTypes.h и не меняется; модуль DG переводит в Diligent теми же правилами). Модуль R4
// по-прежнему на типах D3D11; модуль DG (и дальше Linux/WASM) - на этих.
#include <cstdint>

namespace xray::render::rhi
{
using Bool32 = int; // BOOL D3D11 (TRUE/FALSE)

enum Blend : int
{
    BLEND_ZERO = 1,
    BLEND_ONE = 2,
    BLEND_SRC_COLOR = 3,
    BLEND_INV_SRC_COLOR = 4,
    BLEND_SRC_ALPHA = 5,
    BLEND_INV_SRC_ALPHA = 6,
    BLEND_DEST_ALPHA = 7,
    BLEND_INV_DEST_ALPHA = 8,
    BLEND_DEST_COLOR = 9,
    BLEND_INV_DEST_COLOR = 10,
    BLEND_SRC_ALPHA_SAT = 11,
    BLEND_BLEND_FACTOR = 14,
    BLEND_INV_BLEND_FACTOR = 15,
    BLEND_SRC1_COLOR = 16,
    BLEND_INV_SRC1_COLOR = 17,
    BLEND_SRC1_ALPHA = 18,
    BLEND_INV_SRC1_ALPHA = 19
};

enum BlendOp : int
{
    BLEND_OP_ADD = 1,
    BLEND_OP_SUBTRACT = 2,
    BLEND_OP_REV_SUBTRACT = 3,
    BLEND_OP_MIN = 4,
    BLEND_OP_MAX = 5
};

enum ColorWriteEnable : int
{
    COLOR_WRITE_ENABLE_RED = 1,
    COLOR_WRITE_ENABLE_GREEN = 2,
    COLOR_WRITE_ENABLE_BLUE = 4,
    COLOR_WRITE_ENABLE_ALPHA = 8,
    COLOR_WRITE_ENABLE_ALL = 15
};

struct RenderTargetBlendDesc
{
    Bool32 BlendEnable;
    Blend SrcBlend;
    Blend DestBlend;
    rhi::BlendOp BlendOp;
    Blend SrcBlendAlpha;
    Blend DestBlendAlpha;
    rhi::BlendOp BlendOpAlpha;
    std::uint8_t RenderTargetWriteMask;
};

struct BlendDesc
{
    Bool32 AlphaToCoverageEnable;
    Bool32 IndependentBlendEnable;
    RenderTargetBlendDesc RenderTarget[8];
};

enum FillMode : int
{
    FILL_WIREFRAME = 2,
    FILL_SOLID = 3
};

enum CullMode : int
{
    CULL_NONE = 1,
    CULL_FRONT = 2,
    CULL_BACK = 3
};

struct RasterizerDesc
{
    rhi::FillMode FillMode;
    rhi::CullMode CullMode;
    Bool32 FrontCounterClockwise;
    int DepthBias;
    float DepthBiasClamp;
    float SlopeScaledDepthBias;
    Bool32 DepthClipEnable;
    Bool32 ScissorEnable;
    Bool32 MultisampleEnable;
    Bool32 AntialiasedLineEnable;
};

enum ComparisonFunc : int
{
    COMPARISON_NEVER = 1,
    COMPARISON_LESS = 2,
    COMPARISON_EQUAL = 3,
    COMPARISON_LESS_EQUAL = 4,
    COMPARISON_GREATER = 5,
    COMPARISON_NOT_EQUAL = 6,
    COMPARISON_GREATER_EQUAL = 7,
    COMPARISON_ALWAYS = 8
};

enum DepthWriteMask : int
{
    DEPTH_WRITE_MASK_ZERO = 0,
    DEPTH_WRITE_MASK_ALL = 1
};

enum StencilOp : int
{
    STENCIL_OP_KEEP = 1,
    STENCIL_OP_ZERO = 2,
    STENCIL_OP_REPLACE = 3,
    STENCIL_OP_INCR_SAT = 4,
    STENCIL_OP_DECR_SAT = 5,
    STENCIL_OP_INVERT = 6,
    STENCIL_OP_INCR = 7,
    STENCIL_OP_DECR = 8
};

struct DepthStencilOpDesc
{
    StencilOp StencilFailOp;
    StencilOp StencilDepthFailOp;
    StencilOp StencilPassOp;
    ComparisonFunc StencilFunc;
};

struct DepthStencilDesc
{
    Bool32 DepthEnable;
    rhi::DepthWriteMask DepthWriteMask;
    ComparisonFunc DepthFunc;
    Bool32 StencilEnable;
    std::uint8_t StencilReadMask;
    std::uint8_t StencilWriteMask;
    DepthStencilOpDesc FrontFace;
    DepthStencilOpDesc BackFace;
};

// фильтр - битовое поле D3D11: бит 0 - мип линейный, 2 - увеличение, 4 - уменьшение, 0x40 - анизотропия,
// биты 7-8 - сведение (0 обычное, 1 сравнение, 2 минимум, 3 максимум)
enum Filter : int
{
    FILTER_MIN_MAG_MIP_POINT = 0x00,
    FILTER_MIN_MAG_POINT_MIP_LINEAR = 0x01,
    FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT = 0x04,
    FILTER_MIN_POINT_MAG_MIP_LINEAR = 0x05,
    FILTER_MIN_LINEAR_MAG_MIP_POINT = 0x10,
    FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR = 0x11,
    FILTER_MIN_MAG_LINEAR_MIP_POINT = 0x14,
    FILTER_MIN_MAG_MIP_LINEAR = 0x15,
    FILTER_ANISOTROPIC = 0x55,
    FILTER_COMPARISON_MIN_MAG_MIP_POINT = 0x80,
    FILTER_COMPARISON_MIN_MAG_POINT_MIP_LINEAR = 0x81,
    FILTER_COMPARISON_MIN_POINT_MAG_LINEAR_MIP_POINT = 0x84,
    FILTER_COMPARISON_MIN_POINT_MAG_MIP_LINEAR = 0x85,
    FILTER_COMPARISON_MIN_LINEAR_MAG_MIP_POINT = 0x90,
    FILTER_COMPARISON_MIN_LINEAR_MAG_POINT_MIP_LINEAR = 0x91,
    FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT = 0x94,
    FILTER_COMPARISON_MIN_MAG_MIP_LINEAR = 0x95,
    FILTER_COMPARISON_ANISOTROPIC = 0xd5
};

enum TextureAddressMode : int
{
    TEXTURE_ADDRESS_WRAP = 1,
    TEXTURE_ADDRESS_MIRROR = 2,
    TEXTURE_ADDRESS_CLAMP = 3,
    TEXTURE_ADDRESS_BORDER = 4,
    TEXTURE_ADDRESS_MIRROR_ONCE = 5
};

struct SamplerDesc
{
    rhi::Filter Filter;
    TextureAddressMode AddressU;
    TextureAddressMode AddressV;
    TextureAddressMode AddressW;
    float MipLODBias;
    unsigned MaxAnisotropy;
    rhi::ComparisonFunc ComparisonFunc;
    float BorderColor[4];
    float MinLOD;
    float MaxLOD;
};

constexpr int COMMONSHADER_SAMPLER_SLOT_COUNT = 16;
constexpr float FLOAT32_MAX = 3.402823466e+38f;
} // namespace xray::render::rhi
