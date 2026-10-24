#include "stdafx.h"
#include "uber_deffer.h"

namespace xray::render::RENDER_NAMESPACE
{
void fix_texture_name(pstr fn);

#ifdef XR_RENDER_DG
// net703 (S4.0a, dg_plan 3.9-3.14 «Поверхности»): классы поверхностей по имени текстуры - configs\dg_surfaces.ltx:
// секция = класс; define - опция шейдера (DG_SKIN, DG_SURF_WINDOW...), vspec - для каких вершинных путей (model,
// base, impl...; пусто - для всех), include - части имени (любая), exclude - части имени, при которых не класс.
// Нет файла - встроенный класс кожи (net486/496: лица людей и голокожие мутанты)
struct DgSurfaceClass
{
    xr_string name, define;
    xr_vector<xr_string> vspec, include, exclude;
};

static void dg_lower_path(pstr t)
{
    for (char* p = t; *p; ++p)
    {
        *p = char(tolower(u8(*p))); // net761: символ > 127 (кириллица) - не отрицательный
        if (*p == '/')
            *p = '\\';
    }
}

static void dg_split_list(pcstr value, xr_vector<xr_string>& out)
{
    if (!value)
        return;
    const int n = _GetItemCount(value);
    for (int k = 0; k < n; ++k)
    {
        string256 item;
        _GetItem(value, k, item);
        if (!item[0])
            continue;
        dg_lower_path(item);
        out.emplace_back(item);
    }
}

static const xr_vector<DgSurfaceClass>& dg_surface_classes()
{
    static xr_vector<DgSurfaceClass> classes;
    static bool loaded = false;
    if (loaded)
        return classes;
    loaded = true;
    string_path fn;
    if (FS.exist(fn, "$game_config$", "dg_surfaces.ltx"))
    {
        CInifile ini(fn);
        for (const CInifile::Sect* sect : ini.sections())
        {
            DgSurfaceClass c;
            c.name = sect->Name.c_str();
            for (const auto& item : sect->Data)
            {
                pcstr key = item.first.c_str();
                pcstr value = item.second.c_str();
                if (!key)
                    continue;
                if (0 == xr_strcmp(key, "define") && value)
                    c.define = value;
                else if (0 == xr_strcmp(key, "vspec"))
                    dg_split_list(value, c.vspec);
                else if (0 == xr_strcmp(key, "include"))
                    dg_split_list(value, c.include);
                else if (0 == xr_strcmp(key, "exclude"))
                    dg_split_list(value, c.exclude);
            }
            if (!c.define.empty() && !c.include.empty())
                classes.push_back(std::move(c));
            else
                Msg("! dg: surface class [%s] skipped - no define or include", sect->Name.c_str());
        }
    }
    if (classes.empty())
    {
        DgSurfaceClass skin;
        skin.name = "skin";
        skin.define = "DG_SKIN";
        skin.vspec = {"model"};
        skin.include = {"act\\act_face", "act\\act_krovosos", "act\\act_dog_red", "act\\act_dogs_",
            "act\\act_psevdogigant", "act\\act_plot", "act\\act_himera", "act\\act_tushkan"};
        skin.exclude = {"mask", "glass", "teeth", "fur", "grill"};
        classes.push_back(std::move(skin));
    }
    string512 names{};
    for (const auto& c : classes)
    {
        xr_strcat(names, " ");
        xr_strcat(names, c.name.c_str());
    }
    Msg("* dg: surface classes %u (%s):%s", u32(classes.size()), FS.exist(fn, "$game_config$", "dg_surfaces.ltx") ?
        "dg_surfaces.ltx" : "built-in", names);
    return classes;
}

static const DgSurfaceClass* dg_surface_class(pcstr texture, pcstr vspec)
{
    string256 t;
    xr_strcpy(t, texture);
    dg_lower_path(t);
    for (const auto& c : dg_surface_classes())
    {
        if (!c.vspec.empty() &&
            std::none_of(c.vspec.begin(), c.vspec.end(), [&](const xr_string& v) { return 0 == xr_strcmp(v.c_str(), vspec); }))
            continue;
        if (std::none_of(c.include.begin(), c.include.end(), [&](const xr_string& v) { return strstr(t, v.c_str()); }))
            continue;
        if (std::any_of(c.exclude.begin(), c.exclude.end(), [&](const xr_string& v) { return strstr(t, v.c_str()); }))
            continue;
        return &c;
    }
    return nullptr;
}
#endif

#ifdef XR_RENDER_DG
// net1013 (dg_plan §3.20, шаг 6а/6б/6в): параллакс по материалам - класс текстуры (кирпич, бетон, металл, плитка, дерево,
// штукатурка, стекло, прочее) по configs\dg_pom_materials.ltx ([classes]: подстрока имени = класс, первая подходящая;
// нет файла - по папкам ЗП), своя строка текстуры - [textures]: имя = глубина[, тень]. Константа dg_pom_mat прохода
// (x множитель глубины, y множитель тени): обработчик текстуры читает переменные класса при каждой установке - на лету
namespace
{
constexpr u32 POM_CLASSES = 8;
constexpr pcstr pom_class_names[POM_CLASSES] = {"brick", "concrete", "metal", "tile", "wood", "plaster", "glass", "other"};

u32 pom_class_id(pcstr s)
{
    for (u32 i = 0; i < POM_CLASSES; ++i)
        if (strstr(s, pom_class_names[i]))
            return i;
    return POM_CLASSES - 1;
}

struct PomMaterialRules
{
    xr_vector<std::pair<xr_string, u32>> classes;
    xr_map<xr_string, Fvector2> textures; // глубина, тень (< 0 - как у класса)
};

const PomMaterialRules& pom_material_rules()
{
    static PomMaterialRules r;
    static bool loaded = false;
    if (loaded)
        return r;
    loaded = true;
    const auto low = [](pcstr in, string256& out) {
        xr_strcpy(out, in ? in : "");
        xr_strlwr(out);
        for (char* c = out; *c; ++c)
            if (*c == '/')
                *c = '\\';
    };
    string_path fn;
    if (FS.exist(fn, "$game_config$", "dg_pom_materials.ltx"))
    {
        CInifile ini(fn);
        if (ini.section_exist("classes"))
            for (const auto& item : ini.r_section("classes").Data)
                if (item.first.c_str() && item.second.c_str())
                {
                    string256 k, v;
                    low(item.first.c_str(), k);
                    low(item.second.c_str(), v);
                    r.classes.emplace_back(k, pom_class_id(v));
                }
        if (ini.section_exist("textures"))
            for (const auto& item : ini.r_section("textures").Data)
                if (item.first.c_str() && item.second.c_str())
                {
                    string256 k;
                    low(item.first.c_str(), k);
                    Fvector2 v{-1.f, -1.f};
                    sscanf(item.second.c_str(), "%f , %f", &v.x, &v.y);
                    r.textures[k] = v;
                }
    }
    else
    {
        const std::pair<pcstr, u32> builtin[] = {{"briks\\", 0}, {"crete\\", 1}, {"wall\\", 1}, {"beton", 1}, {"mtl\\", 2},
            {"veh\\", 2}, {"tile\\", 3}, {"floor\\", 3}, {"wood\\", 4}, {"door\\", 4}, {"stucco", 5}, {"glas", 6}};
        for (const auto& [k, id] : builtin)
            r.classes.emplace_back(k, id);
    }
    Msg("* dg: pom materials - %u class rule(s), %u texture(s)", u32(r.classes.size()), u32(r.textures.size()));
    return r;
}

class cl_dg_pom_mat : public R_constant_setup
{
public:
    u32 cls = POM_CLASSES - 1;
    Fvector2 own{-1.f, -1.f};
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float depth = own.x >= 0.f ? own.x : ps_r_pom_m_depth[cls];
        const float shadow = own.y >= 0.f ? own.y : ps_r_pom_m_shadow[cls];
        cmd_list.set_c(C, depth, shadow, float(cls), 0.f);
    }
};

R_constant_setup* pom_material_binder(pcstr texture)
{
    static xr_map<xr_string, cl_dg_pom_mat*> binders; // живут до выхода (обработчик - сырой указатель в таблице констант)
    string256 t;
    xr_strcpy(t, texture ? texture : "");
    xr_strlwr(t);
    if (auto it = binders.find(t); it != binders.end())
        return it->second;
    const PomMaterialRules& r = pom_material_rules();
    auto* b = xr_new<cl_dg_pom_mat>();
    for (const auto& [key, id] : r.classes)
        if (strstr(t, key.c_str()))
        {
            b->cls = id;
            break;
        }
    if (auto it = r.textures.find(t); it != r.textures.end())
        b->own = it->second;
    binders[t] = b;
    return b;
}
} // namespace

