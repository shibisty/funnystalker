#pragma once
// net860 (G.3 d, часть 3, doc/architecture_plan.md): прочие описания без d3d11.h - запросы, входной формат вершин,
// область вывода и прямоугольник отсечения, биты поддержки формата, флаги очистки, размерность ресурса и пределы.
// Имена полей и значения - как у D3D11 (код движка пишет их через псевдонимы D3D_* из CommonTypes.h; сверка -
// static_assert в dg_diligent.cpp). Топология - D3D_PRIMITIVE_TOPOLOGY из d3dcommon.h (на Linux/WASM -
// DirectX-Headers), как и DXGI_FORMAT.
#include <cstdint>
#if defined(_WIN32)
#include <dxgiformat.h>
#else
#include <directx/dxgiformat.h> // DirectX-Headers
#endif

namespace xray::render::rhi
{
enum QueryType : int
{
    QUERY_EVENT = 0,
    QUERY_OCCLUSION = 1,
    QUERY_TIMESTAMP = 2,
    QUERY_TIMESTAMP_DISJOINT = 3,
    QUERY_PIPELINE_STATISTICS = 4,
    QUERY_OCCLUSION_PREDICATE = 5,
    QUERY_SO_STATISTICS = 6,
    QUERY_SO_OVERFLOW_PREDICATE = 7,
    QUERY_SO_STATISTICS_STREAM0 = 8,
    QUERY_SO_OVERFLOW_PREDICATE_STREAM0 = 9,
    QUERY_SO_STATISTICS_STREAM1 = 10,
    QUERY_SO_OVERFLOW_PREDICATE_STREAM1 = 11,
    QUERY_SO_STATISTICS_STREAM2 = 12,
    QUERY_SO_OVERFLOW_PREDICATE_STREAM2 = 13,
    QUERY_SO_STATISTICS_STREAM3 = 14,
    QUERY_SO_OVERFLOW_PREDICATE_STREAM3 = 15
};

struct QueryDesc
{
    QueryType Query;
    unsigned MiscFlags;
};

enum InputClassification : int
{
    INPUT_PER_VERTEX_DATA = 0,
    INPUT_PER_INSTANCE_DATA = 1
};

constexpr unsigned APPEND_ALIGNED_ELEMENT = 0xffffffffu;

struct InputElementDesc
{
    const char* SemanticName;
    unsigned SemanticIndex;
    DXGI_FORMAT Format;
    unsigned InputSlot;
    unsigned AlignedByteOffset;
    InputClassification InputSlotClass;
    unsigned InstanceDataStepRate;
};

struct Viewport
{
    float TopLeftX;
    float TopLeftY;
    float Width;
    float Height;
    float MinDepth;
    float MaxDepth;
};

struct Rect // RECT Windows (LONG - 32 бита и на Windows x64)
{
    std::int32_t left;
    std::int32_t top;
    std::int32_t right;
    std::int32_t bottom;
};

enum FormatSupport : unsigned
{
    FORMAT_SUPPORT_TEXTURE2D = 0x20,
    FORMAT_SUPPORT_SHADER_SAMPLE = 0x200,
    FORMAT_SUPPORT_RENDER_TARGET = 0x4000,
    FORMAT_SUPPORT_DEPTH_STENCIL = 0x10000,
    FORMAT_SUPPORT_DISPLAY = 0x80000,
    FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET = 0x200000,
    FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW = 0x2000000
};

enum ClearFlag : unsigned
{
    CLEAR_DEPTH = 0x1,
    CLEAR_STENCIL = 0x2
};

enum ResourceDimension : int
{
    RESOURCE_DIMENSION_UNKNOWN = 0,
    RESOURCE_DIMENSION_BUFFER = 1,
    RESOURCE_DIMENSION_TEXTURE1D = 2,
    RESOURCE_DIMENSION_TEXTURE2D = 3,
    RESOURCE_DIMENSION_TEXTURE3D = 4
};

constexpr unsigned REQ_TEXTURE2D_U_OR_V_DIMENSION = 16384;
constexpr unsigned STANDARD_MULTISAMPLE_PATTERN = 0xffffffffu;
constexpr unsigned VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE = 16;
} // namespace xray::render::rhi

// net862 (G.3 e): флаги сборки шейдеров - значения d3dcompiler.h; движок передаёт их бэкенду (dg::compile_fxc). Модуль
// DG без d3dcompiler.h; где он подключён раньше, определения уже есть
#ifndef D3DCOMPILE_DEBUG
#define D3DCOMPILE_DEBUG (1 << 0)
#endif
#ifndef D3DCOMPILE_PACK_MATRIX_ROW_MAJOR
#define D3DCOMPILE_PACK_MATRIX_ROW_MAJOR (1 << 3)
#endif
#ifndef D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY
#define D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY (1 << 12)
#endif
#ifndef D3DCOMPILE_OPTIMIZATION_LEVEL3
#define D3DCOMPILE_OPTIMIZATION_LEVEL3 (1 << 15)
#endif
