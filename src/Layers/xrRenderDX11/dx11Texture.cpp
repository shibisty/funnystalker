#include "stdafx.h"
#pragma hdrstop

#include <DirectXTex.h>

#include "xrResources/Resources.h" // net911 (RS1): поиск, открытие и учёт загрузки текстуры

#ifdef XR_RENDER_DG
#include "Layers/xrRenderPC_DG/dg_diligent.h" // net424 (B4, DG фаза 2.2 (б)): текстуры в обёртках Diligent
#endif

namespace xray::render::RENDER_NAMESPACE
{
void fix_texture_name(pstr fn)
{
    pstr _ext = strext(fn);
    if (_ext && (!xr_stricmp(_ext, ".tga") || !xr_stricmp(_ext, ".dds") || !xr_stricmp(_ext, ".bmp") ||
        !xr_stricmp(_ext, ".ogm")))
    {
        *_ext = 0;
    }
}

int get_texture_load_lod(LPCSTR fn)
{
    CInifile::Sect& sect = pSettings->r_section("reduce_lod_texture_list");
    auto it_ = sect.Data.cbegin();
    auto it_e_ = sect.Data.cend();
    static bool enough_address_space_available = RHost().IsEnoughAddressSpaceAvailable();

    auto it = it_;
    auto it_e = it_e_;

    for (; it != it_e; ++it)
    {
        if (strstr(fn, it->first.c_str()))
        {
            if (RHost().TextureLOD() < 1)
            {
                if (enough_address_space_available)
                    return 0;
                else
                    return 1;
            }
            else if (RHost().TextureLOD() < 3)
                return 1;
            else
                return 2;
        }
    }

    if (RHost().TextureLOD() < 2)
    {
        //if (enough_address_space_available)
        return 0;
        //else
        //    return 1;
    }
    else if (RHost().TextureLOD() < 4)
        return 1;
    else
        return 2;
}

u32 calc_texture_size(int lod, u32 mip_cnt, size_t orig_size)
{
    if (1 == mip_cnt)
        return orig_size;

    int _lod = lod;
    float res = float(orig_size);

    while (_lod > 0)
    {
        --_lod;
        res -= res / 1.333f;
    }
    return iFloor(res);
}

//////////////////////////////////////////////////////////////////////
// Utility pack
//////////////////////////////////////////////////////////////////////

IC void Reduce(size_t& w, size_t& h, size_t& l, int skip)
{
    while ((l > 1) && skip)
    {
        w /= 2;
        h /= 2;
        l -= 1;

        skip--;
    }
    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
}

rhi::Texture* CRender::texture_load(LPCSTR fRName, u32& ret_msize)
{
    ret_msize = 0;
    R_ASSERT1_CURE(fRName && fRName[0], { return nullptr; });
    namespace res = xray::resources;
    res::LoadScope res_scope(res::Kind::texture, fRName); // net911 (RS1)

    rhi::Texture* pTexture2D{};
    string_path fn;
    {
        // make file name
        string_path fname;
        xr_strcpy(fname, fRName);
        fix_texture_name(fname);

        // Call to FS.exist WRITES to fn !

        if (!FS.exist(fn, "$game_textures$", fname, ".dds") && strstr(fname, "_bump"))
        {
            Msg("! Fallback to default bump map: %s", fname);
            if (strstr(fname, "_bump#"))
                R_ASSERT1_CURE(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump#", ".dds"), return nullptr);
            else
                R_ASSERT1_CURE(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump", ".dds"), return nullptr);
        }
        else
        {
            // net911 (RS1): папки поиска текстуры - правило xrResources ($level$, $game_saves$, $game_textures$)
            const bool exist = res::resolve(res::Kind::texture, fname, ".dds", fn);

            if (!exist)
            {
                Msg("! Can't find texture '%s'", fname);
                if (!FS.exist(fn, "$game_textures$", "ed\\ed_not_existing_texture", ".dds"))
                    return nullptr;
            }
        }
    }

    // Load and get header
    IReader* S = res::open(res::Kind::texture, fRName, fn); // net911 (RS1)
    R_ASSERT3_CURE(S, "Can't open texture", fn, { res_scope.fail(); return nullptr; });

    size_t img_size = S->length();
#ifdef DEBUG
    Msg("* Loaded: %s[%zu]", fn, img_size);
#endif // DEBUG

    DirectX::DDS_FLAGS dds_flags{ DirectX::DDS_FLAGS_PERMISSIVE };

    for (int i = 1; i <= 3; ++i) // 3 attempts
    {
        DirectX::TexMetadata IMG;
        DirectX::ScratchImage texture;
        auto hresult = LoadFromDDSMemory(static_cast<u8*>(S->pointer()), img_size, dds_flags, &IMG, texture);

        R_ASSERT3_CURE(SUCCEEDED(hresult), "Failed to load texture from memory", fn,
        {
            res::close(S);
            res_scope.fail();
            return nullptr;
        });

        // Check for LMAP and compress if needed
        xr_strlwr(fn);

        const int img_loaded_lod = get_texture_load_lod(fn);

        size_t mip_lod = 0;
        if (img_loaded_lod && !IMG.IsCubemap())
        {
            const auto old_mipmap_cnt = IMG.mipLevels;
            Reduce(IMG.width, IMG.height, IMG.mipLevels, img_loaded_lod);
            mip_lod = old_mipmap_cnt - IMG.mipLevels;
        }

        // DirectX requires compressed texture size to be
        // a multiple of 4. Make sure to meet this requirement.
        if (DirectX::IsCompressed(IMG.format))
        {
            IMG.width = (IMG.width + 3u) & ~0x3u;
            IMG.height = (IMG.height + 3u) & ~0x3u;
        }

#ifdef XR_RENDER_DG
        // net793 (A3.5.1): текстуру создаёт Diligent - подресурсы (срез, мип) из ScratchImage; не по силам (формат,
        // 1D) - как раньше: DirectXTex и обёртка
        if (IMG.dimension != DirectX::TEX_DIMENSION_TEXTURE1D)
        {
            const bool volume = IMG.dimension == DirectX::TEX_DIMENSION_TEXTURE3D;
            const size_t arrays = volume ? 1 : IMG.arraySize;
            xr_vector<dg::TextureSubData> subs;
            subs.reserve(arrays * IMG.mipLevels);
            bool ok = true;
            for (size_t a = 0; a < arrays && ok; ++a)
            {
                for (size_t m = 0; m < IMG.mipLevels; ++m)
                {
                    const DirectX::Image* im = texture.GetImage(m + mip_lod, volume ? 0 : a, 0);
                    if (!im)
                    {
                        ok = false;
                        break;
                    }
                    subs.push_back({ im->pixels, u32(im->rowPitch), u32(im->slicePitch) });
                }
            }
            if (ok)
            {
                dg::TextureInit init;
                init.width = u32(IMG.width);
                init.height = u32(IMG.height);
                init.depth = volume ? u32(IMG.depth) : 1;
                init.array_size = u32(arrays);
                init.mip_levels = u32(IMG.mipLevels);
                init.dxgi_format = int(IMG.format);
                init.cube = IMG.IsCubemap();
                init.volume = volume;
                init.subs = subs.data();
                pTexture2D = dg::create_texture_immutable(init, fn);
            }
            if (pTexture2D)
            {
                ret_msize = calc_texture_size(img_loaded_lod, IMG.mipLevels, img_size);
                break;
            }
        }
        hresult = E_FAIL; // net847: родного пути (DirectXTex -> D3D11) нет - следующая попытка с другими флагами DDS
#else
        hresult = CreateTextureEx(HW.pDevice, texture.GetImages() + mip_lod, texture.GetImageCount(), IMG,
            D3D_USAGE_IMMUTABLE, D3D_BIND_SHADER_RESOURCE, 0, IMG.miscFlags, DirectX::CREATETEX_DEFAULT,
            &pTexture2D);
#endif

        if (SUCCEEDED(hresult))
        {
            // OK
            ret_msize = calc_texture_size(img_loaded_lod, IMG.mipLevels, img_size);
            break;
        }

        if (i == 1)
            dds_flags |= DirectX::DDS_FLAGS::DDS_FLAGS_NO_16BPP; // System isn't WDDM 1.2 compliant
        else if (i == 2)
            dds_flags |= DirectX::DDS_FLAGS::DDS_FLAGS_FORCE_RGB; // Not even WDDM 1.1 compliant
        else if (i == 3)
            Msg("! Could not load texture [%s] after %d attempts", fn, i);
        else
        {
            NODEFAULT;
        }
    }

    res::close(S);
    if (pTexture2D)
        res_scope.bytes(ret_msize);
    else
        res_scope.fail();
    return pTexture2D;
}
} // namespace xray::render::RENDER_NAMESPACE
