// TextureManager.cpp: implementation of the CResourceManager class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "xrCore/Threading/ParallelForEach.hpp"

#include "ResourceManager.h"
#include "tss.h"
#include "Blender.h"
#include "Blender_Recorder.h"

namespace xray::render::RENDER_NAMESPACE
{
//	Already defined in Texture.cpp
void fix_texture_name(pstr fn);
/*
void fix_texture_name(LPSTR fn)
{
    LPSTR _ext = strext(fn);
    if (_ext &&
        (0==xr_stricmp(_ext, ".tga") ||
        0==xr_stricmp(_ext, ".dds") ||
        0==xr_stricmp(_ext, ".bmp") ||
        0==xr_stricmp(_ext, ".ogm")))
        *_ext = 0;
}
*/

//--------------------------------------------------------------------------------------------------------------
IBlender* CResourceManager::_GetBlender(LPCSTR Name)
{
    R_ASSERT(Name && Name[0]);

    pstr N = pstr(Name);
    map_Blender::iterator I = m_blenders.find(N);

    if (I == m_blenders.end())
    {
        Msg("! Shader '%s' not found in library.", Name);
        return nullptr;
    }

    return I->second;
}

IBlender* CResourceManager::_FindBlender(LPCSTR Name)
{
    if (!(Name && Name[0]))
        return nullptr;

    pstr N = pstr(Name);
    map_Blender::iterator I = m_blenders.find(N);
    if (I == m_blenders.end())
        return nullptr;
    else
        return I->second;
}

void CResourceManager::ED_UpdateBlender(LPCSTR Name, IBlender* data)
{
    pstr N = pstr(Name);
    map_Blender::iterator I = m_blenders.find(N);
    if (I != m_blenders.end())
    {
        R_ASSERT(data->getDescription().CLS == I->second->getDescription().CLS);
        xr_delete(I->second);
        I->second = data;
    }
    else
    {
        m_blenders.emplace(xr_strdup(Name), data);
    }
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
void CResourceManager::_ParseList(sh_list& dest, LPCSTR names)
{
    if (nullptr == names || 0 == names[0])
        names = "$null";

    dest.clear();
    char* P = (char*)names;
    svector<char, 128> N;

    while (*P)
    {
        if (*P == ',')
        {
            // flush
            N.push_back(0);
            xr_strlwr(N.begin());

            fix_texture_name(N.begin());
            //. andy			if (strext(N.begin())) *strext(N.begin())=0;
            dest.push_back(N.begin());
            N.clear();
        }
        else
        {
            N.push_back(*P);
        }
        P++;
    }
    if (N.size())
    {
        // flush
        N.push_back(0);
        xr_strlwr(N.begin());

        fix_texture_name(N.begin());
        //. andy		if (strext(N.begin())) *strext(N.begin())=0;
        dest.push_back(N.begin());
    }
}

ShaderElement* CResourceManager::_CreateElement(ShaderElement&& S)
{
    if (S.passes.empty())
        return nullptr;

    // Search equal in shaders array
    for (ShaderElement* elem : v_elements)
        if (S.equal(*elem))
            return elem;

    // Create _new_ entry
    ShaderElement* N = v_elements.emplace_back(xr_new<ShaderElement>(std::move(S)));
    N->dwFlags |= xr_resource_flagged::RF_REGISTERED;
    return N;
}

void CResourceManager::_DeleteElement(const ShaderElement* S)
{
    if (0 == (S->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_elements, S))
        return;
    Msg("! ERROR: Failed to find compiled 'shader-element'");
}

Shader* CResourceManager::_cpp_Create(
    IBlender* B, LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    CBlender_Compile C;
    Shader S;

    //.
    // if (strstr(s_shader,"transparent"))	__asm int 3;

    // Access to template
    C.BT = B;
    C.bFFP = RImplementation.o.ffp;
    C.bDetail = FALSE;
#ifdef _EDITOR
    if (!C.BT)
    {
        ELog.Msg(mtError, "Can't find shader '%s'", s_shader);
        return 0;
    }
    C.bFFP = true;
#else
    UNUSED(s_shader);
#endif

    // Parse names
    _ParseList(C.L_textures, s_textures);
    _ParseList(C.L_constants, s_constants);
    _ParseList(C.L_matrices, s_matrices);

    // Compile element	(LOD0 - HQ)
    {
        C.iElement = SE_R1_NORMAL_HQ;
        C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_NORMAL_HQ] = _CreateElement(std::move(E));
    }

    // Compile element	(LOD1)
    {
        C.iElement = SE_R1_NORMAL_LQ;
        C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_NORMAL_LQ] = _CreateElement(std::move(E));
    }

