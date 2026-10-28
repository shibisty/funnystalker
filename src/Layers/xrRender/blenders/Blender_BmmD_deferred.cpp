#include "stdafx.h"
#pragma hdrstop

#include "Blender_BmmD.h"
#include "uber_deffer.h"

namespace xray::render::RENDER_NAMESPACE
{
#ifdef XR_RENDER_DG
// net1010 (dg_plan §3.20, шаг 4б): глубина параллакса земли по зонам - класс детального слоя по имени текстуры
// (configs\dg_terrain_relief.ltx, [classes]: подстрока имени = ground | asphalt | stone | other; первая подходящая),
// множитель класса - переменная консоли (r_pom_t_*, на лету). Константа dg_terrain_cls - своя у каждого набора
// классов (4 слоя x 4 класса = 256 наборов): обработчик читает множители при каждой установке
namespace
{
xr_vector<std::pair<xr_string, u32>>& terrain_relief_rules()
{
    static xr_vector<std::pair<xr_string, u32>> rules;
    static bool loaded = false;
    if (loaded)
        return rules;
    loaded = true;
    string_path fn;
    if (FS.exist(fn, "$game_config$", "dg_terrain_relief.ltx"))
    {
        CInifile ini(fn);
        if (ini.section_exist("classes"))
            for (const auto& item : ini.r_section("classes").Data)
            {
                if (!item.first.c_str() || !item.second.c_str())
                    continue;
                string256 key, cls;
                xr_strcpy(key, item.first.c_str());
                xr_strlwr(key);
                for (char* c = key; *c; ++c)
                    if (*c == '/')
                        *c = '\\';
                xr_strcpy(cls, item.second.c_str());
                xr_strlwr(cls);
                const u32 id = strstr(cls, "asphalt") ? 1u : strstr(cls, "stone") ? 2u : strstr(cls, "other") ? 3u : 0u;
                rules.emplace_back(key, id);
            }
    }
    else
    {
        // без файла - встроенные правила для Зова Припяти
        rules.emplace_back("detail_grnd_asphalt", 1u);
        rules.emplace_back("detail_grnd_plates", 1u);
        rules.emplace_back("detail_bitum", 1u);
        rules.emplace_back("detail_grnd_pebbles", 2u);
        rules.emplace_back("detail_grnd_cracked", 2u);
        rules.emplace_back("detail_rocks", 2u);
    }
    Msg("* dg: terrain relief classes - %u rule(s) (%s)", u32(rules.size()), rules.empty() ? "none" : "dg_terrain_relief.ltx or built-in");
    return rules;
}

u32 terrain_relief_class(pcstr texture)
{
    string256 t;
    xr_strcpy(t, texture ? texture : "");
    xr_strlwr(t);
    for (const auto& [key, id] : terrain_relief_rules())
        if (strstr(t, key.c_str()))
            return id;
    return 0u;
}

class cl_dg_terrain_cls : public R_constant_setup
{
public:
    u32 cls[4]{};
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float k[4] = {ps_r_pom_t_ground, ps_r_pom_t_asphalt, ps_r_pom_t_stone, ps_r_pom_t_other};
        cmd_list.set_c(C, k[cls[0]], k[cls[1]], k[cls[2]], k[cls[3]]);
    }
};

R_constant_setup* terrain_relief_binder(pcstr r, pcstr g, pcstr b, pcstr a)
{
    static cl_dg_terrain_cls binders[256];
    const u32 c[4] = {terrain_relief_class(r), terrain_relief_class(g), terrain_relief_class(b), terrain_relief_class(a)};
    cl_dg_terrain_cls& x = binders[c[0] | (c[1] << 2) | (c[2] << 4) | (c[3] << 6)];
    for (u32 i = 0; i < 4; ++i)
        x.cls[i] = c[i];
    return &x;
}
} // namespace
#endif

