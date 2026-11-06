#pragma once

#include "ResourceManager.h"
#if defined(USE_DX11)
#include "Engine/Render/xrRender/rhi/dx11ResourceCreate.h" // net799: шейдеры через Diligent в модуле DG
#endif

namespace xray::render::RENDER_NAMESPACE
{

template <typename T>
struct ShaderTypeTraits;

template <>
struct ShaderTypeTraits<SVS>
{
    using MapType = CResourceManager::map_VS;

#if defined(USE_DX11)
    using LinkageType = D3D_CLASS_LINKAGE*; // net862
    using HWShaderType = rhi::VertexShader*;
    using BufferType = DWORD const*;
    using ResultType = HRESULT;
#else
#   error No graphics API selected or enabled!
#endif

    static inline const char* GetShaderExt() { return ".vs"; }

    static inline const char* GetCompilationTarget()
    {
        return HW.Caps.geometry_profile;
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* data)
    {
        entry = "main";

        if (strstr(data, "main_vs_1_1"))
        {
            target = "vs_1_1";
            entry = "main_vs_1_1";
        }
        else if (strstr(data, "main_vs_2_0"))
        {
            target = "vs_2_0";
            entry = "main_vs_2_0";
        }
#ifdef USE_DX9 // For DX10+ we always should use SM4.0 or higher
        else
#endif
        {
            target = GetCompilationTarget();
        }
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

#if defined(USE_DX11)
        res = CreateShaderFromBytecode(0, buffer, size, linkage, &sh, name); // net799: Diligent в модуле DG
#else
#   error No graphics API selected or enabled!
#endif

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_vertex; }
};

template <>
struct ShaderTypeTraits<SPS>
{
    using MapType = CResourceManager::map_PS;

#if defined(USE_DX11)
    using LinkageType = D3D_CLASS_LINKAGE*; // net862
    using HWShaderType = rhi::PixelShader*;
    using BufferType = DWORD const*;
    using ResultType = HRESULT;
#else
#   error No graphics API selected or enabled!
#endif

    static inline const char* GetShaderExt() { return ".ps"; }

    static inline const char* GetCompilationTarget()
    {
        return HW.Caps.raster_profile;
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* data)
    {
        entry = "main";
        if (strstr(data, "main_ps_1_1"))
        {
            target = "ps_1_1";
            entry = "main_ps_1_1";
        }
        else if (strstr(data, "main_ps_1_2"))
        {
            target = "ps_1_2";
            entry = "main_ps_1_2";
        }
        else if (strstr(data, "main_ps_1_3"))
        {
            target = "ps_1_3";
            entry = "main_ps_1_3";
        }
        else if (strstr(data, "main_ps_1_4"))
        {
            target = "ps_1_4";
            entry = "main_ps_1_4";
        }
        else if (strstr(data, "main_ps_2_0"))
        {
            target = "ps_2_0";
            entry = "main_ps_2_0";
        }
#ifdef USE_DX9 // For DX10+ we always should use SM4.0 or higher
        else
#endif
        {
            target = GetCompilationTarget();
        }
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

#if defined(USE_DX11)
        res = CreateShaderFromBytecode(1, buffer, size, linkage, &sh, name); // net799: Diligent в модуле DG
#else
#       error No graphics API selected or enabled!
#endif

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_pixel; }
};

template <>
struct ShaderTypeTraits<SGS>
{
    using MapType = CResourceManager::map_GS;

#   if defined(USE_DX11)
    using LinkageType = D3D_CLASS_LINKAGE*; // net862
    using HWShaderType = rhi::GeometryShader*;
    using BufferType = DWORD const*;
    using ResultType = HRESULT;
#   else
#       error No graphics API selected or enabled!
#   endif

    static inline const char* GetShaderExt() { return ".gs"; }

    static inline const char* GetCompilationTarget()
    {
#   ifdef USE_DX11
        switch (HW.FeatureLevel)
        {
        case D3D_FEATURE_LEVEL_10_0:
            return "gs_4_0";
        case D3D_FEATURE_LEVEL_10_1:
            return "gs_4_1";
        case D3D_FEATURE_LEVEL_11_0:
        case D3D_FEATURE_LEVEL_11_1:
        case D3D_FEATURE_LEVEL_12_0:
        case D3D_FEATURE_LEVEL_12_1:
            return "gs_5_0";
        }
#   endif
        NODEFAULT;
        return "gs_4_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* /*data*/)
    {
        target = GetCompilationTarget();
        entry = "main";
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

#   if defined(USE_DX11)
        res = CreateShaderFromBytecode(2, buffer, size, linkage, &sh, name); // net799: Diligent в модуле DG
#   else
#       error No graphics API selected or enabled!
#   endif

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_geometry; }
};

template <>
struct ShaderTypeTraits<SHS>
{
    using MapType = CResourceManager::map_HS;

#   if defined(USE_DX11)
    using LinkageType = D3D_CLASS_LINKAGE*; // net862
    using HWShaderType = rhi::HullShader*;
    using BufferType = DWORD const*;
    using ResultType = HRESULT;
#   else
#       error No graphics API selected or enabled!
#   endif