    // Compile element
    {
        C.iElement = SE_R1_LPOINT;
        C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_LPOINT] = _CreateElement(std::move(E));
    }

    // Compile element
    {
        C.iElement = SE_R1_LSPOT;
        C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_LSPOT] = _CreateElement(std::move(E));
    }

    // Compile element
    {
        C.iElement = SE_R1_LMODELS;
        C.bDetail = TRUE; //.$$$ HACK :)
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[SE_R1_LMODELS] = _CreateElement(std::move(E));
    }

    // Compile element
    {
        C.iElement = 5;
        C.bDetail = FALSE;
        ShaderElement E;
        C._cpp_Compile(&E);
        S.E[5] = _CreateElement(std::move(E));
    }

    // Search equal in shaders array
    for (u32 it = 0; it < v_shaders.size(); it++)
        if (S.equal(v_shaders[it]))
            return v_shaders[it];

    // Create _new_ entry
    Shader* N = v_shaders.emplace_back(xr_new<Shader>(std::move(S)));
    N->dwFlags |= xr_resource_flagged::RF_REGISTERED;
    return N;
}

Shader* CResourceManager::_cpp_Create(LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    if (!GEnv.isDedicatedServer)
    {
        IBlender* pBlender = _GetBlender(s_shader ? s_shader : "null");
        if (!pBlender)
            return nullptr;
        return _cpp_Create(pBlender, s_shader, s_textures, s_constants, s_matrices);
    }
    return nullptr;
}

IReader* open_shader(pcstr shader)
{
    string_path shaderPath;

    FS.update_path(shaderPath, "$game_shaders$", RImplementation.getShaderPath());
    xr_strcat(shaderPath, shader);

    return FS.r_open(shaderPath);
}

void CResourceManager::CompatibilityCheck()
{
    ZoneScoped;

    // Check Shoker HQ Geometry Fix support
    {
        IReader* skinh = open_shader("skin.h");
        R_ASSERT3(skinh, "Can't open shader", "skin.h");
        xr_string str(static_cast<pcstr>(skinh->pointer()), skinh->length());

        bool hq_skinning = true;
        // search for (12.f / 32768.f)
        const auto check = [&](cpcstr searchBegin, cpcstr searchEnd) -> bool
        {
            cpcstr begin = strstr(str.c_str(), searchBegin);
            if (!begin)
                return false;

            cpcstr end = strstr(begin, searchEnd);
            if (!end)
                return false;

            str.assign(begin, end);
            pcstr ptr = str.data();

            if ((ptr = strstr(ptr, "12.")))     // 12.f or 12.0
            {
                if ((ptr = strstr(ptr, "/")))   // /
                    if (strstr(ptr, "32768."))  // 32768.f or 32768.0
                    {
                        hq_skinning = false;    // found
                        return true;
                    }
            }
            return false;
        };
        if (!check("u_position", "sbones_array"))
        {
            check("skinning_pos", "skinning_0");
        }
        RImplementation.m_hq_skinning = hq_skinning;
        FS.r_close(skinh);
    }
}

