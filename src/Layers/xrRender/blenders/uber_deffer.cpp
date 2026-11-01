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
// net1062 (GB2): идёт компиляция элемента 4 стеклоблока (прозрачный проход) - uber_deffer берёт пиксельный шейдер с DG_GB_FWD
static bool s_dg_gb_fwd = false;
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
    xr_map<xr_string, Fvector3> textures; // глубина, тень, дальность (< 0 - как у класса); net1017: + дальность
    xr_map<xr_string, int> methods; // net1049 (7б): четвёртое число [textures] - метод (< 0 - как у класса)
    xr_map<xr_string, float> autos; // net1049 (6д): bump -> множитель глубины (configs\dg_pom_auto.ltx, pom_auto.py)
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
                    Fvector3 v{-1.f, -1.f, -1.f};
                    float m = -1.f;
                    sscanf(item.second.c_str(), "%f , %f , %f , %f", &v.x, &v.y, &v.z, &m);
                    r.textures[k] = v;
                    if (m >= 0.f)
                        r.methods[k] = int(m + 0.5f);
                }
    }
    else
    {
        const std::pair<pcstr, u32> builtin[] = {{"briks\\", 0}, {"crete\\", 1}, {"wall\\", 1}, {"beton", 1}, {"mtl\\", 2},
            {"veh\\", 2}, {"tile\\", 3}, {"floor\\", 3}, {"wood\\", 4}, {"door\\", 4}, {"stucco", 5}, {"glas", 6}};
        for (const auto& [k, id] : builtin)
            r.classes.emplace_back(k, id);
    }
    if (FS.exist(fn, "$game_config$", "dg_pom_auto.ltx")) // net1049 (6д)
    {
        CInifile ini(fn);
        if (ini.section_exist("auto"))
            for (const auto& item : ini.r_section("auto").Data)
                if (item.first.c_str() && item.second.c_str())
                {
                    string256 k;
                    low(item.first.c_str(), k);
                    r.autos[k] = float(atof(item.second.c_str()));
                }
    }
    Msg("* dg: pom materials - %u class rule(s), %u texture(s), %u auto depth(s)", u32(r.classes.size()),
        u32(r.textures.size()), u32(r.autos.size()));
    return r;
}

class cl_dg_pom_mat : public R_constant_setup
{
public:
    u32 cls = POM_CLASSES - 1;
    Fvector2 own{-1.f, -1.f};
    float own_dist = -1.f; // net1017
    int own_method = -1; // net1049
    float autod = 1.f; // net1049 (6д): множитель глубины класса по исходному диапазону высот карты
    bool auto_checked = false;
    float depth_now() const { return own.x >= 0.f ? own.x : ps_r_pom_m_depth[cls] * (ps_r_pom_auto ? autod : 1.f); }
    int method_now() const { return own_method >= 0 ? own_method : ps_r_pom_m_method[cls]; }
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const float depth = depth_now();
        const float shadow = own.y >= 0.f ? own.y : ps_r_pom_m_shadow[cls];
        const float dist = own_dist >= 0.f ? own_dist : ps_r_pom_m_dist[cls]; // net1017: z - множитель дальности и ступеней
        cmd_list.set_c(C, depth, shadow, dist, ps_r_pom_shadow_soft); // net1015: w - мягкость тени
    }
};

// net1049 (7б): метод материала - вторая константа прохода (x - метод + 1, 0 - общий r_pom_method)
class cl_dg_pom_mat2 : public R_constant_setup
{
public:
    const cl_dg_pom_mat* m{};
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const int method = m ? m->method_now() : -1;
        cmd_list.set_c(C, method >= 0 ? float(method + 1) : 0.f, 0.f, 0.f, 0.f);
    }
};

xr_map<xr_string, cl_dg_pom_mat*>& pom_binders()
{
    static xr_map<xr_string, cl_dg_pom_mat*> binders; // живут до выхода (обработчик - сырой указатель в таблице констант)
    return binders;
}