    static inline const char* GetShaderExt() { return ".hs"; }

    static inline const char* GetCompilationTarget()
    {
        return "hs_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* /*data*/)
    {
        target = GetCompilationTarget();
        entry = "main";
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

#   if defined(USE_DX11)
        res = CreateShaderFromBytecode(3, buffer, size, linkage, &sh, name); // net799: Diligent в модуле DG
#   else
#       error No graphics API selected or enabled!
#   endif

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_hull; }
};

template <>
struct ShaderTypeTraits<SDS>
{
    using MapType = CResourceManager::map_DS;

#if defined(USE_DX11)
    using LinkageType = D3D_CLASS_LINKAGE*; // net862
    using HWShaderType = rhi::DomainShader*;
    using BufferType = DWORD const*;
    using ResultType = HRESULT;
#else
#       error No graphics API selected or enabled!
#endif

    static inline const char* GetShaderExt() { return ".ds"; }

    static inline const char* GetCompilationTarget()
    {
        return "ds_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* /*data*/)
    {
        target = GetCompilationTarget();
        entry = "main";
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

#   if defined(USE_DX11)
        res = CreateShaderFromBytecode(4, buffer, size, linkage, &sh, name); // net799: Diligent в модуле DG
#   else
#       error No graphics API selected or enabled!
#   endif

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_domain; }
};

template <>
struct ShaderTypeTraits<SCS>
{
    using MapType = CResourceManager::map_CS;

#   if defined(USE_DX11)
    using LinkageType = D3D_CLASS_LINKAGE*; // net862
    using HWShaderType = rhi::ComputeShader*;
    using BufferType = DWORD const*;
    using ResultType = HRESULT;
#   else
#       error No graphics API selected or enabled!
#   endif

    static inline const char* GetShaderExt() { return ".cs"; }

