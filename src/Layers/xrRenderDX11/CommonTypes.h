#pragma once
#include "Layers/xrRenderDX11/RhiTypes.h" // net840

namespace xray::render::RENDER_NAMESPACE
{
class dx11State;

#ifdef XR_RENDER_DG
using D3D_SAMPLER_DESC = rhi::SamplerDesc; // net857
#else
using D3D_SAMPLER_DESC              = D3D11_SAMPLER_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_RASTERIZER_DESC = rhi::RasterizerDesc; // net857
#else
using D3D_RASTERIZER_DESC           = D3D11_RASTERIZER_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_DEPTH_STENCIL_DESC = rhi::DepthStencilDesc; // net857
#else
using D3D_DEPTH_STENCIL_DESC        = D3D11_DEPTH_STENCIL_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_BLEND_DESC = rhi::BlendDesc; // net857
#else
using D3D_BLEND_DESC                = D3D11_BLEND_DESC;
#endif

#ifdef XR_RENDER_DG
using D3D_SUBRESOURCE_DATA = rhi::SubresourceData; // net858
#else
using D3D_SUBRESOURCE_DATA          = D3D11_SUBRESOURCE_DATA;
#endif

#ifdef XR_RENDER_DG
using D3D_TEXTURE1D_DESC = rhi::Texture1DDesc; // net858
#else
using D3D_TEXTURE1D_DESC            = D3D11_TEXTURE1D_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_TEXTURE2D_DESC = rhi::Texture2DDesc; // net858
#else
using D3D_TEXTURE2D_DESC            = D3D11_TEXTURE2D_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_TEXTURE3D_DESC = rhi::Texture3DDesc; // net858
#else
using D3D_TEXTURE3D_DESC            = D3D11_TEXTURE3D_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_BUFFER_DESC = rhi::BufferDesc; // net858
#else
using D3D_BUFFER_DESC               = D3D11_BUFFER_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_QUERY_DESC = rhi::QueryDesc; // net860
#else
using D3D_QUERY_DESC                = D3D11_QUERY_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_SHADER_RESOURCE_VIEW_DESC = rhi::ShaderResourceViewDesc; // net858
#else
using D3D_SHADER_RESOURCE_VIEW_DESC = D3D11_SHADER_RESOURCE_VIEW_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_RENDER_TARGET_VIEW_DESC = rhi::RenderTargetViewDesc; // net858
#else
using D3D_RENDER_TARGET_VIEW_DESC   = D3D11_RENDER_TARGET_VIEW_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_DEPTH_STENCIL_VIEW_DESC = rhi::DepthStencilViewDesc; // net858
#else
using D3D_DEPTH_STENCIL_VIEW_DESC   = D3D11_DEPTH_STENCIL_VIEW_DESC;
#endif
#ifdef XR_RENDER_DG
using D3D_MAPPED_TEXTURE2D = rhi::MappedSubresource; // net858
#else
using D3D_MAPPED_TEXTURE2D          = D3D11_MAPPED_SUBRESOURCE;
#endif
#ifdef XR_RENDER_DG
using D3D_MAPPED_TEXTURE3D = rhi::MappedSubresource; // net858
#else
using D3D_MAPPED_TEXTURE3D          = D3D11_MAPPED_SUBRESOURCE;
#endif
#ifdef XR_RENDER_DG
using D3D_INPUT_ELEMENT_DESC = rhi::InputElementDesc; // net860
#else
using D3D_INPUT_ELEMENT_DESC        = D3D11_INPUT_ELEMENT_DESC;
#endif

// net858: псевдонимы, которых не было (код движка писал D3D11_* напрямую)
#ifdef XR_RENDER_DG
using D3D_UNORDERED_ACCESS_VIEW_DESC = rhi::UnorderedAccessViewDesc;
using D3D_BOX = rhi::Box;
using D3D_MAPPED_SUBRESOURCE = rhi::MappedSubresource;
// D3D_SRV_DIMENSION_* - имена d3dcommon.h (вне пространства имён); здесь - свои, с теми же значениями
using D3D_SRV_DIMENSION = rhi::SrvDimension;
constexpr auto D3D_SRV_DIMENSION_UNKNOWN = rhi::SRV_DIMENSION_UNKNOWN;
constexpr auto D3D_SRV_DIMENSION_BUFFER = rhi::SRV_DIMENSION_BUFFER;
constexpr auto D3D_SRV_DIMENSION_TEXTURE1D = rhi::SRV_DIMENSION_TEXTURE1D;
constexpr auto D3D_SRV_DIMENSION_TEXTURE1DARRAY = rhi::SRV_DIMENSION_TEXTURE1DARRAY;
constexpr auto D3D_SRV_DIMENSION_TEXTURE2D = rhi::SRV_DIMENSION_TEXTURE2D;
constexpr auto D3D_SRV_DIMENSION_TEXTURE2DARRAY = rhi::SRV_DIMENSION_TEXTURE2DARRAY;
constexpr auto D3D_SRV_DIMENSION_TEXTURE2DMS = rhi::SRV_DIMENSION_TEXTURE2DMS;
constexpr auto D3D_SRV_DIMENSION_TEXTURE2DMSARRAY = rhi::SRV_DIMENSION_TEXTURE2DMSARRAY;
constexpr auto D3D_SRV_DIMENSION_TEXTURE3D = rhi::SRV_DIMENSION_TEXTURE3D;
constexpr auto D3D_SRV_DIMENSION_TEXTURECUBE = rhi::SRV_DIMENSION_TEXTURECUBE;
constexpr auto D3D_SRV_DIMENSION_TEXTURECUBEARRAY = rhi::SRV_DIMENSION_TEXTURECUBEARRAY;
constexpr auto D3D_SRV_DIMENSION_BUFFEREX = rhi::SRV_DIMENSION_BUFFEREX;
constexpr auto D3D_DSV_READ_ONLY_DEPTH = rhi::DSV_READ_ONLY_DEPTH;
constexpr auto D3D_DSV_READ_ONLY_STENCIL = rhi::DSV_READ_ONLY_STENCIL;
#else
using D3D_UNORDERED_ACCESS_VIEW_DESC = D3D11_UNORDERED_ACCESS_VIEW_DESC;
using D3D_BOX = D3D11_BOX;
using D3D_MAPPED_SUBRESOURCE = D3D11_MAPPED_SUBRESOURCE;
constexpr auto D3D_DSV_READ_ONLY_DEPTH = D3D11_DSV_READ_ONLY_DEPTH;
constexpr auto D3D_DSV_READ_ONLY_STENCIL = D3D11_DSV_READ_ONLY_STENCIL;
#endif

#ifdef XR_RENDER_DG
using D3D_RECT = rhi::Rect; // net860
#else
using D3D_RECT                      = D3D11_RECT;
#endif

// net840: прежние имена - для модуля R4; общий код пишет rhi::*
using ID3DRasterizerState           = rhi::RasterizerState;
using ID3DDepthStencilState         = rhi::DepthStencilState;
using ID3DBlendState                = rhi::BlendState;
using ID3DSamplerState              = rhi::SamplerState;
using ID3DBuffer                    = rhi::Buffer;
using ID3DVertexBuffer              = rhi::Buffer;
using ID3DIndexBuffer               = rhi::Buffer;
using ID3DInputLayout               = rhi::InputLayout;
using ID3DVertexShader              = rhi::VertexShader;
using ID3DGeometryShader            = rhi::GeometryShader;
using ID3DPixelShader               = rhi::PixelShader;
using ID3DTexture1D                 = rhi::Texture1D;
using ID3DTexture2D                 = rhi::Texture2D;
using ID3DTexture3D                 = rhi::Texture3D;
using ID3DBaseTexture               = rhi::Texture;
using ID3DResource                  = rhi::Resource;
using ID3DRenderTargetView          = rhi::RTV;
using ID3DDepthStencilView          = rhi::DSV;
using ID3DShaderResourceView        = rhi::SRV;
using ID3DQuery                     = rhi::Query;
using ID3DDevice                    = rhi::Device;
using ID3DDeviceContext             = rhi::Context;

#ifdef XR_RENDER_DG
constexpr auto D3D_COMMONSHADER_SAMPLER_SLOT_COUNT = rhi::COMMONSHADER_SAMPLER_SLOT_COUNT; // net857
#else
constexpr auto D3D_COMMONSHADER_SAMPLER_SLOT_COUNT = D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_REQ_TEXTURE2D_U_OR_V_DIMENSION = rhi::REQ_TEXTURE2D_U_OR_V_DIMENSION; // net860
#else
constexpr auto D3D_REQ_TEXTURE2D_U_OR_V_DIMENSION = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_STANDARD_MULTISAMPLE_PATTERN = rhi::STANDARD_MULTISAMPLE_PATTERN; // net860
#else
constexpr auto D3D_STANDARD_MULTISAMPLE_PATTERN = D3D11_STANDARD_MULTISAMPLE_PATTERN;
#endif

#ifdef XR_RENDER_DG
using D3D_USAGE = rhi::Usage; // net858
#else
using          D3D_USAGE                        = D3D11_USAGE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_USAGE_DEFAULT = rhi::USAGE_DEFAULT; // net858
#else
constexpr auto D3D_USAGE_DEFAULT                = D3D11_USAGE_DEFAULT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_USAGE_DYNAMIC = rhi::USAGE_DYNAMIC; // net858
#else
constexpr auto D3D_USAGE_DYNAMIC                = D3D11_USAGE_DYNAMIC;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_USAGE_STAGING = rhi::USAGE_STAGING; // net858
#else
constexpr auto D3D_USAGE_STAGING                = D3D11_USAGE_STAGING;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_USAGE_IMMUTABLE = rhi::USAGE_IMMUTABLE; // net858
#else
constexpr auto D3D_USAGE_IMMUTABLE              = D3D11_USAGE_IMMUTABLE;
#endif

#ifdef XR_RENDER_DG
using D3D_CULL_MODE = rhi::CullMode; // net857
#else
using          D3D_CULL_MODE                    = D3D11_CULL_MODE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_CULL_NONE = rhi::CULL_NONE; // net857
#else
constexpr auto D3D_CULL_NONE                    = D3D11_CULL_NONE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_CULL_FRONT = rhi::CULL_FRONT; // net857
#else
constexpr auto D3D_CULL_FRONT                   = D3D11_CULL_FRONT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_CULL_BACK = rhi::CULL_BACK; // net857
#else
constexpr auto D3D_CULL_BACK                    = D3D11_CULL_BACK;
#endif

#ifndef XR_RENDER_DG // net862 (G.3 e): устройство - у бэкенда
constexpr auto D3D_CREATE_DEVICE_DEBUG          = D3D11_CREATE_DEVICE_DEBUG;
#endif

#ifdef XR_RENDER_DG
using D3D_COMPARISON_FUNC = rhi::ComparisonFunc; // net857
#else
using          D3D_COMPARISON_FUNC              = D3D11_COMPARISON_FUNC;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COMPARISON_NEVER = rhi::COMPARISON_NEVER; // net857
#else
constexpr auto D3D_COMPARISON_NEVER             = D3D11_COMPARISON_NEVER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COMPARISON_LESS = rhi::COMPARISON_LESS; // net857
#else
constexpr auto D3D_COMPARISON_LESS              = D3D11_COMPARISON_LESS;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COMPARISON_EQUAL = rhi::COMPARISON_EQUAL; // net857
#else
constexpr auto D3D_COMPARISON_EQUAL             = D3D11_COMPARISON_EQUAL;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COMPARISON_LESS_EQUAL = rhi::COMPARISON_LESS_EQUAL; // net857
#else
constexpr auto D3D_COMPARISON_LESS_EQUAL        = D3D11_COMPARISON_LESS_EQUAL;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COMPARISON_GREATER = rhi::COMPARISON_GREATER; // net857
#else
constexpr auto D3D_COMPARISON_GREATER           = D3D11_COMPARISON_GREATER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COMPARISON_NOT_EQUAL = rhi::COMPARISON_NOT_EQUAL; // net857
#else
constexpr auto D3D_COMPARISON_NOT_EQUAL         = D3D11_COMPARISON_NOT_EQUAL;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COMPARISON_GREATER_EQUAL = rhi::COMPARISON_GREATER_EQUAL; // net857
#else
constexpr auto D3D_COMPARISON_GREATER_EQUAL     = D3D11_COMPARISON_GREATER_EQUAL;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COMPARISON_ALWAYS = rhi::COMPARISON_ALWAYS; // net857
#else
constexpr auto D3D_COMPARISON_ALWAYS            = D3D11_COMPARISON_ALWAYS;
#endif

#ifdef XR_RENDER_DG
using D3D_STENCIL_OP = rhi::StencilOp; // net857
#else
using          D3D_STENCIL_OP                   = D3D11_STENCIL_OP;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_STENCIL_OP_KEEP = rhi::STENCIL_OP_KEEP; // net857
#else
constexpr auto D3D_STENCIL_OP_KEEP              = D3D11_STENCIL_OP_KEEP;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_STENCIL_OP_ZERO = rhi::STENCIL_OP_ZERO; // net857
#else
constexpr auto D3D_STENCIL_OP_ZERO              = D3D11_STENCIL_OP_ZERO;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_STENCIL_OP_REPLACE = rhi::STENCIL_OP_REPLACE; // net857
#else
constexpr auto D3D_STENCIL_OP_REPLACE           = D3D11_STENCIL_OP_REPLACE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_STENCIL_OP_INCR_SAT = rhi::STENCIL_OP_INCR_SAT; // net857
#else
constexpr auto D3D_STENCIL_OP_INCR_SAT          = D3D11_STENCIL_OP_INCR_SAT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_STENCIL_OP_DECR_SAT = rhi::STENCIL_OP_DECR_SAT; // net857
#else
constexpr auto D3D_STENCIL_OP_DECR_SAT          = D3D11_STENCIL_OP_DECR_SAT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_STENCIL_OP_INVERT = rhi::STENCIL_OP_INVERT; // net857
#else
constexpr auto D3D_STENCIL_OP_INVERT            = D3D11_STENCIL_OP_INVERT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_STENCIL_OP_INCR = rhi::STENCIL_OP_INCR; // net857
#else
constexpr auto D3D_STENCIL_OP_INCR              = D3D11_STENCIL_OP_INCR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_STENCIL_OP_DECR = rhi::STENCIL_OP_DECR; // net857
#else
constexpr auto D3D_STENCIL_OP_DECR              = D3D11_STENCIL_OP_DECR;
#endif

#ifdef XR_RENDER_DG
using D3D_BLEND = rhi::Blend; // net857
#else
using          D3D_BLEND                        = D3D11_BLEND;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_ZERO = rhi::BLEND_ZERO; // net857
#else
constexpr auto D3D_BLEND_ZERO                   = D3D11_BLEND_ZERO;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_ONE = rhi::BLEND_ONE; // net857
#else
constexpr auto D3D_BLEND_ONE                    = D3D11_BLEND_ONE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_SRC_COLOR = rhi::BLEND_SRC_COLOR; // net857
#else
constexpr auto D3D_BLEND_SRC_COLOR              = D3D11_BLEND_SRC_COLOR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_INV_SRC_COLOR = rhi::BLEND_INV_SRC_COLOR; // net857
#else
constexpr auto D3D_BLEND_INV_SRC_COLOR          = D3D11_BLEND_INV_SRC_COLOR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_SRC_ALPHA = rhi::BLEND_SRC_ALPHA; // net857
#else
constexpr auto D3D_BLEND_SRC_ALPHA              = D3D11_BLEND_SRC_ALPHA;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_INV_SRC_ALPHA = rhi::BLEND_INV_SRC_ALPHA; // net857
#else
constexpr auto D3D_BLEND_INV_SRC_ALPHA          = D3D11_BLEND_INV_SRC_ALPHA;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_DEST_ALPHA = rhi::BLEND_DEST_ALPHA; // net857
#else
constexpr auto D3D_BLEND_DEST_ALPHA             = D3D11_BLEND_DEST_ALPHA;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_INV_DEST_ALPHA = rhi::BLEND_INV_DEST_ALPHA; // net857
#else
constexpr auto D3D_BLEND_INV_DEST_ALPHA         = D3D11_BLEND_INV_DEST_ALPHA;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_DEST_COLOR = rhi::BLEND_DEST_COLOR; // net857
#else
constexpr auto D3D_BLEND_DEST_COLOR             = D3D11_BLEND_DEST_COLOR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_INV_DEST_COLOR = rhi::BLEND_INV_DEST_COLOR; // net857
#else
constexpr auto D3D_BLEND_INV_DEST_COLOR         = D3D11_BLEND_INV_DEST_COLOR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_SRC_ALPHA_SAT = rhi::BLEND_SRC_ALPHA_SAT; // net857
#else
constexpr auto D3D_BLEND_SRC_ALPHA_SAT          = D3D11_BLEND_SRC_ALPHA_SAT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_BLEND_FACTOR = rhi::BLEND_BLEND_FACTOR; // net857
#else
constexpr auto D3D_BLEND_BLEND_FACTOR           = D3D11_BLEND_BLEND_FACTOR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_INV_BLEND_FACTOR = rhi::BLEND_INV_BLEND_FACTOR; // net857
#else
constexpr auto D3D_BLEND_INV_BLEND_FACTOR       = D3D11_BLEND_INV_BLEND_FACTOR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_SRC1_COLOR = rhi::BLEND_SRC1_COLOR; // net857
#else
constexpr auto D3D_BLEND_SRC1_COLOR             = D3D11_BLEND_SRC1_COLOR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_INV_SRC1_COLOR = rhi::BLEND_INV_SRC1_COLOR; // net857
#else
constexpr auto D3D_BLEND_INV_SRC1_COLOR         = D3D11_BLEND_INV_SRC1_COLOR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_SRC1_ALPHA = rhi::BLEND_SRC1_ALPHA; // net857
#else
constexpr auto D3D_BLEND_SRC1_ALPHA             = D3D11_BLEND_SRC1_ALPHA;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_INV_SRC1_ALPHA = rhi::BLEND_INV_SRC1_ALPHA; // net857
#else
constexpr auto D3D_BLEND_INV_SRC1_ALPHA         = D3D11_BLEND_INV_SRC1_ALPHA;
#endif

#ifdef XR_RENDER_DG
using D3D_BLEND_OP = rhi::BlendOp; // net857
#else
using          D3D_BLEND_OP                     = D3D11_BLEND_OP;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_OP_ADD = rhi::BLEND_OP_ADD; // net857
#else
constexpr auto D3D_BLEND_OP_ADD                 = D3D11_BLEND_OP_ADD;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_OP_SUBTRACT = rhi::BLEND_OP_SUBTRACT; // net857
#else
constexpr auto D3D_BLEND_OP_SUBTRACT            = D3D11_BLEND_OP_SUBTRACT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_OP_REV_SUBTRACT = rhi::BLEND_OP_REV_SUBTRACT; // net857
#else
constexpr auto D3D_BLEND_OP_REV_SUBTRACT        = D3D11_BLEND_OP_REV_SUBTRACT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_OP_MIN = rhi::BLEND_OP_MIN; // net857
#else
constexpr auto D3D_BLEND_OP_MIN                 = D3D11_BLEND_OP_MIN;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BLEND_OP_MAX = rhi::BLEND_OP_MAX; // net857
#else
constexpr auto D3D_BLEND_OP_MAX                 = D3D11_BLEND_OP_MAX;
#endif

#ifdef XR_RENDER_DG
using D3D_TEXTURE_ADDRESS_MODE = rhi::TextureAddressMode; // net857
#else
using          D3D_TEXTURE_ADDRESS_MODE         = D3D11_TEXTURE_ADDRESS_MODE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_TEXTURE_ADDRESS_WRAP = rhi::TEXTURE_ADDRESS_WRAP; // net857
#else
constexpr auto D3D_TEXTURE_ADDRESS_WRAP         = D3D11_TEXTURE_ADDRESS_WRAP;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_TEXTURE_ADDRESS_MIRROR = rhi::TEXTURE_ADDRESS_MIRROR; // net857
#else
constexpr auto D3D_TEXTURE_ADDRESS_MIRROR       = D3D11_TEXTURE_ADDRESS_MIRROR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_TEXTURE_ADDRESS_CLAMP = rhi::TEXTURE_ADDRESS_CLAMP; // net857
#else
constexpr auto D3D_TEXTURE_ADDRESS_CLAMP        = D3D11_TEXTURE_ADDRESS_CLAMP;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_TEXTURE_ADDRESS_BORDER = rhi::TEXTURE_ADDRESS_BORDER; // net857
#else
constexpr auto D3D_TEXTURE_ADDRESS_BORDER       = D3D11_TEXTURE_ADDRESS_BORDER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_TEXTURE_ADDRESS_MIRROR_ONCE = rhi::TEXTURE_ADDRESS_MIRROR_ONCE; // net857
#else
constexpr auto D3D_TEXTURE_ADDRESS_MIRROR_ONCE  = D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_DEPTH_WRITE_MASK_ALL = rhi::DEPTH_WRITE_MASK_ALL; // net857
#else
constexpr auto D3D_DEPTH_WRITE_MASK_ALL         = D3D11_DEPTH_WRITE_MASK_ALL;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_DEPTH_WRITE_MASK_ZERO = rhi::DEPTH_WRITE_MASK_ZERO; // net857
#else
constexpr auto D3D_DEPTH_WRITE_MASK_ZERO        = D3D11_DEPTH_WRITE_MASK_ZERO;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_COLOR_WRITE_ENABLE_ALL = rhi::COLOR_WRITE_ENABLE_ALL; // net857
#else
constexpr auto D3D_COLOR_WRITE_ENABLE_ALL       = D3D11_COLOR_WRITE_ENABLE_ALL;
#endif

#ifdef XR_RENDER_DG
using D3D_FILTER = rhi::Filter; // net857
#else
using          D3D_FILTER                       = D3D11_FILTER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FILTER_ANISOTROPIC = rhi::FILTER_ANISOTROPIC; // net857
#else
constexpr auto D3D_FILTER_ANISOTROPIC           = D3D11_FILTER_ANISOTROPIC;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FILTER_MIN_MAG_MIP_LINEAR = rhi::FILTER_MIN_MAG_MIP_LINEAR; // net857
#else
constexpr auto D3D_FILTER_MIN_MAG_MIP_LINEAR    = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FILTER_COMPARISON_ANISOTROPIC = rhi::FILTER_COMPARISON_ANISOTROPIC; // net857
#else
constexpr auto D3D_FILTER_COMPARISON_ANISOTROPIC = D3D11_FILTER_COMPARISON_ANISOTROPIC;
#endif

#ifdef XR_RENDER_DG
using D3D_FILL_MODE = rhi::FillMode; // net857
#else
using          D3D_FILL_MODE                    = D3D11_FILL_MODE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FILL_SOLID = rhi::FILL_SOLID; // net857
#else
constexpr auto D3D_FILL_SOLID                   = D3D11_FILL_SOLID;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FILL_WIREFRAME = rhi::FILL_WIREFRAME; // net857
#else
constexpr auto D3D_FILL_WIREFRAME               = D3D11_FILL_WIREFRAME;
#endif

#ifdef XR_RENDER_DG
using D3D_FORMAT_SUPPORT = rhi::FormatSupport; // net860
#else
using          D3D_FORMAT_SUPPORT               = D3D11_FORMAT_SUPPORT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FORMAT_SUPPORT_TEXTURE2D = rhi::FORMAT_SUPPORT_TEXTURE2D; // net860
#else
constexpr auto D3D_FORMAT_SUPPORT_TEXTURE2D     = D3D11_FORMAT_SUPPORT_TEXTURE2D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FORMAT_SUPPORT_RENDER_TARGET = rhi::FORMAT_SUPPORT_RENDER_TARGET; // net860
#else
constexpr auto D3D_FORMAT_SUPPORT_RENDER_TARGET = D3D11_FORMAT_SUPPORT_RENDER_TARGET;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FORMAT_SUPPORT_DEPTH_STENCIL = rhi::FORMAT_SUPPORT_DEPTH_STENCIL; // net860
#else
constexpr auto D3D_FORMAT_SUPPORT_DEPTH_STENCIL = D3D11_FORMAT_SUPPORT_DEPTH_STENCIL;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FORMAT_SUPPORT_DISPLAY = rhi::FORMAT_SUPPORT_DISPLAY; // net860
#else
constexpr auto D3D_FORMAT_SUPPORT_DISPLAY       = D3D11_FORMAT_SUPPORT_DISPLAY;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW = rhi::FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW; // net860
#else
constexpr auto D3D_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW = D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_INPUT_PER_VERTEX_DATA = rhi::INPUT_PER_VERTEX_DATA; // net860
#else
constexpr auto D3D_INPUT_PER_VERTEX_DATA        = D3D11_INPUT_PER_VERTEX_DATA;
#endif

#ifdef XR_RENDER_DG
using D3D_BIND_FLAG = rhi::BindFlag; // net858
#else
using          D3D_BIND_FLAG                    = D3D11_BIND_FLAG;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BIND_INDEX_BUFFER = rhi::BIND_INDEX_BUFFER; // net858
#else
constexpr auto D3D_BIND_INDEX_BUFFER            = D3D11_BIND_INDEX_BUFFER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BIND_VERTEX_BUFFER = rhi::BIND_VERTEX_BUFFER; // net858
#else
constexpr auto D3D_BIND_VERTEX_BUFFER           = D3D11_BIND_VERTEX_BUFFER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BIND_CONSTANT_BUFFER = rhi::BIND_CONSTANT_BUFFER; // net858
#else
constexpr auto D3D_BIND_CONSTANT_BUFFER         = D3D11_BIND_CONSTANT_BUFFER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BIND_SHADER_RESOURCE = rhi::BIND_SHADER_RESOURCE; // net858
#else
constexpr auto D3D_BIND_SHADER_RESOURCE         = D3D11_BIND_SHADER_RESOURCE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BIND_DEPTH_STENCIL = rhi::BIND_DEPTH_STENCIL; // net858
#else
constexpr auto D3D_BIND_DEPTH_STENCIL           = D3D11_BIND_DEPTH_STENCIL;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BIND_STREAM_OUTPUT = rhi::BIND_STREAM_OUTPUT; // net858
#else
constexpr auto D3D_BIND_STREAM_OUTPUT           = D3D11_BIND_STREAM_OUTPUT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BIND_RENDER_TARGET = rhi::BIND_RENDER_TARGET; // net858
#else
constexpr auto D3D_BIND_RENDER_TARGET           = D3D11_BIND_RENDER_TARGET;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_BIND_UNORDERED_ACCESS = rhi::BIND_UNORDERED_ACCESS; // net858
#else
constexpr auto D3D_BIND_UNORDERED_ACCESS        = D3D11_BIND_UNORDERED_ACCESS;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_CPU_ACCESS_WRITE = rhi::CPU_ACCESS_WRITE; // net858
#else
constexpr auto D3D_CPU_ACCESS_WRITE             = D3D11_CPU_ACCESS_WRITE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_CPU_ACCESS_READ = rhi::CPU_ACCESS_READ; // net858
#else
constexpr auto D3D_CPU_ACCESS_READ              = D3D11_CPU_ACCESS_READ;
#endif

#ifdef XR_RENDER_DG
using D3D_MAP = rhi::Map; // net858
#else
using          D3D_MAP                          = D3D11_MAP;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_MAP_READ = rhi::MAP_READ; // net858
#else
constexpr auto D3D_MAP_READ                     = D3D11_MAP_READ;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_MAP_WRITE = rhi::MAP_WRITE; // net858
#else
constexpr auto D3D_MAP_WRITE                    = D3D11_MAP_WRITE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_MAP_READ_WRITE = rhi::MAP_READ_WRITE; // net858
#else
constexpr auto D3D_MAP_READ_WRITE               = D3D11_MAP_READ_WRITE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_MAP_WRITE_DISCARD = rhi::MAP_WRITE_DISCARD; // net858
#else
constexpr auto D3D_MAP_WRITE_DISCARD            = D3D11_MAP_WRITE_DISCARD;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_MAP_WRITE_NO_OVERWRITE = rhi::MAP_WRITE_NO_OVERWRITE; // net858
#else
constexpr auto D3D_MAP_WRITE_NO_OVERWRITE       = D3D11_MAP_WRITE_NO_OVERWRITE;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_GENERATE_MIPS = rhi::RESOURCE_MISC_GENERATE_MIPS; // net858
#else
constexpr auto D3D_RESOURCE_MISC_GENERATE_MIPS  = D3D11_RESOURCE_MISC_GENERATE_MIPS;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_SHARED = rhi::RESOURCE_MISC_SHARED; // net858
#else
constexpr auto D3D_RESOURCE_MISC_SHARED         = D3D11_RESOURCE_MISC_SHARED;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_TEXTURECUBE = rhi::RESOURCE_MISC_TEXTURECUBE; // net858
#else
constexpr auto D3D_RESOURCE_MISC_TEXTURECUBE    = D3D11_RESOURCE_MISC_TEXTURECUBE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_DRAWINDIRECT_ARGS = rhi::RESOURCE_MISC_DRAWINDIRECT_ARGS; // net858
#else
constexpr auto D3D_RESOURCE_MISC_DRAWINDIRECT_ARGS = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS = rhi::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS; // net858
#else
constexpr auto D3D_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_BUFFER_STRUCTURED = rhi::RESOURCE_MISC_BUFFER_STRUCTURED; // net858
#else
constexpr auto D3D_RESOURCE_MISC_BUFFER_STRUCTURED = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_RESOURCE_CLAMP = rhi::RESOURCE_MISC_RESOURCE_CLAMP; // net858
#else
constexpr auto D3D_RESOURCE_MISC_RESOURCE_CLAMP = D3D11_RESOURCE_MISC_RESOURCE_CLAMP;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_SHARED_KEYEDMUTEX = rhi::RESOURCE_MISC_SHARED_KEYEDMUTEX; // net858
#else
constexpr auto D3D_RESOURCE_MISC_SHARED_KEYEDMUTEX = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_MISC_GDI_COMPATIBLE = rhi::RESOURCE_MISC_GDI_COMPATIBLE; // net858
#else
constexpr auto D3D_RESOURCE_MISC_GDI_COMPATIBLE = D3D11_RESOURCE_MISC_GDI_COMPATIBLE;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_CLEAR_DEPTH = rhi::CLEAR_DEPTH; // net860
#else
constexpr auto D3D_CLEAR_DEPTH                  = D3D11_CLEAR_DEPTH;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_CLEAR_STENCIL = rhi::CLEAR_STENCIL; // net860
#else
constexpr auto D3D_CLEAR_STENCIL                = D3D11_CLEAR_STENCIL;
#endif

#ifdef XR_RENDER_DG
using D3D_QUERY = rhi::QueryType; // net860
#else
using          D3D_QUERY                        = D3D11_QUERY;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_EVENT = rhi::QUERY_EVENT; // net860
#else
constexpr auto D3D_QUERY_EVENT                  = D3D11_QUERY_EVENT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_OCCLUSION = rhi::QUERY_OCCLUSION; // net860
#else
constexpr auto D3D_QUERY_OCCLUSION              = D3D11_QUERY_OCCLUSION;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_TIMESTAMP = rhi::QUERY_TIMESTAMP; // net860
#else
constexpr auto D3D_QUERY_TIMESTAMP              = D3D11_QUERY_TIMESTAMP;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_TIMESTAMP_DISJOINT = rhi::QUERY_TIMESTAMP_DISJOINT; // net860
#else
constexpr auto D3D_QUERY_TIMESTAMP_DISJOINT     = D3D11_QUERY_TIMESTAMP_DISJOINT;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_PIPELINE_STATISTICS = rhi::QUERY_PIPELINE_STATISTICS; // net860
#else
constexpr auto D3D_QUERY_PIPELINE_STATISTICS    = D3D11_QUERY_PIPELINE_STATISTICS;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_OCCLUSION_PREDICATE = rhi::QUERY_OCCLUSION_PREDICATE; // net860
#else
constexpr auto D3D_QUERY_OCCLUSION_PREDICATE    = D3D11_QUERY_OCCLUSION_PREDICATE;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_STATISTICS = rhi::QUERY_SO_STATISTICS; // net860
#else
constexpr auto D3D_QUERY_SO_STATISTICS          = D3D11_QUERY_SO_STATISTICS;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE = rhi::QUERY_SO_OVERFLOW_PREDICATE; // net860
#else
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE  = D3D11_QUERY_SO_OVERFLOW_PREDICATE;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_STATISTICS_STREAM0 = rhi::QUERY_SO_STATISTICS_STREAM0; // net860
#else
constexpr auto D3D_QUERY_SO_STATISTICS_STREAM0  = D3D11_QUERY_SO_STATISTICS_STREAM0;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE_STREAM0 = rhi::QUERY_SO_OVERFLOW_PREDICATE_STREAM0; // net860
#else
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE_STREAM0 = D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM0;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_STATISTICS_STREAM1 = rhi::QUERY_SO_STATISTICS_STREAM1; // net860
#else
constexpr auto D3D_QUERY_SO_STATISTICS_STREAM1  = D3D11_QUERY_SO_STATISTICS_STREAM1;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE_STREAM1 = rhi::QUERY_SO_OVERFLOW_PREDICATE_STREAM1; // net860
#else
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE_STREAM1 = D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM1;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_STATISTICS_STREAM2 = rhi::QUERY_SO_STATISTICS_STREAM2; // net860
#else
constexpr auto D3D_QUERY_SO_STATISTICS_STREAM2  = D3D11_QUERY_SO_STATISTICS_STREAM2;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE_STREAM2 = rhi::QUERY_SO_OVERFLOW_PREDICATE_STREAM2; // net860
#else
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE_STREAM2 = D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM2;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_STATISTICS_STREAM3 = rhi::QUERY_SO_STATISTICS_STREAM3; // net860
#else
constexpr auto D3D_QUERY_SO_STATISTICS_STREAM3  = D3D11_QUERY_SO_STATISTICS_STREAM3;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE_STREAM3 = rhi::QUERY_SO_OVERFLOW_PREDICATE_STREAM3; // net860
#else
constexpr auto D3D_QUERY_SO_OVERFLOW_PREDICATE_STREAM3 = D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM3;
#endif

#ifdef XR_RENDER_DG
using D3D_RESOURCE_DIMENSION = rhi::ResourceDimension; // net860
#else
using          D3D_RESOURCE_DIMENSION           = D3D11_RESOURCE_DIMENSION;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_DIMENSION_UNKNOWN = rhi::RESOURCE_DIMENSION_UNKNOWN; // net860
#else
constexpr auto D3D_RESOURCE_DIMENSION_UNKNOWN   = D3D11_RESOURCE_DIMENSION_UNKNOWN;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_DIMENSION_BUFFER = rhi::RESOURCE_DIMENSION_BUFFER; // net860
#else
constexpr auto D3D_RESOURCE_DIMENSION_BUFFER    = D3D11_RESOURCE_DIMENSION_BUFFER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_DIMENSION_TEXTURE1D = rhi::RESOURCE_DIMENSION_TEXTURE1D; // net860
#else
constexpr auto D3D_RESOURCE_DIMENSION_TEXTURE1D = D3D11_RESOURCE_DIMENSION_TEXTURE1D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_DIMENSION_TEXTURE2D = rhi::RESOURCE_DIMENSION_TEXTURE2D; // net860
#else
constexpr auto D3D_RESOURCE_DIMENSION_TEXTURE2D = D3D11_RESOURCE_DIMENSION_TEXTURE2D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RESOURCE_DIMENSION_TEXTURE3D = rhi::RESOURCE_DIMENSION_TEXTURE3D; // net860
#else
constexpr auto D3D_RESOURCE_DIMENSION_TEXTURE3D = D3D11_RESOURCE_DIMENSION_TEXTURE3D;
#endif


#ifdef XR_RENDER_DG
using D3D_DSV_DIMENSION = rhi::DsvDimension; // net858
#else
using          D3D_DSV_DIMENSION                = D3D11_DSV_DIMENSION;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_DSV_DIMENSION_UNKNOWN = rhi::DSV_DIMENSION_UNKNOWN; // net858
#else
constexpr auto D3D_DSV_DIMENSION_UNKNOWN        = D3D11_DSV_DIMENSION_UNKNOWN;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_DSV_DIMENSION_TEXTURE1D = rhi::DSV_DIMENSION_TEXTURE1D; // net858
#else
constexpr auto D3D_DSV_DIMENSION_TEXTURE1D      = D3D11_DSV_DIMENSION_TEXTURE1D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_DSV_DIMENSION_TEXTURE1DARRAY = rhi::DSV_DIMENSION_TEXTURE1DARRAY; // net858
#else
constexpr auto D3D_DSV_DIMENSION_TEXTURE1DARRAY = D3D11_DSV_DIMENSION_TEXTURE1DARRAY;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_DSV_DIMENSION_TEXTURE2D = rhi::DSV_DIMENSION_TEXTURE2D; // net858
#else
constexpr auto D3D_DSV_DIMENSION_TEXTURE2D      = D3D11_DSV_DIMENSION_TEXTURE2D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_DSV_DIMENSION_TEXTURE2DARRAY = rhi::DSV_DIMENSION_TEXTURE2DARRAY; // net858
#else
constexpr auto D3D_DSV_DIMENSION_TEXTURE2DARRAY = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
#endif

#ifdef XR_RENDER_DG
using D3D_RTV_DIMENSION = rhi::RtvDimension; // net858
#else
using          D3D_RTV_DIMENSION                = D3D11_RTV_DIMENSION;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_DSV_DIMENSION_TEXTURE2DMS = rhi::DSV_DIMENSION_TEXTURE2DMS; // net858
#else
constexpr auto D3D_DSV_DIMENSION_TEXTURE2DMS    = D3D11_DSV_DIMENSION_TEXTURE2DMS;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_DSV_DIMENSION_TEXTURE2DMSARRAY = rhi::DSV_DIMENSION_TEXTURE2DMSARRAY; // net858
#else
constexpr auto D3D_DSV_DIMENSION_TEXTURE2DMSARRAY = D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_UNKNOWN = rhi::RTV_DIMENSION_UNKNOWN; // net858
#else
constexpr auto D3D_RTV_DIMENSION_UNKNOWN        = D3D11_RTV_DIMENSION_UNKNOWN;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_BUFFER = rhi::RTV_DIMENSION_BUFFER; // net858
#else
constexpr auto D3D_RTV_DIMENSION_BUFFER         = D3D11_RTV_DIMENSION_BUFFER;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_TEXTURE1D = rhi::RTV_DIMENSION_TEXTURE1D; // net858
#else
constexpr auto D3D_RTV_DIMENSION_TEXTURE1D      = D3D11_RTV_DIMENSION_TEXTURE1D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_TEXTURE1DARRAY = rhi::RTV_DIMENSION_TEXTURE1DARRAY; // net858
#else
constexpr auto D3D_RTV_DIMENSION_TEXTURE1DARRAY = D3D11_RTV_DIMENSION_TEXTURE1DARRAY;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_TEXTURE2D = rhi::RTV_DIMENSION_TEXTURE2D; // net858
#else
constexpr auto D3D_RTV_DIMENSION_TEXTURE2D      = D3D11_RTV_DIMENSION_TEXTURE2D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_TEXTURE2DARRAY = rhi::RTV_DIMENSION_TEXTURE2DARRAY; // net858
#else
constexpr auto D3D_RTV_DIMENSION_TEXTURE2DARRAY = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_TEXTURE2DMS = rhi::RTV_DIMENSION_TEXTURE2DMS; // net858
#else
constexpr auto D3D_RTV_DIMENSION_TEXTURE2DMS    = D3D11_RTV_DIMENSION_TEXTURE2DMS;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_TEXTURE2DMSARRAY = rhi::RTV_DIMENSION_TEXTURE2DMSARRAY; // net858
#else
constexpr auto D3D_RTV_DIMENSION_TEXTURE2DMSARRAY = D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY;
#endif

#ifdef XR_RENDER_DG
constexpr auto D3D_RTV_DIMENSION_TEXTURE3D = rhi::RTV_DIMENSION_TEXTURE3D; // net858
#else
constexpr auto D3D_RTV_DIMENSION_TEXTURE3D      = D3D11_RTV_DIMENSION_TEXTURE3D;
#endif

#ifdef XR_RENDER_DG
using D3D_UAV_DIMENSION = rhi::UavDimension; // net858
#else
using          D3D_UAV_DIMENSION                = D3D11_UAV_DIMENSION;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_UAV_DIMENSION_UNKNOWN = rhi::UAV_DIMENSION_UNKNOWN; // net858
#else
constexpr auto D3D_UAV_DIMENSION_UNKNOWN        = D3D11_UAV_DIMENSION_UNKNOWN;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_UAV_DIMENSION_BUFFER = rhi::UAV_DIMENSION_BUFFER; // net858
#else
constexpr auto D3D_UAV_DIMENSION_BUFFER         = D3D11_UAV_DIMENSION_BUFFER;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_UAV_DIMENSION_TEXTURE1D = rhi::UAV_DIMENSION_TEXTURE1D; // net858
#else
constexpr auto D3D_UAV_DIMENSION_TEXTURE1D      = D3D11_UAV_DIMENSION_TEXTURE1D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_UAV_DIMENSION_TEXTURE1DARRAY = rhi::UAV_DIMENSION_TEXTURE1DARRAY; // net858
#else
constexpr auto D3D_UAV_DIMENSION_TEXTURE1DARRAY = D3D11_UAV_DIMENSION_TEXTURE1DARRAY;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_UAV_DIMENSION_TEXTURE2D = rhi::UAV_DIMENSION_TEXTURE2D; // net858
#else
constexpr auto D3D_UAV_DIMENSION_TEXTURE2D      = D3D11_UAV_DIMENSION_TEXTURE2D;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_UAV_DIMENSION_TEXTURE2DARRAY = rhi::UAV_DIMENSION_TEXTURE2DARRAY; // net858
#else
constexpr auto D3D_UAV_DIMENSION_TEXTURE2DARRAY = D3D11_UAV_DIMENSION_TEXTURE2DARRAY;
#endif
#ifdef XR_RENDER_DG
constexpr auto D3D_UAV_DIMENSION_TEXTURE3D = rhi::UAV_DIMENSION_TEXTURE3D; // net858
#else
constexpr auto D3D_UAV_DIMENSION_TEXTURE3D      = D3D11_UAV_DIMENSION_TEXTURE3D;
#endif

#ifdef XR_RENDER_DG
// net862 (G.3 e): отражение шейдеров - Diligent (dg::reflect_shader), D3DReflect - только бэкенд (-dg_refl_check);
// связывания классов D3D11 нет
using D3D_CLASS_LINKAGE                         = void;
#else
using D3D_SHADER_DESC                           = D3D11_SHADER_DESC;
using D3D_SHADER_BUFFER_DESC                    = D3D11_SHADER_BUFFER_DESC;
using D3D_SHADER_VARIABLE_DESC                  = D3D11_SHADER_VARIABLE_DESC;
using D3D_SHADER_INPUT_BIND_DESC                = D3D11_SHADER_INPUT_BIND_DESC;
using D3D_SHADER_TYPE_DESC                      = D3D11_SHADER_TYPE_DESC;

using ID3DShaderReflection                      = ID3D11ShaderReflection;
using ID3DShaderReflectionConstantBuffer        = ID3D11ShaderReflectionConstantBuffer;
using ID3DShaderReflectionVariable              = ID3D11ShaderReflectionVariable;
using ID3DShaderReflectionType                  = ID3D11ShaderReflectionType;

#define IID_ID3DShaderReflection IID_ID3D11ShaderReflection
using D3D_CLASS_LINKAGE                         = ID3D11ClassLinkage;
#endif

using ID3DState = dx11State;
#define DX11_ONLY(expr) expr

#ifdef XR_RENDER_DG
using D3D_VIEWPORT_BASE = rhi::Viewport; // net860
#else
using D3D_VIEWPORT_BASE = D3D11_VIEWPORT;
#endif
struct D3D_VIEWPORT : D3D_VIEWPORT_BASE
{
    using D3D_VIEWPORT_BASE::D3D_VIEWPORT_BASE;

    // Needed to suppress warnings
    template <typename TopLeftCoords, typename Dimensions>
    D3D_VIEWPORT(TopLeftCoords x, TopLeftCoords y, Dimensions w, Dimensions h, float minZ, float maxZ)
        : D3D_VIEWPORT_BASE{
            static_cast<float>(x), static_cast<float>(y),
            static_cast<float>(w), static_cast<float>(h),
            minZ, maxZ
        }
    {}
};

using VertexBufferHandle    = rhi::Buffer*;
using IndexBufferHandle     = rhi::Buffer*;
using ConstantBufferHandle  = rhi::Buffer*;
using HostBufferHandle      = void*;

using VertexElement         = D3DVERTEXELEMENT9;
using InputElementDesc      = D3D_INPUT_ELEMENT_DESC; // net860
} // namespace xray::render::RENDER_NAMESPACE
