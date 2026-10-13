#pragma once
// net797 (A3.5.1): текстура из DirectX::ScratchImage (сгенерированные мипы, карты) - через общее создание
// (dx11ResourceCreate.h: Diligent в модуле DG, иначе D3D11) вместо DirectX::CreateTexture(HW.pDevice, ...).
#include <DirectXTex.h>
#include "Layers/xrRenderDX11/dx11ResourceCreate.h"

namespace xray::render::RENDER_NAMESPACE
{
inline HRESULT CreateTextureFromImage(const DirectX::ScratchImage& img, ID3D11Resource** out, const char* name = nullptr)
{
    const DirectX::TexMetadata& m = img.GetMetadata();
    const u32 mips = u32(m.mipLevels);
    const u32 arrays = m.dimension == DirectX::TEX_DIMENSION_TEXTURE3D ? 1 : u32(m.arraySize);
    xr_vector<D3D11_SUBRESOURCE_DATA> init(size_t(arrays) * mips);
    for (u32 a = 0; a < arrays; ++a)
    {
        for (u32 i = 0; i < mips; ++i)
        {
            const DirectX::Image* im = img.GetImage(i, a, 0);
            if (!im)
                return E_INVALIDARG;
            init[a * mips + i] = { im->pixels, u32(im->rowPitch), u32(im->slicePitch) };
        }
    }
    switch (m.dimension)
    {
    case DirectX::TEX_DIMENSION_TEXTURE1D:
    {
        D3D11_TEXTURE1D_DESC d{};
        d.Width = u32(m.width);
        d.MipLevels = mips;
        d.ArraySize = arrays;
        d.Format = m.format;
        d.Usage = D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        return CreateTexture1D(d, init.data(), reinterpret_cast<ID3D11Texture1D**>(out), name);
    }
    case DirectX::TEX_DIMENSION_TEXTURE3D:
    {
        D3D11_TEXTURE3D_DESC d{};
        d.Width = u32(m.width);
        d.Height = u32(m.height);
        d.Depth = u32(m.depth);
        d.MipLevels = mips;
        d.Format = m.format;
        d.Usage = D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        return CreateTexture3D(d, init.data(), reinterpret_cast<ID3D11Texture3D**>(out), name);
    }
    default:
    {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = u32(m.width);
        d.Height = u32(m.height);
        d.MipLevels = mips;
        d.ArraySize = arrays;
        d.Format = m.format;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags = m.IsCubemap() ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0;
        return CreateTexture2D(d, init.data(), reinterpret_cast<ID3D11Texture2D**>(out), name);
    }
    }
}
} // namespace xray::render::RENDER_NAMESPACE