R_constant_setup* pom_material_binder(pcstr texture, pcstr bump = nullptr)
{
    auto& binders = pom_binders();
    string256 t;
    xr_strcpy(t, texture ? texture : "");
    xr_strlwr(t);
    const PomMaterialRules& r = pom_material_rules();
    const auto find_auto = [&](cl_dg_pom_mat* b) {
        if (!bump || !bump[0] || b->auto_checked) // net1049 (6д): множитель по карте высот
            return;
        b->auto_checked = true;
        string256 bl;
        xr_strcpy(bl, bump);
        xr_strlwr(bl);
        for (char* c = bl; *c; ++c)
            if (*c == '/')
                *c = '\\';
        if (auto it = r.autos.find(bl); it != r.autos.end())
            b->autod = it->second;
    };
    if (auto it = binders.find(t); it != binders.end())
    {
        find_auto(it->second); // первым мог прийти проход теней (без имени карты рельефа)
        return it->second;
    }
    auto* b = xr_new<cl_dg_pom_mat>();
    find_auto(b);
    for (const auto& [key, id] : r.classes)
        if (strstr(t, key.c_str()))
        {
            b->cls = id;
            break;
        }
    if (auto it = r.textures.find(t); it != r.textures.end())
    {
        b->own.set(it->second.x, it->second.y);
        b->own_dist = it->second.z;
    }
    if (auto it = r.methods.find(t); it != r.methods.end())
        b->own_method = it->second;
    binders[t] = b;
    return b;
}

R_constant_setup* pom_material2_binder(pcstr texture, pcstr bump)
{
    static xr_map<xr_string, cl_dg_pom_mat2*> binders2;
    string256 t;
    xr_strcpy(t, texture ? texture : "");
    xr_strlwr(t);
    if (auto it = binders2.find(t); it != binders2.end())
        return it->second;
    auto* b = xr_new<cl_dg_pom_mat2>();
    b->m = static_cast<const cl_dg_pom_mat*>(pom_material_binder(texture, bump));
    binders2[t] = b;
    return b;
}
} // namespace

// net1049 (6г): r_pom_set - своя строка текстуры на лету (панель SDK); false - текстура ещё не загружена шейдером
bool pom_material_set(pcstr texture, float depth, float shadow, float dist, int method)
{
    string256 t;
    xr_strcpy(t, texture ? texture : "");
    xr_strlwr(t);
    for (char* c = t; *c; ++c)
        if (*c == '/')
            *c = '\\';
    auto& binders = pom_binders();
    const auto it = binders.find(t);
    if (it == binders.end())
        return false;
    it->second->own.set(depth, shadow);
    it->second->own_dist = dist;
    it->second->own_method = method;
    return true;
}

// net1049 (6г): действующие значения для панели SDK (файл dg_pom_pick.txt): класс, глубина, тень, дальность, метод,
// свои/по классу, авто-множитель
void pom_material_values(pcstr texture, xr_string& out)
{
    const auto* b = static_cast<const cl_dg_pom_mat*>(pom_material_binder(texture));
    string512 s;
    xr_sprintf(s, "class=%s\ndepth=%.3f\nshadow=%.3f\ndist=%.3f\nmethod=%d\nown_depth=%d\nown_shadow=%d\nown_dist=%d\n"
        "own_method=%d\nauto=%.3f\n", pom_class_names[b->cls], b->depth_now(),
        b->own.y >= 0.f ? b->own.y : ps_r_pom_m_shadow[b->cls], b->own_dist >= 0.f ? b->own_dist : ps_r_pom_m_dist[b->cls],
        b->method_now(), b->own.x >= 0.f, b->own.y >= 0.f, b->own_dist >= 0.f, b->own_method >= 0, b->autod);
    out = s;
}