#endif

void uber_deffer(CBlender_Compile& C, bool hq, LPCSTR _vspec, LPCSTR _pspec, BOOL _aref, LPCSTR _detail_replace,
    bool DO_NOT_FINISH)
{
    // Uber-parse
    string256 fname, fnameA, fnameB;
    xr_strcpy(fname, C.L_textures[0].c_str()); //. andy if (strext(fname)) *strext(fname)=0;
    fix_texture_name(fname);
    ref_texture _t;
    _t.create(fname);
    bool bump = _t.bump_exist();

    // detect lmap
    bool lmap = true;
    if (C.L_textures.size() < 3)
        lmap = false;
    else
    {
        pcstr tex = C.L_textures[2].c_str();
        if (tex[0] == 'l' && tex[1] == 'm' && tex[2] == 'a' && tex[3] == 'p')
            lmap = true;
        else
            lmap = false;
    }

    string256 ps, vs, dt;
    strconcat(sizeof(vs), vs, "deffer_", _vspec, lmap ? "_lmh" : "");
    strconcat(sizeof(ps), ps, "deffer_", _pspec, lmap ? "_lmh" : "");
    xr_strcpy(dt, sizeof(dt), _detail_replace ? _detail_replace : (C.detail_texture ? C.detail_texture : ""));

    // detect detail bump
    string256 texDetailBump = {'\0'};
    string256 texDetailBumpX = {'\0'};
    bool bHasDetailBump = false;
    if (C.bDetail_Bump)
    {
        LPCSTR detail_bump_texture = RImplementation.Resources->m_textures_description.GetBumpName(dt).c_str();
        // Detect and use detail bump
        if (detail_bump_texture)
        {
            bHasDetailBump = true;
            xr_strcpy(texDetailBump, sizeof(texDetailBump), detail_bump_texture);
            xr_strcpy(texDetailBumpX, sizeof(texDetailBumpX), detail_bump_texture);
            VERIFY(xr_strlen(texDetailBump) > 2);
            VERIFY(xr_strlen(texDetailBumpX) > 2);
            xr_strcat(texDetailBumpX, "#");
        }
    }

    if (_aref)
    {
        xr_strcat(ps, "_aref");
    }

    if (!bump)
    {
        fnameA[0] = fnameB[0] = 0;
        xr_strcat(vs, "_flat");
        xr_strcat(ps, "_flat");
        if (hq && (C.bDetail_Diffuse || C.bDetail_Bump))
        {
            xr_strcat(vs, "_d");
            xr_strcat(ps, "_d");
        }

        if (hq && C.bUseSteepParallax && 0 == xr_strcmp(_pspec, "impl"))
        {
            string_path fn;
            if (FS.exist(fn, _game_shaders_, ps, "_steep.ps"))
                xr_strcat(ps, "_steep");
        }
    }
    else
    {
        xr_strcpy(fnameA, _t.bump_get().c_str());
        strconcat(sizeof(fnameB), fnameB, fnameA, "#");
        xr_strcat(vs, "_bump");
        if (hq && C.bUseSteepParallax)
        {
            xr_strcat(ps, "_steep");
        }
        else
        {
            xr_strcat(ps, "_bump");
        }
        if (hq && (C.bDetail_Diffuse || C.bDetail_Bump))
        {
            xr_strcat(vs, "_d");
            if (bHasDetailBump)
                xr_strcat(ps, "_db"); // bump & detail & hq
            else
                xr_strcat(ps, "_d");
        }
    }

    // HQ
    if (bump && hq)
    {
        xr_strcat(vs, "-hq");
        xr_strcat(ps, "-hq");
    }

#ifdef XR_RENDER_DG
    // net486/489: кожа - и для пути с тесселяцией (модели с models\model_pn - герой и др.: net486 их пропускал)
    // net703: класс поверхности (кожа, окно, ...) - опция шейдера define
    const DgSurfaceClass* dg_cls = RImplementation.o.dg_gbuffer ? dg_surface_class(fname, _vspec) : nullptr;
    const bool dg_skin = dg_cls && dg_cls->define == "DG_SKIN";
    if (dg_cls && !dg_skin)
    {
        static xr_set<xr_string> s_logged;
        if (s_logged.insert(fname).second)
            DiagMsg("~ dg: surface '%s' -> %s (%s, vs %s)", fname, dg_cls->name.c_str(), dg_cls->define.c_str(), _vspec);
    }
    // net487: диагностика - какие текстуры моделей похожи на лица/головы и что решено
    if (0 == xr_strcmp(_vspec, "model"))
    {
        string256 low;
        xr_strcpy(low, fname);
        for (char* p = low; *p; ++p)
            *p = char(tolower(u8(*p))); // net761: символ > 127 (кириллица) - не отрицательный
        if (dg_skin || strstr(low, "face") || strstr(low, "head") || strstr(low, "hero")) // net496: и мутанты
            DiagMsg("~ dg: skin? model texture '%s' -> %s (ps %s%s)", fname, dg_skin ? "skin" : "no", ps,
                (bump && hq && RImplementation.o.tessellation && C.TessMethod != 0) ? ", tess" : "");
    }
#endif

// Uber-construct
#if defined(USE_DX11)
    if (bump && hq && RImplementation.o.tessellation && C.TessMethod != 0)
    {
        char hs[256], ds[256]; // = "DX11" DELIMITER "tess", ds[256] = "DX11" DELIMITER "tess";
        char params[256] = "(";
#ifdef XR_RENDER_DG
        if (dg_cls) // net489, net703: класс поверхности
        {
            RImplementation.addShaderOption(dg_cls->define.c_str(), "1");
            xr_strcat(params, dg_cls->define.c_str());
            xr_strcat(params, ",");
        }
#endif

        if (C.TessMethod == CBlender_Compile::TESS_PN || C.TessMethod == CBlender_Compile::TESS_PN_HM)
        {
            RImplementation.addShaderOption("TESS_PN", "1");
            xr_strcat(params, "TESS_PN,");
        }

        if (C.TessMethod == CBlender_Compile::TESS_HM || C.TessMethod == CBlender_Compile::TESS_PN_HM)
        {
            RImplementation.addShaderOption("TESS_HM", "1");
            xr_strcat(params, "TESS_HM,");
        }

        if (lmap)
        {
            RImplementation.addShaderOption("USE_LM_HEMI", "1");
            xr_strcat(params, "USE_LM_HEMI,");
        }

        if (C.bDetail_Diffuse)
        {
            RImplementation.addShaderOption("USE_TDETAIL", "1");
            xr_strcat(params, "USE_TDETAIL,");
        }

        if (C.bDetail_Bump)
        {
            RImplementation.addShaderOption("USE_TDETAIL_BUMP", "1");
            xr_strcat(params, "USE_TDETAIL_BUMP,");
        }

        xr_strcat(params, ")");

        strconcat(sizeof(vs), vs, "deffer_", _vspec, "_bump", params);
        strconcat(sizeof(ps), ps, "deffer_", _pspec, _aref ? "_aref" : "", "_bump", params);
        strconcat(sizeof(hs), hs, "DX11" DELIMITER "tess", params);
        strconcat(sizeof(ds), ds, "DX11" DELIMITER "tess", params);

        VERIFY(strstr(vs, "bump") != 0);
        VERIFY(strstr(ps, "bump") != 0);
        C.r_TessPass(vs, hs, ds, "null", ps, FALSE);
        RImplementation.clearAllShaderOptions();
        u32 stage = C.r_dx11Sampler("smp_bump_ds");
        if (stage != -1)
        {
            C.i_Address(stage, D3DTADDRESS_WRAP);
            C.i_dx11FilterAnizo(stage, TRUE);
        }
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_WIREFRAME))
            C.R().SetRS(D3DRS_FILLMODE, D3DFILL_WIREFRAME);
        C.r_dx11Texture("s_tbump", fnameA);
        C.r_dx11Texture("s_tbumpX", fnameB); // should be before base bump
        if (bHasDetailBump)
        {
            C.r_dx11Texture("s_tdetailBumpX", texDetailBumpX);
        }
    }
    else
    {
#ifdef XR_RENDER_DG
        // net486: кожа - тот же пиксельный шейдер с DG_SKIN (бит 14 rt_Normal.w, свет - lmodel.h); имя с "(...)" -
        // отдельный шейдер в кэше, файл тот же
        if (dg_cls) // net703: любой класс поверхности
        {
            RImplementation.addShaderOption(dg_cls->define.c_str(), "1");
            xr_strcat(ps, "(");
            xr_strcat(ps, dg_cls->define.c_str());
            xr_strcat(ps, ",)");
            C.r_Pass(vs, ps, FALSE);
            RImplementation.clearAllShaderOptions();
        }
        else
#endif
            C.r_Pass(vs, ps, FALSE);
    }
    // C.r_Sampler("s_base", C.L_textures[0], false, D3DTADDRESS_WRAP,
    // D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,
    // D3DTEXF_ANISOTROPIC);
    // C.r_Sampler("s_bumpX", fnameB, false, D3DTADDRESS_WRAP,
    // D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,
    // D3DTEXF_ANISOTROPIC); // should be before base bump
    // C.r_Sampler("s_bump", fnameA, false, D3DTADDRESS_WRAP,
    // D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,
    // D3DTEXF_ANISOTROPIC);
    // C.r_Sampler("s_bumpD", dt, false, D3DTADDRESS_WRAP,
    // D3DTEXF_ANISOTROPIC,D3DTEXF_LINEAR,
    // D3DTEXF_ANISOTROPIC);
    // C.r_Sampler("s_detail", dt, false, D3DTADDRESS_WRAP,
    // D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR,
    // D3DTEXF_ANISOTROPIC);
    C.r_dx11Texture("s_base", C.L_textures[0]);
    C.r_dx11Texture("s_bumpX", fnameB); // should be before base bump
    C.r_dx11Texture("s_bump", fnameA);
    C.r_dx11Texture("s_bumpD", dt);
    C.r_dx11Texture("s_detail", dt);