    static inline const char* GetCompilationTarget()
    {
#   ifdef USE_DX11
        switch (HW.FeatureLevel)
        {
        case D3D_FEATURE_LEVEL_10_0:
            return "cs_4_0";
        case D3D_FEATURE_LEVEL_10_1:
            return "cs_4_1";
        case D3D_FEATURE_LEVEL_11_0:
        case D3D_FEATURE_LEVEL_11_1:
        case D3D_FEATURE_LEVEL_12_0:
        case D3D_FEATURE_LEVEL_12_1:
            return "cs_5_0";
        }
#   endif

        return "cs_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* /*data*/)
    {
        target = GetCompilationTarget();
        entry = "main";
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

#if defined(USE_DX11)
        res = CreateShaderFromBytecode(5, buffer, size, linkage, &sh, name); // net799: Diligent в модуле DG
#else
#   error No graphics API selected or enabled!
#endif

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_compute; }
};

template <>
inline CResourceManager::map_PS& CResourceManager::GetShaderMap()
{
    return m_ps;
}

template <>
inline CResourceManager::map_VS& CResourceManager::GetShaderMap()
{
    return m_vs;
}

template <>
inline CResourceManager::map_GS& CResourceManager::GetShaderMap()
{
    return m_gs;
}

template <>
inline CResourceManager::map_DS& CResourceManager::GetShaderMap()
{
    return m_ds;
}

template <>
inline CResourceManager::map_HS& CResourceManager::GetShaderMap()
{
    return m_hs;
}

template <>
inline CResourceManager::map_CS& CResourceManager::GetShaderMap()
{
    return m_cs;
}

template <typename T>
T* CResourceManager::CreateShader(cpcstr name, pcstr filename /*= nullptr*/, u32 flags /*= 0*/)
{
    typename ShaderTypeTraits<T>::MapType& sh_map = GetShaderMap<typename ShaderTypeTraits<T>::MapType>();
    // net780 (A3.2b): программы конвейеров живут рядом - у «нового» ключ с приставкой "dg|" (имена файлов в
    // gamedata/shaders/dg и r3 одинаковые, исходники и опции - разные). Файл и компиляция - по имени без приставки
    pcstr key = name;
    string512 key_buf;
    if (RImplementation.pipeline_new())
    {
        strconcat(key_buf, "dg|", name);
        key = key_buf;
    }
    pstr N = pstr(key);
    auto iterator = sh_map.find(N);

    if (iterator != sh_map.end())
        return iterator->second;
    else
    {
        T* sh = xr_new<T>();

        sh->dwFlags |= xr_resource_flagged::RF_REGISTERED;
        sh_map.emplace(sh->set_name(key), sh);
        if (0 == xr_stricmp(name, "null"))
        {
            sh->sh = 0;
            return sh;
        }

        // Remove ( and everything after it
        string_path shName;
        {
            if (filename == nullptr)
                filename = name;

            pcstr pchr = strchr(filename, '(');
            ptrdiff_t size = pchr ? pchr - filename : xr_strlen(filename);
            strncpy(shName, filename, size);
            shName[size] = 0;
        }

        // Open file
        string_path cname;
        strconcat(cname, RImplementation.getShaderPath(), shName,
            ShaderTypeTraits<T>::GetShaderExt());
        FS.update_path(cname, "$game_shaders$", cname);

        // Запомнить до подмены на заглушку: ниже cname перезаписывается путём
        // stub_default, и сообщение об ошибке назвало бы не тот шейдер.
        string_path requested;
        xr_strcpy(requested, cname);

        // Try to open
        IReader* file = FS.r_open(cname);

        // Here we can fallback to "stub_default"
        bool fallback = m_shader_fallback_allowed;
        bool compile_failed = false;
        if (!file && fallback)
        {
        fallback:
            fallback = false;

            string_path tmp;
            strconcat(tmp, "stub_default", ShaderTypeTraits<T>::GetShaderExt());

            // Two very different failures used to print the same line. "Missing"
            // sends you looking for a file that is sitting right there; what
            // actually happened is that it did not compile, and the compiler
            // errors are in the lines just above. Say which one it was.
            if (compile_failed)
                Msg("CreateShader: %s failed to compile (see the errors above). Replacing it with %s", cname, tmp);
            else
                Msg("CreateShader: %s is missing. Replacing it with %s", cname, tmp);
            strconcat(cname, RImplementation.getShaderPath(), tmp);
            FS.update_path(cname, "$game_shaders$", cname);
            file = FS.r_open(cname);
        }
        R_ASSERT3(file, "Shader file doesnt exist", cname);

        // Duplicate and zero-terminate
        const auto size = file->length();
        char* const data = (pstr)xr_alloca(size + 1);
        CopyMemory(data, file->pointer(), size);
        data[size] = 0;

        // Select target
        pcstr c_target, c_entry;
        ShaderTypeTraits<T>::GetCompilationTarget(c_target, c_entry, data);

#if defined(USE_D3DX)
#   ifdef NDEBUG
        flags |= D3DXSHADER_PACKMATRIX_ROWMAJOR;
#   else
        flags |= D3DXSHADER_PACKMATRIX_ROWMAJOR | (xrDebug::DebuggerIsPresent() ? D3DXSHADER_DEBUG : 0);
#   endif
#else
#   ifdef NDEBUG
        flags |= D3DCOMPILE_PACK_MATRIX_ROW_MAJOR | D3DCOMPILE_OPTIMIZATION_LEVEL3;
#   else
        flags |= D3DCOMPILE_PACK_MATRIX_ROW_MAJOR | D3DCOMPILE_DEBUG;
#   endif
#endif

        // Compile
        HRESULT const _hr = RImplementation.shader_compile(name, file, c_entry, c_target, flags, (void*&)sh);

        FS.r_close(file);

        VERIFY(SUCCEEDED(_hr));

        if (FAILED(_hr) && fallback)
        {
            compile_failed = true;
            goto fallback;
        }

        // Долг закрыт: сообщение называет шейдер, цель компиляции и код ошибки.
        // Без них диалог отправлял искать неисправность в настройках, тогда как
        // виноват мог быть один конкретный шейдер - именно так выглядел переход
        // R2 -> R4 при смене рендера на лету, где устройство осталось уровня
        // DX10 и ps_5_0 не создавался. Компиляторные ошибки по-прежнему выше в
        // логе, здесь только опознание.
        if (FAILED(_hr))
        {
            string512 detail;
            xr_sprintf(detail,
                "Shader failed: %s (%s), hr = 0x%08x.\n\n"
                "The compiler errors are in the log above.\n"
                "Your video card may not meet game requirements - try to lower game settings.",
                requested, c_target, u32(_hr));
            CHECK_OR_EXIT(false, detail);
        }

        return sh;
    }
}

template <typename T>
bool CResourceManager::DestroyShader(const T* sh)
{
    if (0 == (sh->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return false;

    typename ShaderTypeTraits<T>::MapType& sh_map = GetShaderMap<typename ShaderTypeTraits<T>::MapType>();

    pstr N = pstr(sh->cName.c_str());
    auto iterator = sh_map.find(N);

    if (iterator != sh_map.end())
    {
        sh_map.erase(iterator);
        return true;
    }

    Msg("! ERROR: Failed to find compiled shader '%s'", sh->cName.c_str());
    return false;
}
} // namespace xray::render::RENDER_NAMESPACE
