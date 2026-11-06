#pragma once
// net856 (G.3 b, doc/architecture_plan.md): отражение шейдера без API - буферы констант (переменные, смещения, типы)
// и ресурсы (текстуры, сэмплеры, UAV) с точкой привязки. Таблицу констант движка (R_constant_table::parse) и буферы
// констант (dx11ConstantBuffer) строят из него, а не из ID3D11ShaderReflection: на Linux/WASM d3dcompiler нет, там
// отражение даёт Diligent (IShader::GetResourceDesc/GetConstantBufferDesc). Источников два: D3DReflect (R4 и пока
// DG) и Diligent (dg::reflect_shader); -dg_refl_check сверяет их на каждом шейдере.
#include <cstdint>
#include <string>
#include <vector>

namespace xray::render::rhi
{
enum class SrType : std::uint8_t
{
    Float,
    Int,
    Bool,
    Other
};

enum class SrClass : std::uint8_t
{
    Scalar,
    Vector,
    MatrixRows,
    MatrixColumns,
    Struct,
    Object,
    Other
};

struct SrVariable
{
    std::string name;
    std::string type_name; // "float4" и т.п. (у D3D бывает пустым)
    std::uint32_t offset{}; // байты от начала буфера
    std::uint32_t elements{}; // размер массива, 0 - не массив
    SrType type{SrType::Other};
    SrClass cls{SrClass::Other};
    std::uint8_t rows{};
    std::uint8_t cols{};
};

struct SrConstantBuffer
{
    std::string name;
    std::uint32_t slot{}; // регистр b#
    std::uint32_t size{}; // байты
    std::vector<SrVariable> vars;
};

enum class SrResourceType : std::uint8_t
{
    Texture, // t# (текстуры и типизированные Buffer<>)
    Sampler, // s#
    UavTyped, // u# RWTexture/RWBuffer
    Other // структурированные буферы и прочее - движок их не разбирает
};

struct SrResource
{
    std::string name;
    std::uint32_t bind_point{};
    std::uint32_t bind_count{1};
    SrResourceType type{SrResourceType::Other};
};

struct ShaderReflection
{
    std::vector<SrConstantBuffer> cbuffers; // только cbuffer (не tbuffer/StructuredBuffer)
    std::vector<SrResource> resources;
    bool registers_known{true}; // false - точки привязки условные (по порядку), не регистры HLSL
};

// net856: сверка двух отражений одного шейдера; пусто - совпали. Порядок не важен (сравнение по имени).
inline std::string reflection_diff(const ShaderReflection& a, const ShaderReflection& b)
{
    std::string out;
    const auto add = [&out](const std::string& s) {
        if (out.size() < 1024)
            out += (out.empty() ? "" : "; ") + s;
    };
    for (const SrConstantBuffer& ca : a.cbuffers)
    {
        const SrConstantBuffer* cb = nullptr;
        for (const SrConstantBuffer& c : b.cbuffers)
            if (c.name == ca.name)
                cb = &c;
        if (!cb)
        {
            add("cbuffer " + ca.name + " missing");
            continue;
        }
        if (cb->size != ca.size)
            add("cbuffer " + ca.name + " size " + std::to_string(ca.size) + "/" + std::to_string(cb->size));
        if (a.registers_known && b.registers_known && cb->slot != ca.slot)
            add("cbuffer " + ca.name + " slot " + std::to_string(ca.slot) + "/" + std::to_string(cb->slot));
        if (cb->vars.size() != ca.vars.size())
            add("cbuffer " + ca.name + " vars " + std::to_string(ca.vars.size()) + "/" + std::to_string(cb->vars.size()));
        for (const SrVariable& va : ca.vars)
        {
            const SrVariable* vb = nullptr;
            for (const SrVariable& v : cb->vars)
                if (v.name == va.name)
                    vb = &v;
            if (!vb)
            {
                add(ca.name + "." + va.name + " missing");
                continue;
            }
            if (vb->offset != va.offset || vb->type != va.type || vb->cls != va.cls || vb->rows != va.rows ||
                vb->cols != va.cols || vb->elements != va.elements)
            {
                add(ca.name + "." + va.name + " off " + std::to_string(va.offset) + "/" + std::to_string(vb->offset) +
                    " type " + std::to_string(int(va.type)) + "/" + std::to_string(int(vb->type)) + " class " +
                    std::to_string(int(va.cls)) + "/" + std::to_string(int(vb->cls)) + " " + std::to_string(va.rows) +
                    "x" + std::to_string(va.cols) + "/" + std::to_string(vb->rows) + "x" + std::to_string(vb->cols) +
                    " n " + std::to_string(va.elements) + "/" + std::to_string(vb->elements));
            }
        }
    }
    for (const SrConstantBuffer& c : b.cbuffers)
    {
        bool found = false;
        for (const SrConstantBuffer& ca : a.cbuffers)
            found = found || ca.name == c.name;
        if (!found)
            add("cbuffer " + c.name + " extra");
    }
    for (const SrResource& ra : a.resources)
    {
        if (ra.type == SrResourceType::Other)
            continue;
        const SrResource* rb = nullptr;
        for (const SrResource& r : b.resources)
            if (r.name == ra.name && r.type != SrResourceType::Other)
                rb = &r;
        if (!rb)
        {
            add("resource " + ra.name + " missing");
            continue;
        }
        if (rb->type != ra.type)
            add("resource " + ra.name + " type " + std::to_string(int(ra.type)) + "/" + std::to_string(int(rb->type)));
        if (a.registers_known && b.registers_known && rb->bind_point != ra.bind_point)
            add("resource " + ra.name + " bind " + std::to_string(ra.bind_point) + "/" +
                std::to_string(rb->bind_point));
    }
    for (const SrResource& r : b.resources)
    {
        if (r.type == SrResourceType::Other)
            continue;
        bool found = false;
        for (const SrResource& ra : a.resources)
            found = found || (ra.name == r.name && ra.type != SrResourceType::Other);
        if (!found)
            add("resource " + r.name + " extra");
    }
    return out;
}
} // namespace xray::render::rhi