#ifdef XR_RENDER_DG
    // net706 (I1): окно - маска стекла <текстура>_glass.dds (tools/glassmask.py); нет файла - не привязана (0, без комнаты)
    if (dg_cls && dg_cls->define == "DG_SURF_WINDOW")
    {
        string_path glass, fn;
        strconcat(sizeof(glass), glass, fname, "_glass");
        if (FS.exist(fn, "$game_textures$", glass, ".dds"))
            C.r_dx11Texture("s_dg_glass", glass);
        else
            Msg("~ dg: window '%s' - no glass mask %s.dds", fname, glass);
    }
    // net714: фары и приборы - карта линз <текстура>_lens.dds (tools/lensmap.py)
    if (dg_cls && dg_cls->define == "DG_SURF_LENS")
    {
        string_path lens, fn;
        strconcat(sizeof(lens), lens, fname, "_lens");
        if (FS.exist(fn, "$game_textures$", lens, ".dds"))
            C.r_dx11Texture("s_dg_lens", lens);
        else
            Msg("~ dg: lens surface '%s' - no lens map %s.dds", fname, lens);
    }
    // net1013: параллакс по материалам - множители класса/текстуры (крутой параллакс, sload.h)
    if (hq && C.bUseSteepParallax)
        C.r_Constant("dg_pom_mat", pom_material_binder(fname));
    // net722: PBR-текстура - <текстура>_orm.dds (r - затенение, g - шероховатость, b - металл)
    if (dg_cls && dg_cls->define == "DG_SURF_PBR")
    {
        string_path orm, fn;
        strconcat(sizeof(orm), orm, fname, "_orm");
        if (FS.exist(fn, "$game_textures$", orm, ".dds"))
            C.r_dx11Texture("s_dg_orm", orm);
        else
            Msg("~ dg: pbr surface '%s' - no %s.dds", fname, orm);
    }