void CResourceManager::remember_recipe(
    Shader* S, IBlender* B, LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    // net780: первый рецепт, которым шейдер получен (равные шейдеры из разных рецептов - один объект)
    if (!S || S->recipe.set)
        return;
    S->recipe.blender = B;
    S->recipe.shader = s_shader;
    S->recipe.textures = s_textures;
    S->recipe.constants = s_constants;
    S->recipe.matrices = s_matrices;
    S->recipe.set = true;
    S->E_pipeline = RImplementation.pipeline_new() ? 1 : 0; // net788
    S->recipe.pinned = RImplementation.Resources->m_rt_scope; // net788: шейдер CRenderTarget
}

Shader* CResourceManager::Create(IBlender* B, LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    if (GEnv.isDedicatedServer)
        return nullptr;

    Shader* S = _cpp_Create(B, s_shader, s_textures, s_constants, s_matrices);
    remember_recipe(S, B, s_shader, s_textures, s_constants, s_matrices);
    return S;
}

Shader* CResourceManager::Create(LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    Shader* S = CreateByName(s_shader, s_textures, s_constants, s_matrices);
    remember_recipe(S, nullptr, s_shader, s_textures, s_constants, s_matrices);
    return S;
}

void CResourceManager::forget_blender(const IBlender* B)
{
    ScopeLock scope(&v_shaders_lock);
    for (Shader* S : v_shaders)
    {
        if (S->recipe.set && S->recipe.blender == B)
        {
            S->recipe.set = false;
            S->recipe.orphaned = true;
        }
    }
}

CResourceManager::PipelineSwitchStats CResourceManager::switch_pipeline()
{
    PipelineSwitchStats stats;
    // скрипты *.s - из каталога шейдеров нового конвейера (getShaderPath уже сменился). net783: лениво - при
    // первом _lua_HasShader/_lua_Create (сборка по рецепту ниже или новый шейдер); обмен наборов скриптов не трогает
    m_ls_dirty = true; // (CRender::switch_pipeline отмечает раньше - до новых целей кадра)
    const s8 to = RImplementation.pipeline_new() ? 1 : 0; // net788
    CTimer ls_timer;
    bool ls_counted = false;

    xr_vector<Shader*> list;
    {
        ScopeLock scope(&v_shaders_lock);
        list = v_shaders;
    }
    for (Shader* S : list)
    {
        // net788: шейдеры целей кадра - у каждого конвейера свои (цели спящего живут, r_keep_inactive); набор уже
        // нужного конвейера (созданы после смены - новые цели кадра) - не трогать
        if (S->recipe.pinned)
        {
            ++stats.pinned;
            continue;
        }
        if (S->E_pipeline == to)
        {
            ++stats.current;
            continue;
        }
        if (S->E_other_ready)
        {
            for (int i = 0; i < 6; ++i)
                std::swap(S->E[i], S->E_other[i]);
            if (S->E_pipeline >= 0)
                S->E_pipeline = to;
            ++stats.swapped;
            continue;
        }
        if (!S->recipe.set)
        {
            // не через Create (собран вручную) или бленд рецепта уже удалён (net781) - набор один на оба конвейера
            ++(S->recipe.orphaned ? stats.orphaned : stats.shared);
            continue;
        }
        const Shader::Recipe& r = S->recipe;
        if (!ls_counted && m_ls_dirty)
        {
            ls_counted = true;
            ls_timer.Start();
            LS_EnsureLoaded();
            stats.scripts_ms = ls_timer.GetElapsed_sec() * 1000.f;
        }
        Shader* T = r.blender ?
            _cpp_Create(r.blender, r.shader.c_str(), r.textures.c_str(), r.constants.c_str(), r.matrices.c_str()) :
            CreateByName(r.shader.c_str(), r.textures.c_str(), r.constants.c_str(), r.matrices.c_str());
        for (int i = 0; i < 6; ++i)
        {
            S->E_other[i] = S->E[i];
            S->E[i] = T ? T->E[i] : ref_selement{};
        }
        S->E_other_ready = true;
        S->E_pipeline = to;
        ++stats.compiled;
        // T - новый временный шейдер (никто не держит, его нет в списке) - удалить; найденный равный - оставить
        if (T && T != S && T->ref_count == 0 && std::find(list.begin(), list.end(), T) == list.end())
            xr_delete(T);
    }
    return stats;
}

