#include "stdafx.h"
#pragma hdrstop

#include "Layers/xrRender/ResourceManager.h"
#include "xrCore/xrPool.h"
#include "Layers/xrRender/r_constants.h"
#include "Layers/xrRenderDX11/dx11ConstantBuffer.h"

namespace xray::render::RENDER_NAMESPACE
{
BOOL R_constant_table::parseConstants(const rhi::SrConstantBuffer& cb, u32 destination)
{
    // net856: из rhi::ShaderReflection (прежде - ID3D11ShaderReflectionConstantBuffer); правила те же
    for (const rhi::SrVariable& var : cb.vars)
    {
        LPCSTR name = var.name.c_str();

        u16 type = u16(-1);
        switch (var.type)
        {
        case rhi::SrType::Float: type = RC_float; break;
        case rhi::SrType::Bool: type = RC_bool; break;
        case rhi::SrType::Int: type = RC_int; break;
        default: fatal("R_constant_table::parse: unexpected shader variable type.");
        }

        //  Used as byte offset in constant buffer
        VERIFY(var.offset < 0x10000);
        u16 r_index = u16(var.offset);
        u16 r_type = u16(-1);

        BOOL bSkip = FALSE;
        switch (var.cls)
        {
        case rhi::SrClass::Scalar: r_type = RC_1x1; break;
        case rhi::SrClass::Vector:
        {
            switch (var.cols)
            {
            case 4: r_type = RC_1x4; break;
            case 3: r_type = RC_1x3; break;
            case 2: r_type = RC_1x2; break;
            default: fatal("Vector: 1 components is scalar - there is special case for this!!!!!"); break;
            }
        }
        break;
        case rhi::SrClass::MatrixRows:
        {
            switch (var.cols)
            {
            case 4:
                switch (var.rows)
                {
                case 2: r_type = RC_2x4; break;
                case 3: r_type = RC_3x4; break;
                case 4: r_type = RC_4x4; break;
                default: fatal("MATRIX_ROWS: unsupported number of Rows"); break;
                }
                break;
            default: fatal("MATRIX_ROWS: unsupported number of Columns"); break;
            }
        }
        break;
        case rhi::SrClass::MatrixColumns: fatal("Pclass MATRIX_COLUMNS unsupported"); break;
        case rhi::SrClass::Struct: fatal("Pclass D3DXPC_STRUCT unsupported"); break;
        default: bSkip = TRUE; break; // объекты в буфере констант SM4+ не бывают
        }
        if (bSkip)
            continue;

        // We have determined all valuable info, search if constant already created
        ref_constant C = get(name);
        if (!C)
        {
            C = table.emplace_back(xr_new<R_constant>());
            C->name = name;
            C->destination = destination;
            C->type = type;
            R_constant_load& L = C->get_load(destination);
            L.index = r_index;
            L.cls = r_type;
        }
        else
        {
            C->destination |= destination;
            VERIFY(C->type == type);
            R_constant_load& L = C->get_load(destination);
            L.index = r_index;
            L.cls = r_type;
        }
    }
    return TRUE;
}

BOOL R_constant_table::parseResources(const rhi::ShaderReflection& refl, u32 destination)
{
    for (const rhi::SrResource& res : refl.resources)
    {
        u16 type = 0;
        switch (res.type)
        {
        case rhi::SrResourceType::Texture: type = RC_dx11texture; break;
        case rhi::SrResourceType::Sampler: type = RC_sampler; break;
        case rhi::SrResourceType::UavTyped: type = RC_dx11UAV; break;
        default: continue;
        }

        VERIFY(res.bind_count == 1);

        u16 r_index = u16(-1);
        if (destination & RC_dest_pixel)
            r_index = u16(res.bind_point + CTexture::rstPixel);
        else if (destination & RC_dest_vertex)
            r_index = u16(res.bind_point + CTexture::rstVertex);
        else if (destination & RC_dest_geometry)
            r_index = u16(res.bind_point + CTexture::rstGeometry);
        else if (destination & RC_dest_hull)
            r_index = u16(res.bind_point + CTexture::rstHull);
        else if (destination & RC_dest_domain)
            r_index = u16(res.bind_point + CTexture::rstDomain);
        else if (destination & RC_dest_compute)
            r_index = u16(res.bind_point + CTexture::rstCompute);
        else
            VERIFY(0);

        ref_constant C = get(res.name.c_str(), dx9compatibility ? type : u16(-1));
        if (!C)
        {
            C = table.emplace_back(xr_new<R_constant>());
            C->name = res.name.c_str();
            C->destination = RC_dest_sampler;
            C->type = type;
            R_constant_load& L = C->samp;
            L.index = r_index;
            L.cls = type;
        }
        else
        {
            R_ASSERT(C->destination == RC_dest_sampler);
            R_ASSERT(C->type == type);
            R_constant_load& L = C->samp;
            R_ASSERT(L.index == r_index);
            R_ASSERT(L.cls == type);
        }
    }
    return TRUE;
}

#ifndef XR_RENDER_DG // net862 (G.3 e): в модуле DG - бэкенд (dg::reflect_bytecode_d3d, только сверка -dg_refl_check)
void R_constant_table::reflect_d3d(ID3DShaderReflection* pReflection, rhi::ShaderReflection& out)
{
    // net856: всё, что движок берёт из D3DReflect, - в rhi::ShaderReflection
    out = {};
    D3D_SHADER_DESC ShaderDesc;
    pReflection->GetDesc(&ShaderDesc);
    for (u32 iBuf = 0; iBuf < ShaderDesc.ConstantBuffers; ++iBuf)
    {
        ID3DShaderReflectionConstantBuffer* pTable = pReflection->GetConstantBufferByIndex(iBuf);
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
            ID3DShaderReflectionVariable* pVar = pTable->GetVariableByIndex(i);
            VERIFY(pVar);
            D3D_SHADER_VARIABLE_DESC VarDesc;
            pVar->GetDesc(&VarDesc);
            ID3DShaderReflectionType* pType = pVar->GetType();
            VERIFY(pType);
            D3D_SHADER_TYPE_DESC TypeDesc;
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
        D3D_SHADER_INPUT_BIND_DESC ResDesc;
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
}
#endif

IC u32 dest_to_shift_value(u32 destination)
{
    switch (destination & 0xFF)
    {
    case RC_dest_vertex: return RC_dest_vertex_cb_index_shift;
    case RC_dest_pixel: return RC_dest_pixel_cb_index_shift;
    case RC_dest_geometry: return RC_dest_geometry_cb_index_shift;
    case RC_dest_hull: return RC_dest_hull_cb_index_shift;
    case RC_dest_domain: return RC_dest_domain_cb_index_shift;
    case RC_dest_compute: return RC_dest_compute_cb_index_shift;
    default: FATAL("invalid enumeration for shader");
    }
    return 0;
}

IC u32 dest_to_cbuf_type(u32 destination)
{
    switch (destination & 0xFF)
    {
    case RC_dest_vertex: return CB_BufferVertexShader;
    case RC_dest_pixel: return CB_BufferPixelShader;
    case RC_dest_geometry: return CB_BufferGeometryShader;
    case RC_dest_hull: return CB_BufferHullShader;
    case RC_dest_domain: return CB_BufferDomainShader;
    case RC_dest_compute: return CB_BufferComputeShader;
    default: FATAL("invalid enumeration for shader");
    }
    return 0;
}

#ifndef XR_RENDER_DG
BOOL R_constant_table::parse(void* _desc, u32 destination)
{
    rhi::ShaderReflection refl;
    reflect_d3d(static_cast<ID3DShaderReflection*>(_desc), refl);
    return parse(refl, destination);
}
#endif

BOOL R_constant_table::parse(const rhi::ShaderReflection& refl, u32 destination)
{
    if (!refl.cbuffers.empty())
    {
        for (int id = 0; id < R__NUM_CONTEXTS; ++id)
            m_CBTable[id].reserve(refl.cbuffers.size());
        for (const rhi::SrConstantBuffer& cb : refl.cbuffers)
        {
            const u16 slot = u16(cb.slot);
            //  Encode buffer index into destination
            u32 updatedDest = destination;
            updatedDest |= slot << dest_to_shift_value(destination);
            //  Encode bind dest (pixel/vertex buffer) and bind point index
            u32 uiBufferIndex = slot;
            uiBufferIndex |= dest_to_cbuf_type(destination);

            parseConstants(cb, updatedDest);
            for (int id = 0; id < R__NUM_CONTEXTS; ++id)
            {
                ref_cbuffer tempBuffer = RImplementation.Resources->_CreateConstantBuffer(id, cb);
                m_CBTable[id].push_back(cb_table_record(uiBufferIndex, tempBuffer));
            }
        }
    }

    if (!refl.resources.empty())
        parseResources(refl, destination);

    std::sort(table.begin(), table.end(), [](const ref_constant& C1, const ref_constant& C2)
    {
        return xr_strcmp(C1->name, C2->name) < 0;
    });
    return TRUE;
}
} // namespace xray::render::RENDER_NAMESPACE