// net1017 (6г): r_pom_pick - класс и действующие значения параллакса текстуры (r2.cpp)
void pom_material_describe(pcstr texture, xr_string& out)
{
    const auto* b = static_cast<const cl_dg_pom_mat*>(pom_material_binder(texture));
    string512 s;
    xr_sprintf(s, "class %s: depth %.2f%s, shadow %.2f%s, distance x%.2f%s, method %d%s, auto x%.2f",
        pom_class_names[b->cls], b->depth_now(), b->own.x >= 0.f ? " (own)" : "",
        b->own.y >= 0.f ? b->own.y : ps_r_pom_m_shadow[b->cls], b->own.y >= 0.f ? " (own)" : "",
        b->own_dist >= 0.f ? b->own_dist : ps_r_pom_m_dist[b->cls], b->own_dist >= 0.f ? " (own)" : "", b->method_now(),
        b->own_method >= 0 ? " (own)" : "", b->autod);
    out = s;
}
#endif

#ifdef XR_RENDER_DG
// net1058 (T2б): решение о пути тесселяции DG (смещение / Phong) - общее для прохода G-буфера и карты теней моделей;
// на входе dg_pom_tess - предпосылки (bump, hq, тесселяция включена, без альфа-теста, pspec base)
static void dg_tess_flags(CBlender_Compile& C, LPCSTR _vspec, pcstr fname, bool dg_skin, bool& dg_pom_tess,
    bool& dg_phong, bool& dg_nodisp)
{
    // net1044 (dg_plan §3.20б, T3-T5): Phong (DG_TESS_PHONG) - сглаживание контура; DG_TESS_NODISP - без смещения
    dg_phong = false;
    dg_nodisp = false;
    const bool dg_base_ok = dg_pom_tess;
    if (0 == xr_strcmp(_vspec, "base"))
    {
        // net1052: Phong на статике (колёса, трубы, бочки уровня): сглаживание контура; смещение - как раньше, если есть
        // крутой параллакс, иначе только Phong (DG_TESS_NODISP). Швы: деление и сила - по расхождению нормалей патча
        const bool zp_st = C.bUseSteepParallax && C.TessMethod == 0;
        const bool phong_st = ps_r_tess_phong_static && C.TessMethod == 0;
        dg_pom_tess = dg_base_ok && (zp_st || phong_st);
        dg_phong = dg_pom_tess && phong_st;
        dg_nodisp = dg_pom_tess && phong_st && !zp_st;
    }
    else if (0 == xr_strcmp(_vspec, "model"))
    {
        const bool zp_hm = C.TessMethod == CBlender_Compile::TESS_HM || C.TessMethod == CBlender_Compile::TESS_PN_HM ||
            (C.TessMethod == 0 && ((ps_r_pom_tess_models == 1 && C.bUseSteepParallax) || ps_r_pom_tess_models >= 2));
        // net1047: r_pom_tess_models 2 - все динамические с картой нормалей (бочки, ящики, оружие): смещение по bump#
        const bool zp_pn = C.TessMethod == CBlender_Compile::TESS_PN || C.TessMethod == CBlender_Compile::TESS_PN_HM;
        // T4: персонажи - текстуры act\ (тела, одежда, лица): Phong силуэта + смещение складок одежды; кожа - без смещения
        bool actor = false;
        if (ps_r_tess_chars)
        {
            string256 low;
            xr_strcpy(low, fname);
            for (char* c = low; *c; ++c)
                *c = char(tolower(u8(*c)));
            actor = 0 == strncmp(low, "act", 3) && (low[3] == '\\' || low[3] == '/');
        }
        const bool phong_pn = ps_r_tess_phong && zp_pn; // T3: PN ЗП -> Phong на пути DG (дальность, изгиб)
        dg_pom_tess = dg_base_ok && (zp_hm || phong_pn || actor);
        dg_phong = dg_pom_tess && (phong_pn || actor);
        dg_nodisp = dg_pom_tess && !zp_hm && (!actor || ps_r_tess_chars == 2 || dg_skin);
        if (actor && dg_pom_tess)
        {
            static xr_set<xr_string> s_logged;
            if (s_logged.insert(fname).second)
                DiagMsg("~ dg: tess actor '%s' -> phong%s", fname, dg_nodisp ? "" : " + disp");
        }
    }
    else if (0 == xr_strcmp(_vspec, "tree")) // T5: кора стволов и толстых ветвей (без альфа-теста): смещение + Phong
    {
        // net1047: 1 - смещение, 2 - смещение + Phong, 3 - только Phong. Phong на стволах даёт щели по швам развёртки
        // (копии вершин шва с разными нормалями - точки ребра проецируются по-разному), поэтому по умолчанию без него
        dg_pom_tess = dg_base_ok && ps_r_tess_trees;
        dg_phong = dg_pom_tess && ps_r_tess_trees >= 2;
        dg_nodisp = dg_pom_tess && ps_r_tess_trees == 3;
    }
    else
        dg_pom_tess = false;
    if (dg_pom_tess && 0 == xr_strcmp(_vspec, "base")) // net1052: без Phong - только крутой параллакс, как раньше
        dg_pom_tess = dg_pom_tess && (dg_phong || (C.bUseSteepParallax && C.TessMethod == 0));
}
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
    // net1062 (GB2): стеклоблок - целый блок вырезан в отложенном проходе (DG_GB_CLIP), рисует его прозрачный проход (E[4])
    const bool dg_gb = dg_cls && dg_cls->define == "DG_SURF_GLASSBLOCK" && !_aref && bump && ps_r_gb_fwd &&
        0 == xr_strcmp(_vspec, "base");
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
#ifdef XR_RENDER_DG
    // net1017 (§3.20 шаг 7ж п. 4): тесселяция со смещением вблизи - статике с крутым параллаксом (без альфа-теста), если
    // в шейдере уровня тесселяции нет: TESS_HM + DG_POM_TESS, пиксельный - тот же _steep (POM вдали, тень рельефа)
    // net1042 (dg_plan §3.20б, T2): модели - на тот же путь: смещение ЗП (TESS_HM / TESS_PN_HM по опции шейдера) -
    // множители рёбер по дальности и длине ребра (вместо постоянного triLOD), смещение в метрах по классу материала,
    // затухание к дальности, доля геометрии/POM; модели без опции - с крутым параллаксом при r_pom_tess_models
    bool dg_pom_tess = bump && hq && RImplementation.o.tessellation && ps_r_pom_tess && !_aref && 0 == xr_strcmp(_pspec, "base");
    // net1049 (dg_plan §3.20, шаг 7г): карта конусов <bump>_cone.dds (tools/textures/pom_cone.py) - вариант пиксельного
    // шейдера с DG_POM_CONE и s_bumpC (методы 5/6); нет карты - методы 5/6 в шейдере как 3
    string_path dg_cone_name{};
    bool dg_cone = false;
    if (bump && hq && C.bUseSteepParallax && fnameA[0])
    {
        string_path fn;
        strconcat(sizeof(dg_cone_name), dg_cone_name, fnameA, "_cone");
        dg_cone = !!FS.exist(fn, "$game_textures$", dg_cone_name, ".dds");
    }
    bool dg_phong = false, dg_nodisp = false;
    dg_tess_flags(C, _vspec, fname, dg_skin, dg_pom_tess, dg_phong, dg_nodisp);
    if (dg_gb || (RImplementation.vg_active && 0 == xr_strcmp(_vspec, "base"))) // net1062: вершинный шейдер отложенного и прозрачного проходов один, без тесселяции; net1085 (VG2a): статика уровня с level.vg - смещение запечено
    {
        dg_pom_tess = false;
        dg_phong = false;
        dg_nodisp = false;
        C.TessMethod = 0;
    }
    if (dg_pom_tess && (C.TessMethod == 0 || dg_phong)) // Phong вместо PN: опция PN не нужна (ни патча, ни отсечения)
        C.TessMethod = CBlender_Compile::TESS_HM;