Shader* CResourceManager::CreateByName(LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
    if (!GEnv.isDedicatedServer)
    {
#if defined(USE_DX9)
        const bool useCppBlender = RImplementation.o.ffp && _GetBlender(s_shader);
        if (!useCppBlender && _lua_HasShader(s_shader))
            return _lua_Create(s_shader, s_textures);
        return _cpp_Create(s_shader, s_textures, s_constants, s_matrices);
#else // TODO: DX11: When all shaders are ready switch to common path
        if (_lua_HasShader(s_shader))
            return _lua_Create(s_shader, s_textures);
        else
        {
            Shader* pShader = _cpp_Create(s_shader, s_textures, s_constants, s_matrices);
            if (pShader)
                return pShader;
            else
            {
                if (_lua_HasShader("stub_default"))
                    return _lua_Create("stub_default", s_textures);
                else
                {
                    FATAL("Can't find stub_default.s");
                    return 0;
                }
            }
        }
#endif
    }
    return nullptr;
}

void CResourceManager::Delete(const Shader* S)
{
    if (0 == (S->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_shaders, S))
        return;
    Msg("! ERROR: Failed to find complete shader");
}

void CResourceManager::DeferredUpload()
{
    if (!RHost().IsReady())
        return;

    ZoneScoped;

#if defined(USE_DX11)
    xr_parallel_for_each(m_textures, [&](auto m_tex) { m_tex.second->Load(); });
#elif defined(USE_OGL) // XXX: OGL: Set additional contexts for all worker threads?
    for (auto& texture : m_textures)
        texture.second->Load();
#else
#   error No graphics API selected or enabled!
#endif
}

void CResourceManager::DeferredUnload()
{
    if (!RHost().IsReady())
        return;

    ZoneScoped;

#if defined(USE_DX11)
    xr_parallel_for_each(m_textures, [&](auto m_tex) { m_tex.second->Unload(); });
#elif defined(USE_OGL) // XXX: OGL: Set additional contexts for all worker threads?
    for (auto& texture : m_textures)
        texture.second->Unload();
#else
#   error No graphics API selected or enabled!
#endif
}

#ifdef _EDITOR
void CResourceManager::ED_UpdateTextures(AStringVec* names)
{
    // 1. Unload
    if (names)
    {
        for (u32 nid = 0; nid < names->size(); nid++)
        {
            map_TextureIt I = m_textures.find((*names)[nid].c_str());
            if (I != m_textures.end())
                I->second->Unload();
        }
    }
    else
    {
        for (map_TextureIt t = m_textures.begin(); t != m_textures.end(); t++)
            t->second->Unload();
    }

    // 2. Load
    // DeferredUpload	();
}
#endif