#endif
    if (bHasDetailBump)
    {
        C.r_dx11Texture("s_detailBump", texDetailBump);
        C.r_dx11Texture("s_detailBumpX", texDetailBumpX);
        VERIFY(xr_strlen(texDetailBump) > 2);
        VERIFY(xr_strlen(texDetailBumpX) > 2);
    }
    C.r_dx11Sampler("smp_base");
    if (lmap)
    {
        // C.r_Sampler("s_hemi", C.L_textures[2], false, D3DTADDRESS_CLAMP, D3DTEXF_LINEAR, D3DTEXF_NONE,
        // D3DTEXF_LINEAR);
        C.r_dx11Texture("s_hemi", C.L_textures[2]);
        C.r_dx11Sampler("smp_rtlinear");
    }
#elif defined(USE_OGL)
    C.r_Pass(vs, ps, FALSE);
    VERIFY(C.L_textures[0].size());
    if (bump)
    {
        VERIFY2(xr_strlen(fnameB), C.L_textures[0].c_str());
        VERIFY2(xr_strlen(fnameA), C.L_textures[0].c_str());
    }
    if (bHasDetailBump)
    {
        VERIFY2(xr_strlen(texDetailBump), C.L_textures[0].c_str());
        VERIFY2(xr_strlen(texDetailBumpX), C.L_textures[0].c_str());
    }
    C.r_Sampler(
        "s_base", C.L_textures[0], false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, D3DTEXF_ANISOTROPIC);
    C.r_Sampler("s_bumpX", fnameB, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR,
        D3DTEXF_ANISOTROPIC); // should be before base bump
    C.r_Sampler("s_bump", fnameA, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, D3DTEXF_ANISOTROPIC);
    C.r_Sampler("s_bumpD", dt, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, D3DTEXF_ANISOTROPIC);
    C.r_Sampler("s_detail", dt, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR, D3DTEXF_ANISOTROPIC);
    if (bHasDetailBump)
    {
        C.r_Sampler("s_detailBump", texDetailBump, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR,
            D3DTEXF_ANISOTROPIC);
        C.r_Sampler("s_detailBumpX", texDetailBumpX, false, D3DTADDRESS_WRAP, D3DTEXF_ANISOTROPIC, D3DTEXF_LINEAR,
            D3DTEXF_ANISOTROPIC);
    }
    if (lmap)
        C.r_Sampler("s_hemi", C.L_textures[2], false, D3DTADDRESS_CLAMP, D3DTEXF_LINEAR, D3DTEXF_NONE, D3DTEXF_LINEAR);