#endif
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
#ifdef XR_RENDER_DG
        if (dg_pom_tess) // net1017
        {
            RImplementation.addShaderOption("DG_POM_TESS", "1");
            xr_strcat(params, "DG_POM_TESS,");
        }
        if (dg_phong) // net1044
        {
            RImplementation.addShaderOption("DG_TESS_PHONG", "1");
            xr_strcat(params, "DG_TESS_PHONG,");
        }
        if (dg_nodisp) // net1044
        {
            RImplementation.addShaderOption("DG_TESS_NODISP", "1");
            xr_strcat(params, "DG_TESS_NODISP,");
        }
        if (dg_cone && dg_pom_tess && C.bUseSteepParallax) // net1049: пиксельный _steep с картой конусов
        {
            RImplementation.addShaderOption("DG_POM_CONE", "1");
            xr_strcat(params, "DG_POM_CONE,");
        }
#endif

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
#ifdef XR_RENDER_DG
        if (dg_pom_tess && C.bUseSteepParallax) // net1042: модель со смещением ЗП без параллакса - обычный пиксельный
            strconcat(sizeof(ps), ps, "deffer_", _pspec, "_steep-hq", params); // net1017: POM вдали и тень рельефа
        else
#endif
        strconcat(sizeof(ps), ps, "deffer_", _pspec, _aref ? "_aref" : "", "_bump", params);
        strconcat(sizeof(hs), hs, "DX11" DELIMITER "tess", params);
        strconcat(sizeof(ds), ds, "DX11" DELIMITER "tess", params);

        VERIFY(strstr(vs, "bump") != 0);
        VERIFY(strstr(ps, "bump") != 0 || strstr(ps, "steep") != 0); // net1018: тесселяция параллакса - пиксельный _steep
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
#ifdef XR_RENDER_DG
    // net1043 (dg_plan §3.20б, T7): земля - тесселяция со смещением детальных слоёв вблизи: VS - deffer_base_bump с
    // USE_TDETAIL (как deffer_impl_flat_d.vs), HS/DS - общие (DG_TERRAIN_TESS), пиксельный - deffer_impl_flat
    else if (!bump && hq && RImplementation.o.tessellation && ps_r_pom_t_tess && !_aref && 0 == xr_strcmp(_vspec, "impl") &&
        0 == xr_strcmp(_pspec, "impl") && (C.bDetail_Diffuse || C.bDetail_Bump))
    {
        const char* params = "(TESS_HM,DG_POM_TESS,DG_TERRAIN_TESS,USE_TDETAIL,)";
        RImplementation.addShaderOption("TESS_HM", "1");
        RImplementation.addShaderOption("DG_POM_TESS", "1");
        RImplementation.addShaderOption("DG_TERRAIN_TESS", "1");
        RImplementation.addShaderOption("USE_TDETAIL", "1");
        char hs[256], ds[256];
        strconcat(sizeof(vs), vs, "deffer_base_bump", params);
        strconcat(sizeof(ps), ps, "deffer_impl_flat", params);
        strconcat(sizeof(hs), hs, "DX11" DELIMITER "tess", params);
        strconcat(sizeof(ds), ds, "DX11" DELIMITER "tess", params);
        C.r_TessPass(vs, hs, ds, "null", ps, FALSE);
        RImplementation.clearAllShaderOptions();
        const u32 stage = C.r_dx11Sampler("smp_bump_ds");
        if (stage != u32(-1))
        {
            C.i_Address(stage, D3DTADDRESS_WRAP);
            C.i_dx11FilterAnizo(stage, TRUE);
        }
    }
