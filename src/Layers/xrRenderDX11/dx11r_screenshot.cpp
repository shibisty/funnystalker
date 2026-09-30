#include "stdafx.h"

//#include "xr_effgamma.h"

#include "xrCore/Media/Image.hpp"
#include "Layers/xrRender/xrImage_Resampler.h"

#include <DirectXTex.h>
#include <wincodec.h>

namespace xray::render::RENDER_NAMESPACE
{
#define GAMESAVE_SIZE 128

void CRender::Screenshot(ScreenshotMode mode /*= SM_NORMAL*/, pcstr name /*= nullptr*/)
{
    ID3DResource* pSrcTexture;
    Target->get_base_rt()->GetResource(&pSrcTexture);

    if (!pSrcTexture)
    {
        Log("! Failed to make a screenshot: couldn't obtain base RT resource");
        return;
    }

    // Load source texture
    DirectX::ScratchImage image;
    if (FAILED(CaptureTexture(HW.pDevice, HW.get_context(CHW::IMM_CTX_ID), pSrcTexture, image)))
    {
        Log("! Failed to make a screenshot: couldn't capture texture");
        _RELEASE(pSrcTexture);
        return;
    }

    // Save
    switch (mode)
    {
    case IRender::SM_FOR_GAMESAVE:
    {
        // resize
        DirectX::ScratchImage resized;
        auto hr = Resize(*image.GetImage(0, 0, 0), GAMESAVE_SIZE, GAMESAVE_SIZE,
            DirectX::TEX_FILTER_BOX, resized);
        if (FAILED(hr))
            goto _end_;

        // compress
        DirectX::ScratchImage compressed;
        hr = Compress(*resized.GetImage(0, 0, 0), DXGI_FORMAT_BC1_UNORM,
            DirectX::TEX_COMPRESS_DEFAULT | DirectX::TEX_COMPRESS_PARALLEL, 0.0f, compressed);
        if (FAILED(hr))
            goto _end_;

        // save (logical & physical)
        DirectX::Blob saved;
        hr = SaveToDDSMemory(*compressed.GetImage(0, 0, 0), DirectX::DDS_FLAGS_FORCE_DX9_LEGACY, saved);
        if (FAILED(hr))
            goto _end_;

        if (IWriter* fs = FS.w_open(name))
        {
            fs->w(saved.GetBufferPointer(), saved.GetBufferSize());
            FS.w_close(fs);
        }
        break;
    }
    case IRender::SM_FOR_BACKDROP:
    {
        VERIFY(name);

        // Перевод формата - только если он ДРУГОЙ.
        //
        // Прежняя запись звала Convert безусловно и падала с E_INVALIDARG
        // (0x80070057): базовая цель кадра здесь уже R8G8B8A8_UNORM, а Convert
        // отказывается переводить формат сам в себя. Подложка при этом не
        // записывалась вовсе - отсюда и «показывается не всю загрузку»: на
        // экране был файл от прошлого запуска или ничего.
        //
        // Гамма-кривая (SRGB_OUT) нужна только из линейного, то есть плавающего
        // формата. Из целочисленного кадр уже в пространстве вывода, и лишний
        // перевод осветлил бы его вдвое.
        const DXGI_FORMAT src_format = image.GetMetadata().format;
        const DirectX::Image* src_image = image.GetImage(0, 0, 0);

        DirectX::ScratchImage converted;
        HRESULT hr = S_OK;

        if (src_format != DXGI_FORMAT_R8G8B8A8_UNORM)
        {
            const bool linear_src =
                src_format == DXGI_FORMAT_R16G16B16A16_FLOAT ||
                src_format == DXGI_FORMAT_R32G32B32A32_FLOAT ||
                src_format == DXGI_FORMAT_R11G11B10_FLOAT;

            DirectX::TEX_FILTER_FLAGS filter = DirectX::TEX_FILTER_DEFAULT;
            if (linear_src)
                filter = filter | DirectX::TEX_FILTER_SRGB_OUT;

            hr = Convert(*src_image, DXGI_FORMAT_R8G8B8A8_UNORM, filter,
                DirectX::TEX_THRESHOLD_DEFAULT, converted);
            if (FAILED(hr))
            {
                Msg("! backdrop: convert from format %u failed, hr=0x%08x", u32(src_format), u32(hr));
                goto _end_;
            }
            src_image = converted.GetImage(0, 0, 0);
        }

        const size_t w = _max<size_t>(1, src_image->width / 2);
        const size_t h = _max<size_t>(1, src_image->height / 2);

        DirectX::ScratchImage resized;
        hr = Resize(*src_image, w, h, DirectX::TEX_FILTER_BOX, resized);
        if (FAILED(hr))
        {
            Msg("! backdrop: resize to %ux%u failed, hr=0x%08x", u32(w), u32(h), u32(hr));
            goto _end_;
        }

        DirectX::Blob saved;
        hr = SaveToDDSMemory(*resized.GetImage(0, 0, 0), DirectX::DDS_FLAGS_FORCE_DX9_LEGACY, saved);
        if (FAILED(hr))
        {
            Msg("! backdrop: dds encode failed, hr=0x%08x", u32(hr));
            goto _end_;
        }

        if (IWriter* fs = FS.w_open(name))
        {
            fs->w(saved.GetBufferPointer(), saved.GetBufferSize());
            FS.w_close(fs);
            Msg("~ backdrop: %ux%u written to [%s]", u32(w), u32(h), name);
        }
        else
        {
            Msg("! backdrop: cannot write [%s]", name);
        }
        break;
    }
    case IRender::SM_NORMAL:
    {
        string64 t_stemp;
        string_path buf;
        xr_sprintf(buf, "ss_%s_%s_(%s).jpg", Core.UserName, timestamp(t_stemp), RHost().HasLevel() ? RHost().LevelName().c_str() : "mainmenu");

        DirectX::Blob saved;
        auto hr = SaveToWICMemory(*image.GetImage(0, 0, 0), DirectX::WIC_FLAGS_NONE, GUID_ContainerFormatJpeg, saved);
        if (SUCCEEDED(hr))
        {
            if (IWriter* fs = FS.w_open("$screenshots$", buf))
            {
                fs->w(saved.GetBufferPointer(), saved.GetBufferSize());
                FS.w_close(fs);
            }
        }

        // hq
        if (strstr(Core.Params, "-ss_tga"))
        {
            xr_sprintf(buf, "ssq_%s_%s_(%s).tga", Core.UserName, timestamp(t_stemp), RHost().HasLevel() ? RHost().LevelName().c_str() : "mainmenu");

            hr = SaveToTGAMemory(*image.GetImage(0, 0, 0), saved);
            if (FAILED(hr))
                goto _end_;

            if (IWriter* fs = FS.w_open("$screenshots$", buf))
            {
                fs->w(saved.GetBufferPointer(), saved.GetBufferSize());
                FS.w_close(fs);
            }
        }
        break;
    }
    case IRender::SM_FOR_LEVELMAP:
    case IRender::SM_FOR_CUBEMAP:
    {
        string_path buf;
        VERIFY(name);
        strconcat(sizeof(buf), buf, name, ".tga");

        ID3DTexture2D* pTex = Target->t_ss_async;
        HW.get_context(CHW::IMM_CTX_ID)->CopyResource(pTex, pSrcTexture);

        D3D_MAPPED_TEXTURE2D MappedData;
        HW.get_context(CHW::IMM_CTX_ID)->Map(pTex, 0, D3D_MAP_READ, 0, &MappedData);
        // Swap r and b, but don't kill alpha
        {
            u32* pPixel = (u32*)MappedData.pData;
            u32* pEnd = pPixel + (RHost().Frame().dwWidth * RHost().Frame().dwHeight);

            for (; pPixel != pEnd; pPixel++)
            {
                u32 p = *pPixel;
                *pPixel = color_argb(color_get_A(p), color_get_B(p), color_get_G(p), color_get_R(p));
            }
        }
        // save
        u32* data = (u32*)xr_malloc(RHost().Frame().dwHeight * RHost().Frame().dwHeight * 4);
        imf_Process(data, RHost().Frame().dwHeight, RHost().Frame().dwHeight, (u32*)MappedData.pData, RHost().Frame().dwWidth, RHost().Frame().dwHeight, imf_lanczos3);
        HW.get_context(CHW::IMM_CTX_ID)->Unmap(pTex, 0);

        if (IWriter* fs = FS.w_open("$screenshots$", buf))
        {
            XRay::Media::Image img{ RHost().Frame().dwHeight, RHost().Frame().dwHeight, data, XRay::Media::ImageDataFormat::RGBA8 };
            img.SaveTGA(*fs, true);
            FS.w_close(fs);
        }
        xr_free(data);
        break;
    }
    } // switch (mode)

_end_:
    _RELEASE(pSrcTexture);
}

// net355 (r__step): цель - в RGBA16F, строки сверху вниз. MSAA DirectXTex разрешает сам;
// sRGB читается как хранится (MakeLinear - без перевода гаммы), как в GL.
bool CRender::step_read_rt(CRT& rt, xr_vector<u16>& rgba16f, u32& width, u32& height)
{
    ID3DResource* resource = nullptr;
    if (rt.pSurface)
    {
        resource = rt.pSurface;
        resource->AddRef();
    }
    else if (rt.pRT)
        rt.pRT->GetResource(&resource);
    if (!resource)
        return false;

    DirectX::ScratchImage image;
    const HRESULT hr = CaptureTexture(HW.pDevice, HW.get_context(CHW::IMM_CTX_ID), resource, image);
    _RELEASE(resource);
    if (FAILED(hr))
    {
        Msg("! r__step: CaptureTexture failed (0x%08x)", u32(hr));
        return false;
    }

    DirectX::Image src = *image.GetImage(0, 0, 0);
    DirectX::ScratchImage converted;
    if (src.format != DXGI_FORMAT_R16G16B16A16_FLOAT)
    {
        const DXGI_FORMAT stored = src.format;
        src.format = DirectX::MakeLinear(src.format);
        if (FAILED(Convert(src, DXGI_FORMAT_R16G16B16A16_FLOAT, DirectX::TEX_FILTER_DEFAULT,
                DirectX::TEX_THRESHOLD_DEFAULT, converted)))
        {
            Msg("! r__step: can't convert DXGI format %u to RGBA16F", u32(stored));
            return false;
        }
        src = *converted.GetImage(0, 0, 0);
    }

    width = u32(src.width);
    height = u32(src.height);
    rgba16f.resize(size_t(width) * height * 4);
    const size_t row = size_t(width) * 4 * sizeof(u16);
    for (u32 y = 0; y < height; ++y)
        CopyMemory(reinterpret_cast<u8*>(rgba16f.data()) + y * row, src.pixels + y * src.rowPitch, row);
    return true;
}
} // namespace xray::render::RENDER_NAMESPACE
