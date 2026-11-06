#include "stdafx.h"
#include "Engine/Render/xrRender/rhi/dx11BindTable.h" // net824
#include "Engine/Render/xrRender/rhi/dx11RhiOps.h" // net835
#include "Engine/Render/xrRender/rhi/dx11ResourceCreate.h" // net849

//#include "xr_effgamma.h"

#include "Core/xrCore/Media/Image.hpp"
#include "Engine/Render/xrRender/xrImage_Resampler.h"

#include <DirectXTex.h>
#include <wincodec.h>
#include "Core/xrCore/resources/Resources.h" // net926
#include <atomic>
#include <memory>

namespace xray::render::RENDER_NAMESPACE
{
#define GAMESAVE_SIZE 128

namespace
{
// net849 (A3.5.4.4a): вместо DirectXTex CaptureTexture (ему нужны родные устройство и контекст D3D11) - копия
// подресурса 0 в текстуру чтения (MSAA - сначала resolve) и Map через слой DG: на любом API Diligent
HRESULT capture_copy(rhi::Resource* src, rhi::Texture2D*& staging, D3D_TEXTURE2D_DESC& d)
{
    staging = nullptr;
    if (!src || !rhi::tex2d_desc(src, d))
        return E_INVALIDARG;
    rhi::Context* imm = HW.get_context(CHW::IMM_CTX_ID);
    rhi::Texture2D* resolved = nullptr;
    rhi::Resource* from = src;
    if (d.SampleDesc.Count > 1)
    {
        D3D_TEXTURE2D_DESC r = d;
        r.SampleDesc.Count = 1;
        r.SampleDesc.Quality = 0;
        r.MipLevels = 1;
        r.ArraySize = 1;
        r.Usage = D3D_USAGE_DEFAULT;
        r.BindFlags = D3D_BIND_SHADER_RESOURCE;
        r.CPUAccessFlags = 0;
        r.MiscFlags = 0;
        if (FAILED(CreateTexture2D(r, nullptr, &resolved)))
            return E_FAIL;
        dg_resolve(imm, resolved, 0, src, 0, d.Format);
        from = resolved;
    }
    D3D_TEXTURE2D_DESC sd = d;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Usage = D3D_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    HRESULT hr = CreateTexture2D(sd, nullptr, &staging);
    if (SUCCEEDED(hr))
        dg_copy_region(imm, staging, 0, 0, 0, 0, from, 0, nullptr);
    _RELEASE(resolved);
    return hr;
}

HRESULT capture_read(rhi::Texture2D* staging, const D3D_TEXTURE2D_DESC& d, DirectX::ScratchImage& image)
{
    rhi::Context* imm = HW.get_context(CHW::IMM_CTX_ID);
    D3D_MAPPED_SUBRESOURCE m{};
    HRESULT hr = S_OK;
    const bool via_dg = dg_map_texture(imm, staging, D3D_MAP_READ, m);
    if (!m.pData)
        hr = E_FAIL;
    else
    {
        hr = image.Initialize2D(d.Format, d.Width, d.Height, 1, 1);
        if (SUCCEEDED(hr))
        {
            const DirectX::Image* img = image.GetImage(0, 0, 0);
            const size_t row = std::min<size_t>(img->rowPitch, m.RowPitch);
            const size_t rows = img->rowPitch ? img->slicePitch / img->rowPitch : 0;
            for (size_t y = 0; y < rows; ++y)
                std::memcpy(img->pixels + y * img->rowPitch, static_cast<const u8*>(m.pData) + y * m.RowPitch, row);
        }
        dg_unmap_texture(imm, staging, via_dg);
    }
    return hr;
}

// net849 (A3.5.4.4a): синхронный снимок (уровень, кубмапа, обычный). net926: копия и чтение разделены -
// снимок для сохранения читается через забор, без ожидания GPU (gamesave_shot_poll)
HRESULT capture_texture(rhi::Resource* src, DirectX::ScratchImage& image)
{
    D3D_TEXTURE2D_DESC d{};
    rhi::Texture2D* staging = nullptr;
    HRESULT hr = capture_copy(src, staging, d);
    if (SUCCEEDED(hr))
        hr = capture_read(staging, d, image);
    _RELEASE(staging);
    return hr;
}
} // namespace

// net926: картинка сохранения - уменьшение до GAMESAVE_SIZE, BC1, DDS в память (годится для фонового потока)
static HRESULT gamesave_encode(const DirectX::Image& src, DirectX::Blob& saved)
{
    DirectX::ScratchImage resized;
    auto hr = Resize(src, GAMESAVE_SIZE, GAMESAVE_SIZE, DirectX::TEX_FILTER_BOX, resized);
    if (FAILED(hr))
        return hr;
    DirectX::ScratchImage compressed;
    hr = Compress(*resized.GetImage(0, 0, 0), DXGI_FORMAT_BC1_UNORM,
        DirectX::TEX_COMPRESS_DEFAULT | DirectX::TEX_COMPRESS_PARALLEL, 0.0f, compressed);
    if (FAILED(hr))
        return hr;
    return SaveToDDSMemory(*compressed.GetImage(0, 0, 0), DirectX::DDS_FLAGS_FORCE_DX9_LEGACY, saved);
}

// net926: снимок для сохранения без фриза. Кадр: копия цели в текстуру чтения + забор. Следующие кадры
// (gamesave_shot_poll из CRender::OnFrame): забор пройден - чтение (без ожидания GPU; прежний Map на D3D12 не
// ждал GPU вовсе - Diligent об этом и предупреждал), уменьшение/BC1 - на фоне xrResources, запись файла - на
// главном потоке (регистрация в FS).
namespace
{
struct GamesaveShot
{
    rhi::Texture2D* staging = nullptr;
    D3D_TEXTURE2D_DESC desc{};
    void* fence = nullptr;
    unsigned long long value = 0;
    u32 frame = 0;
    string_path name{};
    DirectX::ScratchImage image;
    DirectX::Blob blob;
    D3D_MAPPED_SUBRESOURCE mapped{}; // net927: текстура открыта на главном потоке, копия строк - на фоне
    bool via_dg = false;
    bool ok = false;
    std::atomic<int> stage{0}; // 0 - ждём GPU, 1 - на фоне, 2 - готово к записи
};
xr_vector<std::shared_ptr<GamesaveShot>> s_shots;
void* s_shot_fence = nullptr;

bool gamesave_shot_begin(rhi::Resource* src, pcstr name)
{
    auto shot = std::make_shared<GamesaveShot>();
    if (FAILED(capture_copy(src, shot->staging, shot->desc)))
    {
        _RELEASE(shot->staging);
        return false;
    }
    if (!s_shot_fence)
        s_shot_fence = dg::fence_create();
    shot->fence = s_shot_fence;
    shot->value = s_shot_fence ? dg::fence_signal(s_shot_fence) : 0;
    shot->frame = RHost().Frame().dwFrame;
    xr_strcpy(shot->name, name ? name : "");
    s_shots.push_back(std::move(shot));
    return true;
}
} // namespace

void gamesave_shot_poll()
{
    for (auto it = s_shots.begin(); it != s_shots.end();)
    {
        const std::shared_ptr<GamesaveShot> shot = *it;
        if (shot->stage.load(std::memory_order_acquire) == 0)
        {
            // без забора (нет Diligent) - через 3 кадра, как цепочка кадров в полёте
            const bool gpu_done = shot->fence ? dg::fence_done(shot->fence, shot->value) : RHost().Frame().dwFrame >= shot->frame + 3;
            if (!gpu_done)
            {
                if (RHost().Frame().dwFrame > shot->frame + 120)
                    Msg("! save shot: GPU has not finished the copy in 120 frames - waiting");
                else
                {
                    ++it;
                    continue;
                }
            }
            // net927: на главном - только Map (указатель на память чтения живёт до Unmap), копия строк кадра,
            // уменьшение и BC1 - на фоне; Unmap и сброс текстуры - на главном, когда фон закончил
            CTimer t;
            t.Start();
            // net928: без WaitForIdle (прежний dg_map_texture ждал весь GPU - 38–91 мс): забор уже пройден
            shot->via_dg = dg_map_texture_ready(HW.get_context(CHW::IMM_CTX_ID), shot->staging, shot->mapped);
            if (!shot->mapped.pData && RHost().Frame().dwFrame <= shot->frame + 120)
            {
                ++it; // net928: D3D11 с DO_NOT_WAIT - ещё не готово, следующий кадр
                continue;
            }
            if (!shot->mapped.pData)
            {
                Msg("! save shot: map failed");
                _RELEASE(shot->staging);
                it = s_shots.erase(it);
                continue;
            }
            Msg("~ save: screenshot map %.1f ms (%u frames after the copy)", t.GetElapsed_sec() * 1000.f,
                RHost().Frame().dwFrame - shot->frame);
            shot->stage.store(1, std::memory_order_release);
            xray::resources::run_background([shot] {
                CTimer bt;
                bt.Start();
                const D3D_TEXTURE2D_DESC& d = shot->desc;
                if (SUCCEEDED(shot->image.Initialize2D(d.Format, d.Width, d.Height, 1, 1)))
                {
                    const DirectX::Image* img = shot->image.GetImage(0, 0, 0);
                    const size_t row = std::min<size_t>(img->rowPitch, shot->mapped.RowPitch);
                    const size_t rows = img->rowPitch ? img->slicePitch / img->rowPitch : 0;
                    for (size_t y = 0; y < rows; ++y)
                        std::memcpy(img->pixels + y * img->rowPitch,
                            static_cast<const u8*>(shot->mapped.pData) + y * shot->mapped.RowPitch, row);
                    shot->ok = SUCCEEDED(gamesave_encode(*img, shot->blob));
                }
                shot->image.Release();
                Msg("~ save: screenshot copy+encode in background %.1f ms", bt.GetElapsed_sec() * 1000.f);
                shot->stage.store(2, std::memory_order_release);
            });
            ++it;
            continue;
        }
        if (shot->stage.load(std::memory_order_acquire) != 2)
        {
            ++it;
            continue;
        }
        dg_unmap_texture(HW.get_context(CHW::IMM_CTX_ID), shot->staging, shot->via_dg); // net927
        _RELEASE(shot->staging);
        if (shot->ok)
        {
            if (IWriter* fs = FS.w_open(shot->name))
            {
                fs->w(shot->blob.GetBufferPointer(), shot->blob.GetBufferSize());
                FS.w_close(fs);
            }
        }
        else
            Msg("! save shot: encode failed for [%s]", shot->name);
        it = s_shots.erase(it);
    }
}

void gamesave_shot_shutdown()
{
    for (auto& shot : s_shots)
    {
        while (shot->stage.load(std::memory_order_acquire) == 1)
            Sleep(1);
        if (shot->mapped.pData && shot->staging)
            dg_unmap_texture(HW.get_context(CHW::IMM_CTX_ID), shot->staging, shot->via_dg); // net927
        _RELEASE(shot->staging);
    }
    s_shots.clear();
    if (s_shot_fence)
    {
        dg::fence_release(s_shot_fence);
        s_shot_fence = nullptr;
    }
}

void CRender::Screenshot(ScreenshotMode mode /*= SM_NORMAL*/, pcstr name /*= nullptr*/)
{
    rhi::Resource* pSrcTexture = rhi::view_resource(Target->get_base_rt()); // net835

    if (!pSrcTexture)
    {
        Log("! Failed to make a screenshot: couldn't obtain base RT resource");
        return;
    }

    if (mode == IRender::SM_FOR_GAMESAVE) // net926: без ожидания GPU и без сжатия в кадре
    {
        if (!gamesave_shot_begin(pSrcTexture, name))
            Log("! Failed to make a save screenshot: couldn't copy the frame");
        _RELEASE(pSrcTexture);
        return;
    }

    // Load source texture
    DirectX::ScratchImage image;
    if (FAILED(capture_texture(pSrcTexture, image))) // net849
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
        DirectX::Blob saved;
        if (FAILED(gamesave_encode(*image.GetImage(0, 0, 0), saved))) // net926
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
    case IRender::SM_PNG_FILE: // net1173 (F5.2): xrFrame - весь кадр в PNG по полному пути
    {
        VERIFY(name);
        DirectX::Blob saved;
        if (FAILED(SaveToWICMemory(*image.GetImage(0, 0, 0), DirectX::WIC_FLAGS_NONE, GUID_ContainerFormatPng, saved)))
        {
            Log("! Failed to make a screenshot: PNG encode failed");
            goto _end_;
        }
        if (IWriter* fs = FS.w_open(name))
        {
            fs->w(saved.GetBufferPointer(), saved.GetBufferSize());
            FS.w_close(fs);
            Msg("* screenshot: %s (%ux%u)", name, unsigned(image.GetMetadata().width), unsigned(image.GetMetadata().height));
        }
        else
            Msg("! screenshot: can't write %s", name);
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

        rhi::Texture2D* pTex = Target->t_ss_async;
        dg_copy_resource(HW.get_context(CHW::IMM_CTX_ID), pTex, pSrcTexture); // net824

        D3D_MAPPED_TEXTURE2D MappedData;
        const bool map_dg = dg_map_texture(HW.get_context(CHW::IMM_CTX_ID), pTex, D3D_MAP_READ, MappedData); // net836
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
        dg_unmap_texture(HW.get_context(CHW::IMM_CTX_ID), pTex, map_dg); // net836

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
    rhi::Resource* resource = nullptr;
    if (rt.pSurface)
    {
        resource = rt.pSurface;
        resource->AddRef();
    }
    else if (rt.pRT)
        resource = rhi::view_resource(rt.pRT); // net835
    if (!resource)
        return false;

    DirectX::ScratchImage image;
    const HRESULT hr = capture_texture(resource, image); // net849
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