void CResourceManager::_GetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps)
{
    m_base = c_base = m_lmaps = c_lmaps = 0;

    map_Texture::iterator I = m_textures.begin();
    map_Texture::iterator E = m_textures.end();
    for (; I != E; ++I)
    {
        u32 m = I->second->flags.MemoryUsage;
        if (strstr(I->first, "lmap"))
        {
            c_lmaps++;
            m_lmaps += m;
        }
        else
        {
            c_base++;
            m_base += m;
        }
    }
    static u32 s_last = 0; // net932: опись - не чаще раза в 10 с (t-report и stat_memory подряд)
    if (RHost().Frame().dwTimeGlobal - s_last > 10000 || !s_last)
    {
        s_last = RHost().Frame().dwTimeGlobal + 1;
        _TextureSummary();
    }
}
// net932 (RS3.0): что даст стриминг мипов - память по классам размера и сколько освободит потолок 1024/2048
// (без верхних мипов), крупнейшие текстуры. Зовётся из t-report (конец загрузки уровня) и командой r_tex_report.
void CResourceManager::_TextureSummary()
{
    struct Row
    {
        u32 mem, w, h, refs;
        shared_str name;
    };
    xr_vector<Row> rows;
    u64 by_class_mem[6]{};
    u32 by_class_cnt[6]{};
    u64 total = 0, save1024 = 0, save2048 = 0;
    for (auto& [name, tex] : m_textures)
    {
        const u32 m = tex->flags.MemoryUsage;
        if (!m)
            continue; // не загружена (или 1x1-заглушка без учёта)
        const u32 w = tex->get_Width(), h = tex->get_Height();
        const u32 d = std::max(w, h);
        int c = d <= 256 ? 0 : d <= 512 ? 1 : d <= 1024 ? 2 : d <= 2048 ? 3 : d <= 4096 ? 4 : 5;
        by_class_mem[c] += m;
        ++by_class_cnt[c];
        total += m;
        const auto saved = [&](u32 cap) -> u64 {
            u64 rest = m;
            for (u32 s = d; s > cap; s >>= 1)
                rest /= 4; // мип ниже - вчетверо меньше (хвост мипов - в пределах погрешности)
            return m - rest;
        };
        save1024 += saved(1024);
        save2048 += saved(2048);
        rows.push_back({m, w, h, tex->ref_count.load(), tex->cName});
    }
    static const char* cls[6] = {"<=256", "512", "1024", "2048", "4096", ">4096"};
    Msg("* tex-report: %u textures, %.1f MB", u32(rows.size()), double(total) / (1024.0 * 1024.0));
    for (int c = 0; c < 6; ++c)
        if (by_class_cnt[c])
            Msg("*   %6s: %5u textures, %8.1f MB", cls[c], by_class_cnt[c], double(by_class_mem[c]) / (1024.0 * 1024.0));
    Msg("*   cap 2048 frees %.1f MB, cap 1024 frees %.1f MB (top mips of distant/unused textures - what mip streaming "
        "can give)", double(save2048) / (1024.0 * 1024.0), double(save1024) / (1024.0 * 1024.0));
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.mem > b.mem; });
    for (size_t i = 0; i < rows.size() && i < 15; ++i)
        Msg("*   %7.1f MB %4ux%-4u refs %3u %s", double(rows[i].mem) / (1024.0 * 1024.0), rows[i].w, rows[i].h,
            rows[i].refs, rows[i].name.c_str());
}

void CResourceManager::_DumpMemoryUsage()
{
    xr_multimap<u32, std::pair<u32, shared_str>> mtex;

    // sort
    {
        map_Texture::iterator I = m_textures.begin();
        map_Texture::iterator E = m_textures.end();
        for (; I != E; ++I)
        {
            u32 m = I->second->flags.MemoryUsage;
            shared_str n = I->second->cName;
            mtex.emplace(m, std::make_pair(I->second->ref_count.load(), n));
        }
    }

    // dump
    {
        xr_multimap<u32, std::pair<u32, shared_str>>::iterator I = mtex.begin();
        xr_multimap<u32, std::pair<u32, shared_str>>::iterator E = mtex.end();
        for (; I != E; ++I)
            Msg("* %4.1f : [%4d] %s", float(I->first) / 1024.f, I->second.first, I->second.second.c_str());
    }
}

void CResourceManager::Evict()
{
    // TODO: DX11: check if we really need this method
}
/*
BOOL	CResourceManager::_GetDetailTexture(LPCSTR Name,LPCSTR& T, R_constant_setup* &CS)
{
    LPSTR N = LPSTR(Name);
    map_TD::iterator I = m_td.find	(N);
    if (I!=m_td.end())
    {
        T	= I->second.T;
        CS	= I->second.cs;
        return TRUE;
    } else {
        return FALSE;
    }
}*/
} // namespace xray::render::RENDER_NAMESPACE