CBlender_BmmD::CBlender_BmmD()
{
    description.CLS = B_BmmD;
    xr_strcpy(oT2_Name, "$null");
    xr_strcpy(oT2_xform, "$null");
    description.version = 3;
    xr_strcpy(oR_Name, "detail" DELIMITER "detail_grnd_grass"); //"$null");
    xr_strcpy(oG_Name, "detail" DELIMITER "detail_grnd_asphalt"); //"$null");
    xr_strcpy(oB_Name, "detail" DELIMITER "detail_grnd_earth"); //"$null");
    xr_strcpy(oA_Name, "detail" DELIMITER "detail_grnd_yantar"); //"$null");
}

void CBlender_BmmD::Save(IWriter& fs)
{
    IBlender::Save(fs);
    xrPWRITE_MARKER(fs, "Detail map");
    xrPWRITE_PROP(fs, "Name", xrPID_TEXTURE, oT2_Name);
    xrPWRITE_PROP(fs, "Transform", xrPID_MATRIX, oT2_xform);
    xrPWRITE_PROP(fs, "R2-R", xrPID_TEXTURE, oR_Name);
    xrPWRITE_PROP(fs, "R2-G", xrPID_TEXTURE, oG_Name);
    xrPWRITE_PROP(fs, "R2-B", xrPID_TEXTURE, oB_Name);
    xrPWRITE_PROP(fs, "R2-A", xrPID_TEXTURE, oA_Name);
}

void CBlender_BmmD::Load(IReader& fs, u16 version)
{
    IBlender::Load(fs, version);
    if (version < 3)
    {
        xrPREAD_MARKER(fs);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oT2_Name);
        xrPREAD_PROP(fs, xrPID_MATRIX, oT2_xform);
    }
    else
    {
        xrPREAD_MARKER(fs);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oT2_Name);
        xrPREAD_PROP(fs, xrPID_MATRIX, oT2_xform);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oR_Name);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oG_Name);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oB_Name);
        xrPREAD_PROP(fs, xrPID_TEXTURE, oA_Name);
    }
}

LPCSTR CBlender_BmmD::getComment()
{
    return "LEVEL: Implicit**detail";
}

BOOL CBlender_BmmD::canBeDetailed()
{
    return TRUE;
}

BOOL CBlender_BmmD::canBeLMAPped()
{
    return TRUE;
}

BOOL CBlender_BmmD::canUseSteepParallax()
{
    return TRUE;
}

