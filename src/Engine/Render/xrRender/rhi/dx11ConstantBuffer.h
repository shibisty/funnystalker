#pragma once
#include "Engine/Render/xrRender/ShaderReflection.h" // net856

namespace xray::render::RENDER_NAMESPACE
{
struct R_constant;
struct R_constant_load;

class dx11ConstantBuffer : public xr_resource_named
{
public:
    dx11ConstantBuffer(u32 context_id, const rhi::SrConstantBuffer& cb); // net856
    ~dx11ConstantBuffer();

    bool Similar(dx11ConstantBuffer& _in);
    rhi::Buffer* GetBuffer() { return m_pBuffer; }
    void Flush(u32 context_id);

    //	Set copy data into constant buffer
    //	Plain buffer member
    void set(R_constant* C, R_constant_load& L, const Fmatrix& A);
    void set(R_constant* C, R_constant_load& L, const Fvector4& A);
    void set(R_constant* C, R_constant_load& L, float A);
    void set(R_constant* C, R_constant_load& L, int A);
    //	Array buffer member
    void seta(R_constant* C, R_constant_load& L, u32 e, const Fmatrix& A);
    void seta(R_constant* C, R_constant_load& L, u32 e, const Fvector4& A);

    void* AccessDirect(R_constant_load& L, size_t DataSize);

private:
    Fvector4* Access(u16 offset);

private:
    shared_str m_strBufferName;

    // The one context whose v_constant_buffer holds this object. A buffer is
    // created and looked up per context, so it is registered exactly once - and
    // the destructor used to ask every context to reclaim it, printing
    // "Failed to find compiled constant buffer" for each one it was never in.
    u32 m_context_id;

    //	Buffer data description
    u32 m_uiMembersCRC;
    xr_vector<rhi::SrVariable> m_MembersList; // net856: без имени типа D3D (указатель в памяти отражения)
    xr_vector<shared_str> m_MembersNames;

    rhi::Buffer* m_pBuffer;
    void* m_dg{}; // net828: объект Diligent буфера (dg::buffer_handle) - запись через контекст Diligent
    u32 m_uiBufferSize; //	Cache buffer size for debug validation
    void* m_pBufferData;
    bool m_bChanged;

    static const u32 lineSize = sizeof(Fvector4);

    //	Never try to copy objects of this class due to the pointer and autoptr members
    dx11ConstantBuffer(const dx11ConstantBuffer&);
    dx11ConstantBuffer& operator=(dx11ConstantBuffer&);
};

typedef resptr_core<dx11ConstantBuffer, resptr_base<dx11ConstantBuffer>> ref_cbuffer;
} // namespace xray::render::RENDER_NAMESPACE