#endif
    else
    {
#ifdef XR_RENDER_DG
        // net486: кожа - тот же пиксельный шейдер с DG_SKIN (бит 14 rt_Normal.w, свет - lmodel.h); имя с "(...)" -
        // отдельный шейдер в кэше, файл тот же
        const bool cone_ps = dg_cone && C.bUseSteepParallax && strstr(ps, "_steep"); // net1049
        if (dg_cls || cone_ps) // net703: любой класс поверхности; net1049: карта конусов
        {
            xr_strcat(ps, "(");
            if (dg_cls)
            {
                RImplementation.addShaderOption(dg_cls->define.c_str(), "1");
                xr_strcat(ps, dg_cls->define.c_str());
                xr_strcat(ps, ",");
            }
            if (cone_ps)
            {
                RImplementation.addShaderOption("DG_POM_CONE", "1");
                xr_strcat(ps, "DG_POM_CONE,");
            }
            if (dg_gb) // net1062 (GB2)
            {
                pcstr o = s_dg_gb_fwd ? "DG_GB_FWD" : "DG_GB_CLIP";
                RImplementation.addShaderOption(o, "1");
                xr_strcat(ps, o);
                xr_strcat(ps, ",");
            }
            xr_strcat(ps, ")");
            if (dg_gb && s_dg_gb_fwd)
                C.r_Pass(vs, ps, FALSE, TRUE, FALSE, FALSE); // прозрачный проход: тест глубины, без записи, без смешивания (clip)
            else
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
    // net1062 (GB2): прозрачный проход стеклоблока - снимок сцены, небо, глубина
    if (dg_gb && s_dg_gb_fwd)
    {
        C.r_dx11Texture("s_scene", "$user$dg_scene");
        C.r_dx11Texture("s_env0", "$user$sky0");
        C.r_dx11Texture("s_env1", "$user$sky1");
        C.r_dx11Texture("s_position", "$user$position");
        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_rtlinear");
    }
    // net1013: параллакс по материалам - множители класса/текстуры (крутой параллакс, sload.h)
    if (hq && (C.bUseSteepParallax || dg_pom_tess)) // net1044: и тесселяции без параллакса (глубина и дальность класса)
    {
        C.r_Constant("dg_pom_mat", pom_material_binder(fname, fnameA));
        C.r_Constant("dg_pom_mat2", pom_material2_binder(fname, fnameA)); // net1049 (7б): метод материала
    }
    if (dg_cone && strstr(ps, "_steep")) // net1049 (7г)
        C.r_dx11Texture("s_bumpC", dg_cone_name);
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

#ifdef XR_RENDER_DG
// net1058 (dg_plan §3.20б, T2б): тень от смещённой модели - только там, где G-буфер даёт смещение (не Phong-only):
// то же решение (dg_tess_flags), смещение по тем же HS (DG_POM_TESS) и DS (tess_shadow). Модель с PN - без тени смещения
static bool dg_shadow_model_tess(CBlender_Compile& C, pcstr fname, bool bump)
{
    if (!bump || !RImplementation.o.tessellation || !ps_r_pom_tess)
        return false;
    if (C.TessMethod != 0 && C.TessMethod != CBlender_Compile::TESS_HM)
        return false;
    const DgSurfaceClass* dg_cls = RImplementation.o.dg_gbuffer ? dg_surface_class(fname, "model") : nullptr;
    const bool dg_skin = dg_cls && dg_cls->define == "DG_SKIN";
    bool tess = true, phong = false, nodisp = false;
    dg_tess_flags(C, "model", fname, dg_skin, tess, phong, nodisp);
    return tess && !phong && !nodisp;
}
#endif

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

#ifdef XR_RENDER_DG
    // net1041 (dg_plan §3.20б, T1): тени от смещённой статики - статике с тесселяцией параллакса (net1017) и карта
    // теней с тем же смещением (DG_POM_TESS, tess_shadow.ds). Корзины GD4 проходы с HS не берут - каскады старым путём
    const bool dg_pom_tess = (bump && RImplementation.o.tessellation && ps_r_pom_tess && C.bUseSteepParallax &&
        C.TessMethod == 0 && 0 == xr_strcmp(_vspec, "base")) ||
        (0 == xr_strcmp(_vspec, "model") && dg_shadow_model_tess(C, fname, bump)); // net1058 (T2б)
    if (dg_pom_tess && !(RImplementation.vg_active && 0 == xr_strcmp(_vspec, "base"))) // net1085 (VG2a): тень статики уровня с level.vg - без смещения
        C.TessMethod = CBlender_Compile::TESS_HM;
#endif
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

#ifdef XR_RENDER_DG
        if (dg_pom_tess) // net1041: тот же порядок опций, что у прохода G-буфера - те же HS
        {
            RImplementation.addShaderOption("DG_POM_TESS", "1");
            xr_strcat(params, "DG_POM_TESS,");
        }
#endif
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
#ifdef XR_RENDER_DG
        if (dg_pom_tess) // net1041: доменный берёт высоту из s_tbumpX и глубину класса материала
        {
            C.r_dx11Texture("s_tbumpX", fnameB);
            C.r_Constant("dg_pom_mat", pom_material_binder(fname));
        }
#endif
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
#if defined(USE_DX11)
// net1058 (T2б): проход тени модели со смещением; false - модель без смещения, остаётся прежний shadow_direct_model
bool uber_shadow_model(CBlender_Compile& C)
{
#ifdef XR_RENDER_DG
    string256 fname;
    xr_strcpy(fname, C.L_textures[0].c_str());
    fix_texture_name(fname);
    ref_texture _t;
    _t.create(fname);
    if (!dg_shadow_model_tess(C, fname, _t.bump_exist()))
        return false;
    uber_shadow(C, "model");
    return true;
#else
    return false;
#endif
}
#endif
#ifdef XR_RENDER_DG
// net1062 (GB2): элемент 4 блендера уровня ("LEVEL: defer-base-normal") для текстуры класса стеклоблока с картой рельефа -
// тот же путь uber_deffer, но пиксельный шейдер прозрачного прохода (DG_GB_FWD); приоритет 2, flags.bDgGlass:
// insert_static кладёт такой визуал ещё и в mapSorted. Другие текстуры и блендеры - без элемента 4 (false)
bool dg_glassblock_forward(CBlender_Compile& C)
{
    if (!RImplementation.o.dg_gbuffer || !ps_r_gb_fwd || !C.BT || C.L_textures.empty())
        return false;
    pcstr cm = C.BT->getComment();
    if (!cm || 0 != xr_strcmp(cm, "LEVEL: defer-base-normal"))
        return false;
    string256 fname;
    xr_strcpy(fname, C.L_textures[0].c_str());
    fix_texture_name(fname);
    const DgSurfaceClass* c = dg_surface_class(fname, "base");
    if (!c || c->define != "DG_SURF_GLASSBLOCK")
        return false;
    ref_texture t;
    t.create(fname);
    if (!t.bump_exist())
        return false;
    static xr_set<xr_string> s_gb_logged;
    if (s_gb_logged.insert(fname).second)
        Msg("* dg: glassblock forward element for '%s' (E[4], priority 2)", fname); // net1063
    s_dg_gb_fwd = true;
    C.iElement = 0; // SE_R2_NORMAL_HQ: блендер собирает свой обычный элемент (HQ); пиксельный шейдер подменён флагом
    C.BT->Compile(C);
    C.iElement = 4;
    s_dg_gb_fwd = false;
    if (C.SH->passes.empty())
        return true;
    C.SetParams(2, true);
    C.SH->flags.bDgGlass = TRUE;
    return true;
}
#endif

} // namespace xray::render::RENDER_NAMESPACE