#if RENDER == R_R2
void CBlender_BmmD::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    // codepath is the same, only the shaders differ
    // ***only pixel shaders differ***
    string256 mask;
    strconcat(sizeof(mask), mask, C.L_textures[0].c_str(), "_mask");
    switch (C.iElement)
    {
    case SE_R2_NORMAL_HQ: // deffer
        uber_deffer(C, true, "impl", "impl", false, oT2_Name[0] ? oT2_Name : 0, true);
        C.r_Sampler("s_mask", mask);
        C.r_Sampler("s_lmap", C.L_textures[1]);

        C.r_Sampler(
            "s_dt_r", oR_Name, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, D3DTEXF_ANISOTROPIC);
        C.r_Sampler(
            "s_dt_g", oG_Name, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, D3DTEXF_ANISOTROPIC);
        C.r_Sampler(
            "s_dt_b", oB_Name, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, D3DTEXF_ANISOTROPIC);
        C.r_Sampler(
            "s_dt_a", oA_Name, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, D3DTEXF_ANISOTROPIC);

        C.r_Sampler("s_dn_r", strconcat(sizeof(mask), mask, oR_Name, "_bump"));
        C.r_Sampler("s_dn_g", strconcat(sizeof(mask), mask, oG_Name, "_bump"));
        C.r_Sampler("s_dn_b", strconcat(sizeof(mask), mask, oB_Name, "_bump"));
        C.r_Sampler("s_dn_a", strconcat(sizeof(mask), mask, oA_Name, "_bump"));

        if (C.bUseSteepParallax)
        {
            C.r_Sampler("s_dn_rX", strconcat(sizeof(mask), mask, oR_Name, "_bump#"));
            C.r_Sampler("s_dn_gX", strconcat(sizeof(mask), mask, oG_Name, "_bump#"));
            C.r_Sampler("s_dn_bX", strconcat(sizeof(mask), mask, oB_Name, "_bump#"));
            C.r_Sampler("s_dn_aX", strconcat(sizeof(mask), mask, oA_Name, "_bump#"));
        }

        C.r_End();
        break;
    case SE_R2_NORMAL_LQ: // deffer
        uber_deffer(C, false, "base", "impl", false, oT2_Name[0] ? oT2_Name : 0, true);
        C.r_Sampler("s_lmap", C.L_textures[1]);
        C.r_End();
        break;
    case SE_R2_SHADOW: // smap
        if (RImplementation.o.HW_smap)
            C.r_Pass("shadow_direct_base", "dumb", FALSE, TRUE, TRUE, FALSE);
        else
            C.r_Pass("shadow_direct_base", "shadow_direct_base", FALSE);
        C.r_Sampler("s_base", C.L_textures[0]);
        C.r_End();
        break;
    }
}
#elif RENDER==R_GL
//////////////////////////////////////////////////////////////////////////
// GL
//////////////////////////////////////////////////////////////////////////
void	CBlender_BmmD::Compile	(CBlender_Compile& C)
{
	IBlender::Compile		(C);
	// codepath is the same, only the shaders differ
	// ***only pixel shaders differ***
	string256				mask;
	strconcat				(sizeof(mask),mask,C.L_textures[0].c_str(),"_mask");
	switch(C.iElement)
	{
	case SE_R2_NORMAL_HQ: 		// deffer
		uber_deffer		(C, true,	"impl","impl",false,oT2_Name[0]?oT2_Name:0,true);
		C.r_Sampler		("s_mask",	mask);
		C.r_Sampler		("s_lmap",	C.L_textures[1]);

		C.r_Sampler		("s_dt_r",	oR_Name,	false,	D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,	D3DTEXF_ANISOTROPIC);
		C.r_Sampler		("s_dt_g",	oG_Name,	false,	D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,	D3DTEXF_ANISOTROPIC);
		C.r_Sampler		("s_dt_b",	oB_Name,	false,	D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,	D3DTEXF_ANISOTROPIC);
		C.r_Sampler		("s_dt_a",	oA_Name,	false,	D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,	D3DTEXF_ANISOTROPIC);

		C.r_Sampler		("s_dn_r",	strconcat(sizeof(mask),mask,oR_Name,"_bump") );
		C.r_Sampler		("s_dn_g",	strconcat(sizeof(mask),mask,oG_Name,"_bump") );
		C.r_Sampler		("s_dn_b",	strconcat(sizeof(mask),mask,oB_Name,"_bump") );
		C.r_Sampler		("s_dn_a",	strconcat(sizeof(mask),mask,oA_Name,"_bump") );

        if (C.bUseSteepParallax)
        {
		    C.r_Sampler	("s_dn_rX",	strconcat(sizeof(mask),mask,oR_Name,"_bump#") );
		    C.r_Sampler	("s_dn_gX",	strconcat(sizeof(mask),mask,oG_Name,"_bump#") );
		    C.r_Sampler	("s_dn_bX",	strconcat(sizeof(mask),mask,oB_Name,"_bump#") );
		    C.r_Sampler	("s_dn_aX",	strconcat(sizeof(mask),mask,oA_Name,"_bump#") );
        }

		C.r_Stencil		( TRUE,D3DCMP_ALWAYS,0xff,0x7f,D3DSTENCILOP_KEEP,D3DSTENCILOP_REPLACE,D3DSTENCILOP_KEEP);
		C.r_StencilRef	(0x01);

		C.r_End			();
		break;
	case SE_R2_NORMAL_LQ: 		// deffer
		uber_deffer		(C, false,	"base","impl",false,oT2_Name[0]?oT2_Name:0,true);

		C.r_Sampler		("s_lmap",	C.L_textures[1]);

		C.r_Stencil		( TRUE,D3DCMP_ALWAYS,0xff,0x7f,D3DSTENCILOP_KEEP,D3DSTENCILOP_REPLACE,D3DSTENCILOP_KEEP);
		C.r_StencilRef	(0x01);

		C.r_End			();
		break;
	case SE_R2_SHADOW:			// smap
		//if (RImplementation.o.HW_smap)	C.r_Pass	("shadow_direct_base","dumb",	FALSE,TRUE,TRUE,FALSE);
		//else							C.r_Pass	("shadow_direct_base","shadow_direct_base",FALSE);
		C.r_Pass	("shadow_direct_base","null",	FALSE,TRUE,TRUE,FALSE);
		C.r_ColorWriteEnable(false, false, false, false);
		C.r_End			();
		break;
	}
}
#else
void CBlender_BmmD::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    // codepath is the same, only the shaders differ
    // ***only pixel shaders differ***
    string256 mask;
    strconcat(sizeof(mask), mask, C.L_textures[0].c_str(), "_mask");
    switch (C.iElement)
    {
    case SE_R2_NORMAL_HQ: // deffer
        uber_deffer(C, true, "impl", "impl", false, oT2_Name[0] ? oT2_Name : 0, true);
        // C.r_Sampler		("s_mask",	mask);
        // C.r_Sampler		("s_lmap",	C.L_textures[1]);

        // C.r_Sampler		("s_dt_r",	oR_Name,	false,	D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,
        // D3DTEXF_ANISOTROPIC);
        // C.r_Sampler		("s_dt_g",	oG_Name,	false,	D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,
        // D3DTEXF_ANISOTROPIC);
        // C.r_Sampler		("s_dt_b",	oB_Name,	false,	D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,
        // D3DTEXF_ANISOTROPIC);
        // C.r_Sampler		("s_dt_a",	oA_Name,	false,	D3DTADDRESS_WRAP,	D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,
        // D3DTEXF_ANISOTROPIC);

        // C.r_Sampler		("s_dn_r",	strconcat(sizeof(mask),mask,oR_Name,"_bump")	);
        // C.r_Sampler		("s_dn_g",	strconcat(sizeof(mask),mask,oG_Name,"_bump") );
        // C.r_Sampler		("s_dn_b",	strconcat(sizeof(mask),mask,oB_Name,"_bump") );
        // C.r_Sampler		("s_dn_a",	strconcat(sizeof(mask),mask,oA_Name,"_bump") );

        C.r_dx11Texture("s_mask", mask);
        C.r_dx11Texture("s_lmap", C.L_textures[1]);

        C.r_dx11Texture("s_dt_r", oR_Name);
        C.r_dx11Texture("s_dt_g", oG_Name);
        C.r_dx11Texture("s_dt_b", oB_Name);
        C.r_dx11Texture("s_dt_a", oA_Name);

        C.r_dx11Texture("s_dn_r", strconcat(sizeof(mask), mask, oR_Name, "_bump"));
        C.r_dx11Texture("s_dn_g", strconcat(sizeof(mask), mask, oG_Name, "_bump"));
        C.r_dx11Texture("s_dn_b", strconcat(sizeof(mask), mask, oB_Name, "_bump"));
        C.r_dx11Texture("s_dn_a", strconcat(sizeof(mask), mask, oA_Name, "_bump"));
#ifdef XR_RENDER_DG
        C.r_dx11Texture("s_grass_far", "$user$grass_far"); // net459 (G2): трава в цвете земли
        C.r_dx11Texture("s_ground_h", "$user$ground_h"); // net1053: низины и сток для воды в швах
#endif

#ifdef XR_RENDER_DG
        // net1009 (dg_plan §3.20, шаг 4): параллакс земли - высоты детальных слоёв (альфа bump#) нужны всегда
        if (true)
#else
        if (C.bUseSteepParallax)
#endif
        {
            C.r_dx11Texture("s_dn_rX", strconcat(sizeof(mask), mask, oR_Name, "_bump#"));
            C.r_dx11Texture("s_dn_gX", strconcat(sizeof(mask), mask, oG_Name, "_bump#"));
            C.r_dx11Texture("s_dn_bX", strconcat(sizeof(mask), mask, oB_Name, "_bump#"));
            C.r_dx11Texture("s_dn_aX", strconcat(sizeof(mask), mask, oA_Name, "_bump#"));
        }
#ifdef XR_RENDER_DG
        C.r_Constant("dg_terrain_cls", terrain_relief_binder(oR_Name, oG_Name, oB_Name, oA_Name)); // net1010
#endif

        C.r_dx11Sampler("smp_base");
        C.r_dx11Sampler("smp_linear");

        C.r_Stencil(TRUE, D3DCMP_ALWAYS, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        C.r_StencilRef(0x01);

        C.r_End();
        break;
    case SE_R2_NORMAL_LQ: // deffer
        uber_deffer(C, false, "base", "impl", false, oT2_Name[0] ? oT2_Name : 0, true);

        // C.r_Sampler		("s_lmap",	C.L_textures[1]);

        C.r_dx11Texture("s_lmap", C.L_textures[1]);
        C.r_dx11Sampler("smp_linear");

        C.r_Stencil(TRUE, D3DCMP_ALWAYS, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        C.r_StencilRef(0x01);

        C.r_End();
        break;
    case SE_R2_SHADOW: // smap
        // if (RImplementation.o.HW_smap)	C.r_Pass	("shadow_direct_base","dumb",	FALSE,TRUE,TRUE,FALSE);
        // else							C.r_Pass	("shadow_direct_base","shadow_direct_base",FALSE);
#ifdef XR_RENDER_DG
        // net1043 (T7): тень земли - с тем же смещением детальных слоёв, что в G-буфере (tess_shadow.ds)
        if (RImplementation.o.tessellation && ps_r_pom_t_tess && (C.bDetail_Diffuse || C.bDetail_Bump))
        {
            const char* params = "(TESS_HM,DG_POM_TESS,DG_TERRAIN_TESS,USE_TDETAIL,)";
            RImplementation.addShaderOption("TESS_HM", "1");
            RImplementation.addShaderOption("DG_POM_TESS", "1");
            RImplementation.addShaderOption("DG_TERRAIN_TESS", "1");
            RImplementation.addShaderOption("USE_TDETAIL", "1");
            string256 vs, hs, ds;
            strconcat(sizeof(vs), vs, "deffer_base_bump", params);
            strconcat(sizeof(hs), hs, "DX11" DELIMITER "tess", params);
            strconcat(sizeof(ds), ds, "DX11" DELIMITER "tess_shadow", params);
            C.r_TessPass(vs, hs, ds, "null", "dumb", FALSE, TRUE, TRUE, FALSE);
            RImplementation.clearAllShaderOptions();
            C.r_dx11Texture("s_mask", mask);
            C.r_dx11Texture("s_dn_rX", strconcat(sizeof(mask), mask, oR_Name, "_bump#"));
            C.r_dx11Texture("s_dn_gX", strconcat(sizeof(mask), mask, oG_Name, "_bump#"));
            C.r_dx11Texture("s_dn_bX", strconcat(sizeof(mask), mask, oB_Name, "_bump#"));
            C.r_dx11Texture("s_dn_aX", strconcat(sizeof(mask), mask, oA_Name, "_bump#"));
            C.r_Constant("dg_terrain_cls", terrain_relief_binder(oR_Name, oG_Name, oB_Name, oA_Name));
            const u32 stage = C.r_dx11Sampler("smp_bump_ds");
            if (stage != u32(-1))
            {
                C.i_Address(stage, D3DTADDRESS_WRAP);
                C.i_dx11FilterAnizo(stage, TRUE);
            }
        }
        else
#endif
        C.r_Pass("shadow_direct_base", "dumb", FALSE, TRUE, TRUE, FALSE);
        // C.r_Sampler		("s_base",C.L_textures[0]);
        C.r_dx11Texture("s_base", C.L_textures[0]);
        C.r_dx11Sampler("smp_base");
        C.r_dx11Sampler("smp_linear");
        C.r_ColorWriteEnable(false, false, false, false);
        C.r_End();
        break;
    }
}
#endif
} // namespace xray::render::RENDER_NAMESPACE
