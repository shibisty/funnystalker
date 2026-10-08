#include "stdafx.h"
#pragma hdrstop

#include "ResourceManager.h"
#include "Blender_Recorder.h"
#include "Blender.h"

namespace xray::render::RENDER_NAMESPACE
{
void fix_texture_name(pstr fn);

#if defined(USE_DX11) && defined(XR_RENDER_DG)
// net530: объёмный туман прозрачного (shaders/dg/dg_fog.h) - режим по смешиванию прохода, своя установка на проход
namespace
{
class cl_dg_fog_mode : public R_constant_setup
{
    float mode;
public:
    explicit cl_dg_fog_mode(float m) : mode(m) {}
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, mode, 0.f, 0.f, 0.f); }
};
cl_dg_fog_mode g_dg_fog_blend(1.f), g_dg_fog_add(2.f), g_dg_fog_mul(3.f);
} // namespace
#endif

void CBlender_Compile::r_Pass(LPCSTR _vs, LPCSTR _ps, bool bFog, BOOL bZtest, BOOL bZwrite,
    BOOL bABlend, D3DBLEND abSRC, D3DBLEND abDST, BOOL aTest, u32 aRef)
{
    RS.Invalidate();
    ctable.clear();
    passTextures.clear();
    passMatrices.clear();
    passConstants.clear();
    dwStage = 0;

    // Setup FF-units (Z-buffer, blender)
    PassSET_ZB(bZtest, bZwrite);
    PassSET_Blend(bABlend, abSRC, abDST, aTest, aRef);
    PassSET_LightFog(FALSE, bFog);

    // Create shaders
#if defined(USE_OGL)
    dest.pp = RImplementation.Resources->_CreatePP(_vs, _ps, "null", "null", "null");
    if (GLAD_GL_ARB_separate_shader_objects || !dest.pp->pp)
#endif
    {
        dest.ps = RImplementation.Resources->_CreatePS(_ps);
        ctable.merge(&dest.ps->constants);
        u32 flags = 0;
#if defined(USE_DX11)
        if (dest.ps->constants.dx9compatibility)
            flags |= D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY;
#endif
        dest.vs = RImplementation.Resources->_CreateVS(_vs, flags);
        ctable.merge(&dest.vs->constants);
        dest.gs = RImplementation.Resources->_CreateGS("null");
#ifdef USE_DX11
        dest.hs = RImplementation.Resources->_CreateHS("null");
        dest.ds = RImplementation.Resources->_CreateDS("null");
        dest.cs = RImplementation.Resources->_CreateCS("null");
#endif
    }
#if defined(USE_OGL)
    RImplementation.Resources->_LinkPP(dest);
    ctable.merge(&dest.pp->constants);
#endif

    // Last Stage - disable
    if (0 == xr_stricmp(_ps, "null"))
    {
        RS.SetTSS(0, D3DTSS_COLOROP, D3DTOP_DISABLE);
        RS.SetTSS(0, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    }
}

void CBlender_Compile::r_Constant(LPCSTR name, R_constant_setup* s)
{
    R_ASSERT(s);
    ref_constant C = ctable.get(name);
    if (C)
        C->handler = s;
}

void CBlender_Compile::r_ColorWriteEnable(bool cR, bool cG, bool cB, bool cA)
{
    u8 Mask = 0;
    Mask |= cR ? D3DCOLORWRITEENABLE_RED : 0;
    Mask |= cG ? D3DCOLORWRITEENABLE_GREEN : 0;
    Mask |= cB ? D3DCOLORWRITEENABLE_BLUE : 0;
    Mask |= cA ? D3DCOLORWRITEENABLE_ALPHA : 0;

    RS.SetRS(D3DRS_COLORWRITEENABLE, Mask);
    RS.SetRS(D3DRS_COLORWRITEENABLE1, Mask);
    RS.SetRS(D3DRS_COLORWRITEENABLE2, Mask);
    RS.SetRS(D3DRS_COLORWRITEENABLE3, Mask);
}

u32 CBlender_Compile::i_Sampler(LPCSTR _name) const
{
    string256 name;
    xr_strcpy(name, _name);
    fix_texture_name(name);

    // Find index
    ref_constant C = ctable.get(name, ctable.dx9compatibility ? RC_sampler : u16(-1));
    if (!C)
        return u32(-1);

    R_ASSERT(C->type == RC_sampler);
    u32 stage = C->samp.index;

    // Create texture
    // while (stage>=passTextures.size())	passTextures.push_back		(NULL);
    return stage;
}

void CBlender_Compile::i_Texture(u32 s, LPCSTR name)
{
    if (name)
        passTextures.emplace_back(s, ref_texture(RImplementation.Resources->_CreateTexture(name)));
}

void CBlender_Compile::i_Projective(u32 s, bool b)
{
    if (b)
        RS.SetTSS(s, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE | D3DTTFF_PROJECTED);
    else
        RS.SetTSS(s, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
}

void CBlender_Compile::i_Address(u32 s, u32 address)
{
    RS.SetSAMP(s, D3DSAMP_ADDRESSU, address);
    RS.SetSAMP(s, D3DSAMP_ADDRESSV, address);
    RS.SetSAMP(s, D3DSAMP_ADDRESSW, address);
}
void CBlender_Compile::i_BorderColor(u32 s, u32 color) { RS.SetSAMP(s, D3DSAMP_BORDERCOLOR, color); }
void CBlender_Compile::i_Filter_Min(u32 s, u32 f) { RS.SetSAMP(s, D3DSAMP_MINFILTER, f); }
void CBlender_Compile::i_Filter_Mip(u32 s, u32 f) { RS.SetSAMP(s, D3DSAMP_MIPFILTER, f); }
void CBlender_Compile::i_Filter_Mag(u32 s, u32 f) { RS.SetSAMP(s, D3DSAMP_MAGFILTER, f); }
void CBlender_Compile::i_Filter_Aniso(u32 s, u32 f) { RS.SetSAMP(s, D3DSAMP_MAXANISOTROPY, f); }
void CBlender_Compile::i_Filter(u32 s, u32 _min, u32 _mip, u32 _mag)
{
    i_Filter_Min(s, _min);
    i_Filter_Mip(s, _mip);
    i_Filter_Mag(s, _mag);
#if defined(USE_OGL)
    if (_min == D3DTEXF_ANISOTROPIC && _mag == D3DTEXF_ANISOTROPIC)
        i_Filter_Aniso(s, ps_r__tf_Anisotropic);
#endif
}

u32 CBlender_Compile::r_Sampler(
    LPCSTR _name, LPCSTR texture, bool b_ps1x_ProjectiveDivide, u32 address, u32 fmin, u32 fmip, u32 fmag)
{
    dwStage = i_Sampler(_name);
    if (u32(-1) != dwStage)
    {
#if defined(USE_DX11)
        r_dx11Texture(_name, texture, true);
#elif defined(USE_OGL)
        i_Texture(dwStage, texture);
#else
#   error No graphics API selected or enabled!
#endif

        // force ANISO-TF for "s_base"
        if ((0 == xr_strcmp(_name, "s_base")) && (fmin == D3DTEXF_LINEAR))
        {
            fmin = D3DTEXF_ANISOTROPIC;
            fmag = D3DTEXF_ANISOTROPIC;
        }

        if (0 == xr_strcmp(_name, "s_base_hud"))
        {
            fmin = D3DTEXF_GAUSSIANQUAD; // D3DTEXF_PYRAMIDALQUAD; //D3DTEXF_ANISOTROPIC; //D3DTEXF_LINEAR;
            // //D3DTEXF_POINT; //D3DTEXF_NONE
            fmag = D3DTEXF_GAUSSIANQUAD; // D3DTEXF_PYRAMIDALQUAD; //D3DTEXF_ANISOTROPIC; //D3DTEXF_LINEAR;
            // //D3DTEXF_POINT; //D3DTEXF_NONE;
        }

        if ((0 == xr_strcmp(_name, "s_detail")) && (fmin == D3DTEXF_LINEAR))
        {
            fmin = D3DTEXF_ANISOTROPIC;
            fmag = D3DTEXF_ANISOTROPIC;
        }

#if defined(USE_OGL)
        if (0 == xr_strcmp(_name, "s_position"))
        {
            address = D3DTADDRESS_CLAMP;
            fmin = D3DTEXF_POINT;
            fmip = D3DTEXF_NONE;
            fmag = D3DTEXF_POINT;
        }

        if (0 == xr_strcmp(_name, "s_smap"))
        {
            address = D3DTADDRESS_CLAMP;
            fmip = D3DTEXF_NONE;
        }
#endif

        // Sampler states
        i_Address(dwStage, address);
        i_Filter(dwStage, fmin, fmip, fmag);
        //.i_Filter				(dwStage,D3DTEXF_POINT,D3DTEXF_POINT,D3DTEXF_POINT); // show pixels
        if (dwStage < 4)
            i_Projective(dwStage, b_ps1x_ProjectiveDivide);
    }
    return dwStage;
}

void CBlender_Compile::r_Sampler_rtf(LPCSTR name, LPCSTR texture, bool b_ps1x_ProjectiveDivide)
{
    r_Sampler(name, texture, b_ps1x_ProjectiveDivide, D3DTADDRESS_CLAMP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
}
void CBlender_Compile::r_Sampler_clf(LPCSTR name, LPCSTR texture, bool b_ps1x_ProjectiveDivide)
{
    r_Sampler(name, texture, b_ps1x_ProjectiveDivide, D3DTADDRESS_CLAMP, D3DTEXF_LINEAR, D3DTEXF_NONE, D3DTEXF_LINEAR);
}
void CBlender_Compile::r_Sampler_clw(LPCSTR name, LPCSTR texture, bool b_ps1x_ProjectiveDivide)
{
    u32 s = r_Sampler(
        name, texture, b_ps1x_ProjectiveDivide, D3DTADDRESS_CLAMP, D3DTEXF_LINEAR, D3DTEXF_NONE, D3DTEXF_LINEAR);
    if (u32(-1) != s)
        RS.SetSAMP(s, D3DSAMP_ADDRESSW, D3DTADDRESS_WRAP);
}

void CBlender_Compile::r_End()
{
    SetMapping();
#if defined(USE_DX11) && defined(XR_RENDER_DG)
    // net530: шейдер прозрачного читает объёмный туман (dg_fog.h) - привязать его 3D-текстуру и выборку, если блендер
    // (в т.ч. скрипт .s) этого не сделал, и режим наложения по смешиванию прохода
    if (ref_constant F = ctable.get("s_dg_fog", ctable.dx9compatibility ? RC_dx11texture : u16(-1));
        F && F->type == RC_dx11texture)
    {
        bool bound = false;
        for (const auto& t : passTextures)
            bound = bound || t.first == F->samp.index;
        if (!bound)
            passTextures.emplace_back(F->samp.index, ref_texture(RImplementation.Resources->_CreateTexture("$user$dg_fog")));
        r_dx11Sampler("smp_rtlinear");
        R_constant_setup* mode = &g_dg_fog_blend;
        if (dg_blend_src == D3DBLEND_DESTCOLOR)
            mode = &g_dg_fog_mul;
        else if (dg_blend_dst == D3DBLEND_ONE)
            mode = &g_dg_fog_add;
        r_Constant("dg_fog_mode", mode);
    }
    // net537: таблица неба (атмосфера) - если шейдер её ждёт (sky2.ps, combine_1.ps); net542: и тон ЗП
    const auto bind_user = [&](pcstr name, pcstr tex) {
        ref_constant S = ctable.get(name, ctable.dx9compatibility ? RC_dx11texture : u16(-1));
        if (!S || S->type != RC_dx11texture)
            return;
        bool bound = false;
        for (const auto& t : passTextures)
            bound = bound || t.first == S->samp.index;
        if (!bound)
            passTextures.emplace_back(S->samp.index, ref_texture(RImplementation.Resources->_CreateTexture(tex)));
    };
    bind_user("s_dg_sky", "$user$dg_sky");
    bind_user("s_dg_sky_tone", "$user$dg_sky_tone");
    bind_user("s_dg_clouds", "$user$dg_clouds"); // net549
    bind_user("s_dg_cloud_shadow", "$user$dg_cloud_shadow"); // net558
    bind_user("s_dg_stars", "$user$dg_stars"); // net557
    bind_user("s_dg_star_cells", "$user$dg_star_cells");
    bind_user("s_dg_epi", "$user$dg_epi"); // net583: эпиполярные лучи (combine_1.ps, sky2.ps)
    bind_user("s_dg_plight", "$user$dg_plight"); // net718: свет сетки тумана для частиц (dg_fog.h)
    bind_user("s_dg_moon", "sky\\dg_moon"); // net591: текстура луны (sky2.ps)
    bind_user("s_dg_rain", "$user$smap_rain"); // net624: карта дождя - завеса капель (combine_1.ps)
#endif
    dest.constants = RImplementation.Resources->_CreateConstantTable(ctable);
    dest.state = RImplementation.Resources->_CreateState(RS.GetContainer());
    dest.T = RImplementation.Resources->_CreateTextureList(passTextures);
    dest.C = nullptr;
    dest.M = nullptr;
    SH->passes.push_back(RImplementation.Resources->_CreatePass(dest));
}
} // namespace xray::render::RENDER_NAMESPACE