#else
#   error No graphics API selected or enabled!
#endif // USE_DX11

    if (!DO_NOT_FINISH)
        C.r_End();
}

#if defined(USE_DX11)
void uber_shadow(CBlender_Compile& C, LPCSTR _vspec)
{
    // Uber-parse
    string256 fname, fnameA, fnameB;
    xr_strcpy(fname, C.L_textures[0].c_str()); //. andy if (strext(fname)) *strext(fname)=0;
    fix_texture_name(fname);
    ref_texture _t;
    _t.create(fname);
    bool bump = _t.bump_exist();

    // detect lmap
    bool lmap = true;
    if (C.L_textures.size() < 3)
        lmap = false;
    else
    {
        pcstr tex = C.L_textures[2].c_str();
        if (tex[0] == 'l' && tex[1] == 'm' && tex[2] == 'a' && tex[3] == 'p')
            lmap = true;
        else
            lmap = false;
    }

    string256 vs, dt;
    xr_strcpy(dt, sizeof(dt), C.detail_texture ? C.detail_texture : "");

    // detect detail bump
    string256 texDetailBump = {'\0'};
    string256 texDetailBumpX = {'\0'};
    bool bHasDetailBump = false;
    if (C.bDetail_Bump)
    {
        LPCSTR detail_bump_texture = RImplementation.Resources->m_textures_description.GetBumpName(dt).c_str();
        //  Detect and use detail bump
        if (detail_bump_texture)
        {
            bHasDetailBump = true;
            xr_strcpy(texDetailBump, sizeof(texDetailBump), detail_bump_texture);
            xr_strcpy(texDetailBumpX, sizeof(texDetailBumpX), detail_bump_texture);
            xr_strcat(texDetailBumpX, "#");
        }
    }

    if (!bump)
    {
        fnameA[0] = fnameB[0] = 0;
    }
    else
    {
        xr_strcpy(fnameA, _t.bump_get().c_str());
        strconcat(sizeof(fnameB), fnameB, fnameA, "#");
    }

    if (bump && RImplementation.o.tessellation && C.TessMethod != 0)
    {
        char hs[256], ds[256]; // = "DX11" DELIMITER "tess", ds[256] = "DX11" DELIMITER "tess";
        char params[256] = "(";

        if (C.TessMethod == CBlender_Compile::TESS_PN || C.TessMethod == CBlender_Compile::TESS_PN_HM)
        {
            RImplementation.addShaderOption("TESS_PN", "1");
            xr_strcat(params, "TESS_PN,");
        }

        if (C.TessMethod == CBlender_Compile::TESS_HM || C.TessMethod == CBlender_Compile::TESS_PN_HM)
        {
            RImplementation.addShaderOption("TESS_HM", "1");
            xr_strcat(params, "TESS_HM,");
        }

        if (lmap)
        {
            RImplementation.addShaderOption("USE_LM_HEMI", "1");
            xr_strcat(params, "USE_LM_HEMI,");
        }

        if (C.bDetail_Diffuse)
        {
            RImplementation.addShaderOption("USE_TDETAIL", "1");
            xr_strcat(params, "USE_TDETAIL,");
        }

        if (C.bDetail_Bump)
        {
            RImplementation.addShaderOption("USE_TDETAIL_BUMP", "1");
            xr_strcat(params, "USE_TDETAIL_BUMP,");
        }

        xr_strcat(params, ")");

        strconcat(sizeof(vs), vs, "deffer_", _vspec, "_bump", params);
        strconcat(sizeof(hs), hs, "DX11" DELIMITER "tess", params);
        strconcat(sizeof(ds), ds, "DX11" DELIMITER "tess_shadow", params);

        C.r_TessPass(vs, hs, ds, "null", "dumb", FALSE, TRUE, TRUE, FALSE);
        RImplementation.clearAllShaderOptions();
        C.r_dx11Texture("s_base", C.L_textures[0]);
        C.r_dx11Texture("s_bumpX", fnameB); // should be before base bump
        C.r_dx11Texture("s_bump", fnameA);
        if (bHasDetailBump)
        {
            C.r_dx11Texture("s_detailBump", texDetailBump);
            C.r_dx11Texture("s_detailBumpX", texDetailBumpX);
        }
        u32 stage = C.r_dx11Sampler("smp_bump_ds");
        if (stage != -1)
        {
            C.i_Address(stage, D3DTADDRESS_WRAP);
            C.i_dx11FilterAnizo(stage, TRUE);
        }
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_WIREFRAME))
            C.R().SetRS(D3DRS_FILLMODE, D3DFILL_WIREFRAME);
    }
    else
        C.r_Pass("shadow_direct_base", "dumb", FALSE, TRUE, TRUE, FALSE);
}
#endif
} // namespace xray::render::RENDER_NAMESPACE
