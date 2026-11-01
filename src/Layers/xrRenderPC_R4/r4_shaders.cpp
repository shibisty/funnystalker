#include "stdafx.h"
#include <filesystem> // net1006
#include "r2.h"
#include "Layers/xrRender/ShaderResourceTraits.h"
#include "xrCore/FileCRC32.h"

namespace xray::render::RENDER_NAMESPACE
{
void CRender::addShaderOption(const char* name, const char* value)
{
    D3D_SHADER_MACRO macro = {name, value};
    m_ShaderOptions.push_back(macro);
}

#ifdef XR_RENDER_DG
// net856: счётчики сверки отражений - общие для всех видов шейдеров (static в шаблоне был бы свой у каждого вида)
static void refl_check_note(bool ok, const std::string& diff, LPCSTR file_name)
{
    static u32 checked = 0, differ = 0, failed = 0;
    ++checked;
    if (!ok)
        ++failed;
    if (!diff.empty() && ++differ <= 40)
        Msg("! dg: reflection differs %s: %s", file_name, diff.c_str());
    if (checked % 100 == 0)
        Msg("* dg: reflection check - shaders %u, differ %u, no Diligent reflection %u", checked, differ, failed);
}
#endif

template <typename T>
static HRESULT create_shader(DWORD const* buffer, size_t const buffer_size, LPCSTR const file_name,
    T*& result, bool const dx9compatibility)
{
    HRESULT _hr = ShaderTypeTraits<T>::CreateHWShader(buffer, buffer_size, result->sh);
    if (!SUCCEEDED(_hr))
    {
        Log("! Shader: ", file_name);
        Msg("! CreateHWShader hr == 0x%08x", _hr);
        return E_FAIL;
    }

#if defined(DEBUG) && !defined(XR_RENDER_DG) // net844: в модуле DG шейдер - IShader (имя - в его описании)
    if (result->sh)
    {
        result->sh->SetPrivateData(WKPDID_D3DDebugObjectName, xr_strlen(file_name), file_name);
    }
#endif

#ifdef XR_RENDER_DG
    // net859/862 (G.3 e): отражение - всегда Diligent (DXIL D3DReflect не читает; fxc - сверено net856: 200 шейдеров без
    // расхождений). -dg_refl_check (fxc) - сверка с D3DReflect бэкенда
    rhi::ShaderReflection refl;
    if (!dg::reflect_shader(result->sh, refl))
    {
        Msg("! dg: no Diligent reflection for %s", file_name);
        return E_FAIL;
    }
    {
        static const bool check = strstr(Core.Params, "-dg_refl_check") != nullptr;
        if (check && !dg::dxc_mode())
        {
            rhi::ShaderReflection refl_d3d;
            const bool ok = dg::reflect_bytecode_d3d(buffer, buffer_size, refl_d3d);
            refl_check_note(ok, ok ? rhi::reflection_diff(refl_d3d, refl) : std::string("no D3D reflection"), file_name);
        }
    }
    result->constants.dx9compatibility = dx9compatibility;
    result->constants.parse(refl, ShaderTypeTraits<T>::GetShaderDest());
    return _hr;
#else
    ID3DShaderReflection* pReflection = 0;
    _hr = D3DReflect(buffer, buffer_size, IID_ID3DShaderReflection, (void**)&pReflection);

    if (SUCCEEDED(_hr) && pReflection)
    {
        result->constants.dx9compatibility = dx9compatibility;
        // net856: отражение без API
        rhi::ShaderReflection refl;
        R_constant_table::reflect_d3d(pReflection, refl);
        // Parse constant table data
        result->constants.parse(refl, ShaderTypeTraits<T>::GetShaderDest());

        _RELEASE(pReflection);
    }
    else
    {
        Msg("! D3DReflectShader %s hr == 0x%08x", file_name, _hr);
    }

    return _hr;
#endif // XR_RENDER_DG
}

static HRESULT create_shader(LPCSTR const pTarget, DWORD const* buffer, size_t const buffer_size, LPCSTR const file_name,
    void*& result, bool const disasm, bool dx9compatibility)
{
    HRESULT _result = E_FAIL;
    pcstr extension = ".hlsl";
    if (pTarget[0] == 'p')
    {
        extension = ".ps";
        _result = create_shader(buffer, buffer_size, file_name, (SPS*&)result, dx9compatibility);
    }
    else if (pTarget[0] == 'v')
    {
        extension = ".vs";
        SVS* svs_result = (SVS*)result;
        _result = create_shader(buffer, buffer_size, file_name, svs_result, dx9compatibility);
        if (SUCCEEDED(_result))
        {
            //	Store input signature (need only for VS)
            ID3DBlob* pSignatureBlob = nullptr;
#ifdef XR_RENDER_DG
            // net859/862: в модуле DG сигнатура - только часть ключа PSO (входной формат строит Diligent); у DXIL её для
            // D3DGetInputSignatureBlob нет - метка по содержимому шейдера (блоб - бэкенд, d3dcompiler там)
            const u32 key[2] = {crc32(buffer, u32(buffer_size)), u32(buffer_size)};
            pSignatureBlob = dg::make_blob(key, sizeof(key));
#else
            CHK_DX(D3DGetInputSignatureBlob(buffer, buffer_size, &pSignatureBlob));
#endif
            VERIFY(pSignatureBlob);

            svs_result->signature = RImplementation.Resources->_CreateInputSignature(pSignatureBlob);

            _RELEASE(pSignatureBlob);
        }
    }
    else if (pTarget[0] == 'g')
    {
        extension = ".gs";
        _result = create_shader(buffer, buffer_size, file_name, (SGS*&)result, dx9compatibility);
    }
    else if (pTarget[0] == 'c')
    {
        extension = ".cs";
        _result = create_shader(buffer, buffer_size, file_name, (SCS*&)result, dx9compatibility);
    }
    else if (pTarget[0] == 'h')
    {
        extension = ".hs";
        _result = create_shader(buffer, buffer_size, file_name, (SHS*&)result, dx9compatibility);
    }
    else if (pTarget[0] == 'd')
    {
        extension = ".ds";
        _result = create_shader(buffer, buffer_size, file_name, (SDS*&)result, dx9compatibility);
    }
    else
    {
        NODEFAULT;
    }

    if (disasm)
    {
#ifdef XR_RENDER_DG
        std::string text; // net862: дизассемблер fxc - бэкенд
        if (!dg::disassemble(buffer, buffer_size, text))
            return _result;
        string_path dname;
        strconcat(sizeof(dname), dname, "disasm" DELIMITER, file_name, extension);
        IWriter* W = FS.w_open("$app_data_root$", dname);
        W->w(text.data(), text.size());
        FS.w_close(W);
#else
        ID3DBlob* disasm = 0;
        D3DDisassemble(buffer, buffer_size, FALSE, 0, &disasm);
        if (!disasm)
            return _result;

        string_path dname;
        strconcat(sizeof(dname), dname, "disasm" DELIMITER, file_name, extension);
        IWriter* W = FS.w_open("$app_data_root$", dname);
        W->w(disasm->GetBufferPointer(), disasm->GetBufferSize());
        FS.w_close(W);
        _RELEASE(disasm);
#endif
    }

    return _result;
}

#ifndef XR_RENDER_DG // net862: в модуле DG include читает dxc_read_include (fxc и DXC - через бэкенд)
class includer : public ID3DInclude
{
public:
    HRESULT __stdcall Open(
        D3D10_INCLUDE_TYPE IncludeType, LPCSTR pFileName, LPCVOID pParentData, LPCVOID* ppData, UINT* pBytes)
    {
        string_path pname;
        strconcat(pname, RImplementation.getShaderPath(), pFileName);
        IReader* R = FS.r_open("$game_shaders$", pname);
        if (nullptr == R)
        {
            // possibly in shared directory or somewhere else - open directly
            R = FS.r_open("$game_shaders$", pFileName);
            if (nullptr == R)
                return E_FAIL;
        }

        // duplicate and zero-terminate
        const size_t size = R->length();
        u8* data = xr_alloc<u8>(size + 1);
        CopyMemory(data, R->pointer(), size);
        data[size] = 0;
        FS.r_close(R);

        *ppData = data;
        *pBytes = size;
        return D3D_OK;
    }
    HRESULT __stdcall Close(LPCVOID pData)
    {
        auto mutableData = const_cast<LPVOID>(pData);
        xr_free(mutableData);
        return D3D_OK;
    }
};
#endif

#ifdef XR_RENDER_DG
// net856 (G.3 c): include для DXC и fxc (net862) - каталог шейдеров рендера, затем общий
static bool dxc_read_include(const char* name, std::vector<char>& out, void*)
{
    string_path pname;
    strconcat(pname, RImplementation.getShaderPath(), name);
    IReader* R = FS.r_open("$game_shaders$", pname);
    if (!R)
        R = FS.r_open("$game_shaders$", name);
    if (!R)
        return false;
    out.assign(static_cast<const char*>(R->pointer()), static_cast<const char*>(R->pointer()) + R->length());
    FS.r_close(R);
    return true;
}

static void dxc_check(IReader* fs, pcstr entry, pcstr target, const D3D_SHADER_MACRO* options, pcstr file)
{
    static u32 probed = 0, failed = 0;
    std::vector<std::pair<std::string, std::string>> macros;
    for (const D3D_SHADER_MACRO* m = options; m && m->Name; ++m)
        macros.emplace_back(m->Name, m->Definition ? m->Definition : "");
    std::string errors;
    const bool ok = dg::dxc_probe(static_cast<const char*>(fs->pointer()), fs->length(), entry, target, macros,
        dxc_read_include, nullptr, errors);
    ++probed;
    if (!ok)
    {
        ++failed;
        if (failed <= 30)
        {
            // первая строка с error - самое полезное; весь вывод - слишком длинный
            const char* e = strstr(errors.c_str(), "error");
            Msg("! dg: DXC failed %s (%s %s): %.300s", file, target, entry, e ? e : errors.c_str());
        }
    }
    if (probed % 100 == 0)
        Msg("* dg: DXC check - shaders %u, failed %u", probed, failed);
}
#endif

class shader_name_holder
{
    size_t pos{};
    string_path name;

public:
    void append(cpcstr string)
    {
        const size_t size = xr_strlen(string);
        for (size_t i = 0; i < size; ++i)
        {
            name[pos] = string[i];
            ++pos;
        }
    }

    void append(u32 value)
    {
        name[pos] = '0' + char(value); // NOLINT
        ++pos;
    }

    void finish()
    {
        name[pos] = '\0';
    }

    pcstr c_str() const { return name; }
};

class shader_options_holder
{
    size_t pos{};
    D3D_SHADER_MACRO m_options[128];

public:
    void add(const xr_vector<D3D_SHADER_MACRO>& macros)
    {
        for (auto macro : macros)
        {
            m_options[pos] = std::move(macro);
            ++pos;
        }
    }

    void add(cpcstr name, cpcstr value)
    {
        m_options[pos] = { name, value };
        ++pos;
    }

    void finish()
    {
        m_options[pos] = { nullptr, nullptr };
    }

    D3D_SHADER_MACRO* data() { return m_options; }
};

HRESULT CRender::shader_compile(pcstr name, IReader* fs, pcstr pFunctionName,
    pcstr pTarget, u32 Flags, void*& result)
{
    shader_options_holder options;
    shader_name_holder sh_name;

    // Don't move these variables to lower scope!
    string32 c_smap;
    string32 c_gloss;
    string32 c_sun_shafts;
    string32 c_ssao;
    string32 c_sun_quality;
    char c_msaa_samples[2];
    char c_msaa_current_sample[2];

    // options:
    const auto appendShaderOption = [&](u32 option, cpcstr macro, cpcstr value)
    {
        if (option)
            options.add(macro, value);

        sh_name.append(option);
    };

    // External defines
    options.add(m_ShaderOptions);

    // Shadow map size
    {
        xr_itoa(m_SMAPSize, c_smap, 10);
        options.add("SMAP_size", c_smap);
        sh_name.append(c_smap);
    }

#ifdef XR_RENDER_DG
    if (RImplementation.pipeline_new()) // net776: у «классики» - шейдеры r3 без опций DG
    {
    // net439: шейдеры G-буфера DG пишут смещение точки за кадр (f_deffer.velocity, gamedata/shaders/dg)
    appendShaderOption(true, "DG_VELOCITY", "1");
    // net448: сборка 1 берёт AO из s_occ (GTAO DG); 2 - показать AO
    appendShaderOption(RImplementation.o.dg_gtao != 0, "DG_GTAO", "1");
    appendShaderOption(RImplementation.o.dg_gtao == 2, "DG_GTAO_SHOW", "1");
    // net452: вход шейдеров солнца - старый путь каскадов (квад) или новый (объём каскада), dg_sun_in.h
    appendShaderOption(RImplementation.o.oldshadowcascades, "DG_SUN_OLD", "1");
    // net467: G-буфер 2 (common_samplers.h, common_functions.h)
    appendShaderOption(RImplementation.o.dg_gbuffer, "DG_GBUFFER2", "1");
    // net997: самозатенение POM - солнце читает velocity.w (цель векторов есть только без MSAA)
    appendShaderOption(!RImplementation.o.msaa, "DG_POM_SHADOW", "1");
    // net1008: ревизия кэша шейдеров - кэш сверяет CRC только главного файла, правки include (hmodel.h, sload.h) его не
    // сбрасывают. Поднять номер при правке общих include - кэш соберётся заново, без чистки папок на ходу
    {
        static constexpr cpcstr cache_rev = "1070"; // net1070: dg_glassblock.h (отражение неба слабее, dg_gb.y); net1069: те же шейдеры стеклоблока, но доставлены в gamedata игры (были старые, GB1); net1068: dg_glassblock.h, deffer_base_bump.ps (DG_GB_HARD, временно); net1066: deffer_base_bump.ps, dg_glassblock.h (отладка 10-11); net1065: dg_glassblock.h (отладка 8-9); net1063: dg_glassblock.h (отладка dg_gb); net1062: dg_glassblock.h, deffer_base_bump.ps (GB2: сквозной вид стеклоблоков, DG_GB_FWD/DG_GB_CLIP); net1060: dg_glassblock.h, deffer_base_bump.ps (стеклоблоки); net1059: dx11/tess.ds (Phong гаснет у рёбер); net1055: dx11/tess.h (деление Phong по углу нормалей); // net1053: dg_ground.h, rain_patch_normal.ps, deffer_impl_flat.ps - низины и сток; // net1052: tess.h (мип деления от высоты); net1050: dx11/tess.h, tess.hs - деление от высоты; // net1026: sload.h (dg_h), dg_wet_relief.h; // net1017: sload.h, dx11/tess.* - тесселяция и дальность материала
        options.add("DG_CACHE_REV", cache_rev);
        sh_name.append(cache_rev);
    }
    }
#endif

    // FP16 Filter
    appendShaderOption(o.fp16_filter, "FP16_FILTER", "1");

    // FP16 Blend
    appendShaderOption(o.fp16_blend, "FP16_BLEND", "1");

    // HW smap
    appendShaderOption(o.HW_smap, "USE_HWSMAP", "1");

    // HW smap PCF
    appendShaderOption(o.HW_smap_PCF, "USE_HWSMAP_PCF", "1");

    // Fetch4
    appendShaderOption(o.HW_smap_FETCH4, "USE_FETCH4", "1");

    // SJitter
    appendShaderOption(o.sjitter, "USE_SJITTER", "1");

    // Branching
    appendShaderOption(HW.Caps.raster_major >= 3, "USE_BRANCHING", "1");

    // Vertex texture fetch
    appendShaderOption(HW.Caps.geometry.bVTF, "USE_VTF", "1");

    // Tshadows
    appendShaderOption(o.Tshadows, "USE_TSHADOWS", "1");

    // Motion blur
    appendShaderOption(o.mblur, "USE_MBLUR", "1");

    // Sun filter
    appendShaderOption(o.sunfilter, "USE_SUNFILTER", "1");

    // Static sun on R2 and higher
    appendShaderOption(o.sunstatic, "USE_R2_STATIC_SUN", "1");

    // Force gloss
    {
        xr_sprintf(c_gloss, "%f", o.forcegloss_v);
        appendShaderOption(o.forcegloss, "FORCE_GLOSS", c_gloss);
    }

    // Force skinw
    appendShaderOption(o.forceskinw, "SKIN_COLOR", "1");

    // SSAO Blur
    appendShaderOption(o.ssao_blur_on, "USE_SSAO_BLUR", "1");

    // SSAO HDAO
    if (o.ssao_hdao)
    {
        options.add("HDAO", "1");
        sh_name.append(static_cast<u32>(1)); // HDAO on
        sh_name.append(static_cast<u32>(0)); // HBAO off
        sh_name.append(static_cast<u32>(0)); // Half data off
    }
    else // SSAO HBAO
    {
        sh_name.append(static_cast<u32>(0)); // HDAO off
        sh_name.append(o.ssao_hbao);         // HBAO on/off
        sh_name.append(o.ssao_half_data);    // Half data on/off

        if (o.ssao_hbao)
        {
            if (o.ssao_half_data)
                options.add("SSAO_OPT_DATA", "2");
            else
                options.add("SSAO_OPT_DATA", "1");

            if (o.hbao_vectorized)
                options.add("VECTORIZED_CODE", "1");

            options.add("USE_HBAO", "1");
        }
    }

    // skinning
    // SKIN_NONE
    appendShaderOption(m_skinning < 0, "SKIN_NONE", "1");

    // SKIN_0
    appendShaderOption(0 == m_skinning, "SKIN_0", "1");

    // SKIN_1
    appendShaderOption(1 == m_skinning, "SKIN_1", "1");

    // SKIN_2
    appendShaderOption(2 == m_skinning, "SKIN_2", "1");

    // SKIN_3
    appendShaderOption(3 == m_skinning, "SKIN_3", "1");

    // SKIN_4
    appendShaderOption(4 == m_skinning, "SKIN_4", "1");

    //	Igor: need restart options
    // Soft water
    {
        const bool softWater = RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_SOFT_WATER);
        appendShaderOption(softWater, "USE_SOFT_WATER", "1");
    }

    // Soft particles
    {
        const bool useSoftParticles = RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES);
        appendShaderOption(useSoftParticles, "USE_SOFT_PARTICLES", "1");
    }

    // Depth of field
    {
        const bool dof = RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_DOF);
        appendShaderOption(dof, "USE_DOF", "1");
    }

    // Sun shafts
    if (RImplementation.o.advancedpp && ps_r_sun_shafts)
    {
        xr_sprintf(c_sun_shafts, "%d", ps_r_sun_shafts);
        options.add("SUN_SHAFTS_QUALITY", c_sun_shafts);
        sh_name.append(ps_r_sun_shafts);
    }
    else
        sh_name.append(static_cast<u32>(0));

    if (RImplementation.o.advancedpp && ps_r_ssao)
    {
        xr_sprintf(c_ssao, "%d", ps_r_ssao);
        options.add("SSAO_QUALITY", c_ssao);
        sh_name.append(ps_r_ssao);
    }
    else
        sh_name.append(static_cast<u32>(0));

    // Sun quality
    if (RImplementation.o.advancedpp && ps_r_sun_quality)
    {
        xr_sprintf(c_sun_quality, "%d", ps_r_sun_quality);
        options.add("SUN_QUALITY", c_sun_quality);
        sh_name.append(ps_r_sun_quality);
    }
    else
        sh_name.append(static_cast<u32>(0));

    // Steep parallax
    {
        const bool steepParallax = RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX);
        appendShaderOption(steepParallax, "ALLOW_STEEPPARALLAX", "1");
    }

    // Geometry buffer optimization
    appendShaderOption(o.gbuffer_opt, "GBUFFER_OPTIMIZATION", "1");

    // Shader Model 4.1
    appendShaderOption(o.dx11_sm4_1, "SM_4_1", "1");

    // Shader Model 5.0
    appendShaderOption(HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0, "SM_5", "1");

    // Double precision
    appendShaderOption(HW.DoublePrecisionFloatShaderOps, "DOUBLE_PRECISION", "1");

    // Extended doubles instructions
    appendShaderOption(HW.ExtendedDoublesShaderInstructions, "EXTENDED_DOUBLES", "1");

    // SAD4 intrinsic support
    appendShaderOption(HW.SAD4ShaderInstructions, "SAD4_SUPPORTED", "1");

    // Minmax SM
    appendShaderOption(o.minmax_sm, "USE_MINMAX_SM", "1");

    // Shadow of Chernobyl compatibility
    // Mirrors xrRenderPC_GL/rgl_shaders.cpp - SoC lightmaps and tonemapping
    // differ from CoP, and the r3 shaders gate those differences on this macro.
    appendShaderOption(RHost().IsShadowOfChernobylMode(), "USE_SHOC_RESOURCES", "1");

    // Be carefull!!!!! this should be at the end to correctly generate
    // compiled shader name;
    // add a #define for DX10_1 MSAA support
    if (o.msaa)
    {
        appendShaderOption(o.msaa, "USE_MSAA", "1");

        // Number of samples
        {
            c_msaa_samples[0] = char(o.msaa_samples) + '0';
            c_msaa_samples[1] = 0;
            appendShaderOption(o.msaa_samples, "MSAA_SAMPLES", c_msaa_samples);
        }
        // Current sample
        {
            if (m_MSAASample < 0 || o.msaa_opt)
                c_msaa_current_sample[0] = '0';
            else
                c_msaa_current_sample[0] = '0' + char(m_MSAASample);
            c_msaa_current_sample[1] = 0;

            appendShaderOption(m_MSAASample >= 0 ? m_MSAASample : 0,
                "ISAMPLE", c_msaa_current_sample);
        }

        appendShaderOption(o.msaa_opt, "MSAA_OPTIMIZATION", "1");

        switch (o.msaa_alphatest)
        {
        case MSAA_ATEST_DX10_0_ATOC:
            options.add("MSAA_ALPHATEST_DX10_0_ATOC", "1");

            sh_name.append(static_cast<u32>(1)); // DX10_0_ATOC   on
            sh_name.append(static_cast<u32>(0)); // DX10_1_ATOC   off
            sh_name.append(static_cast<u32>(0)); // DX10_1_NATIVE off
            break;
        case MSAA_ATEST_DX10_1_ATOC:
            options.add("MSAA_ALPHATEST_DX10_1_ATOC", "1");

            sh_name.append(static_cast<u32>(0)); // DX10_0_ATOC   off
            sh_name.append(static_cast<u32>(1)); // DX10_1_ATOC   on
            sh_name.append(static_cast<u32>(0)); // DX10_1_NATIVE off
            break;
        case MSAA_ATEST_DX10_1_NATIVE:
            options.add("MSAA_ALPHATEST_DX10_1", "1");

            sh_name.append(static_cast<u32>(0)); // DX10_0_ATOC   off
            sh_name.append(static_cast<u32>(0)); // DX10_1_ATOC   off
            sh_name.append(static_cast<u32>(1)); // DX10_1_NATIVE on
            break;
        default:
            sh_name.append(static_cast<u32>(0)); // DX10_0_ATOC   off
            sh_name.append(static_cast<u32>(0)); // DX10_1_ATOC   off
            sh_name.append(static_cast<u32>(0)); // DX10_1_NATIVE off
        }
    }
    else
    {
        sh_name.append(static_cast<u32>(0)); // MSAA off
        sh_name.append(static_cast<u32>(0)); // No MSAA samples
        sh_name.append(static_cast<u32>(0)); // No MSAA optimization
        sh_name.append(static_cast<u32>(0)); // DX10_0_ATOC   off
        sh_name.append(static_cast<u32>(0)); // DX10_1_ATOC   off
        sh_name.append(static_cast<u32>(0)); // DX10_1_NATIVE off
    }

    // finish
    options.finish();
    sh_name.finish();

    HRESULT _result = E_FAIL;

    char extension[3];
    strncpy_s(extension, pTarget, 2);

    pcstr renderer;
    if (HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0)
        renderer = "r4" DELIMITER;
    else if (HW.FeatureLevel >= D3D_FEATURE_LEVEL_10_0)
        renderer = "r3" DELIMITER;
    else
    {
        renderer = "r4_level9" DELIMITER;
        R_ASSERT(!"Feature levels lower than 10.0 are unsupported");
    }
#ifdef XR_RENDER_DG
    if (RImplementation.pipeline_new()) // net776: «классика» - кэш и исходники R4
        renderer = "dg" DELIMITER; // net438: свой кэш - исходники свои (gamedata/shaders/dg)
    if (dg::dxc_mode()) // net859: DXIL - свой кэш (исходники те же); net867 - по ступени (dg_dxc66, r3_dxc66)
    {
        static string32 dirs[2];
        const unsigned sm = dg::shader_tier().sm ? dg::shader_tier().sm : 0x60;
        string32& dir = dirs[RImplementation.pipeline_new() ? 0 : 1];
        // net1127: Vulkan - SPIR-V, свой кэш (spv), не DXIL
        xr_sprintf(dir, "%s_%s%x" DELIMITER, RImplementation.pipeline_new() ? "dg" : "r3",
            !strcmp(dg::render_api(), "vulkan") ? "spv" : "dxc", sm);
        renderer = dir;
    }
#endif

    string_path filename;
    strconcat(sizeof(filename), filename, renderer, name, ".", extension);

    string_path file_name;
    {
        string_path file;
        strconcat(sizeof(file), file, "shaders_cache_oxr" DELIMITER, filename, DELIMITER, sh_name.c_str());
        strconcat(sizeof(filename), filename, filename, DELIMITER, sh_name.c_str());
        FS.update_path(file_name, "$app_data_root$", file);
    }

    string_path shadersFolder;
    FS.update_path(shadersFolder, "$game_shaders$", RImplementation.getShaderPath());

    u32 fileCrc = 0;
    getFileCrc32(fs, shadersFolder, fileCrc);
    fs->seek(0);

#ifdef XR_RENDER_DG
    // net856 (G.3 c): проба DXC на каждом шейдере (и из кэша), результат не используется
    {
        static const bool dxc = strstr(Core.Params, "-dg_dxc_check") != nullptr;
        if (dxc)
            dxc_check(fs, pFunctionName, pTarget, options.data(), filename);
    }
#endif

    // net1006: список файлов FS снят при запуске - кэш, убранный/удалённый на ходу (очистка кэша при правке include),
    // он считал существующим, и r_open падал (FileDownload). Проверка на диске - и мимо кэша, если файла нет
    std::error_code cache_ec;
    if (FS.exist(file_name) && std::filesystem::exists(file_name, cache_ec))
    {
        IReader* file = FS.r_open(file_name);
        if (file->length() > 4)
        {
            const bool dx9compatibility = file->r_u32();

            u32 savedFileCrc = file->r_u32();
            if (savedFileCrc == fileCrc)
            {
                u32 savedBytecodeCrc = file->r_u32();
                u32 bytecodeCrc = crc32(file->pointer(), file->elapsed());
                if (bytecodeCrc == savedBytecodeCrc)
                {
#ifdef DEBUG
                    Log("* Loading shader:", file_name);
#endif
                    _result =
                        create_shader(pTarget, (DWORD*)file->pointer(), file->elapsed(),
                            filename, result, o.disasm, dx9compatibility);
                }
            }
        }
        file->close();
    }

#ifdef XR_RENDER_DG
    if (FAILED(_result))
    {
        // net859: DXC (SM 6.0, HLSL 2018) через Diligent; net862: fxc - тоже бэкенд (dg::compile_fxc, повтор с
        // D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY при X3523 - там же). Кэш - тот же формат
        std::vector<std::pair<std::string, std::string>> macros;
        for (const D3D_SHADER_MACRO* m = options.data(); m && m->Name; ++m)
            macros.emplace_back(m->Name, m->Definition ? m->Definition : "");
        std::vector<unsigned char> code;
        std::string errors;
        const bool dxc = dg::dxc_mode();
        bool dx9compatibility = false;
        bool ok = dxc ?
            dg::compile_dxc(static_cast<const char*>(fs->pointer()), fs->length(), pFunctionName, pTarget, macros,
                dxc_read_include, nullptr, &code, errors) :
            dg::compile_fxc(static_cast<const char*>(fs->pointer()), fs->length(), pFunctionName, pTarget, macros,
                dxc_read_include, nullptr, Flags, &code, errors, dx9compatibility);
        // net1007: DXC не собрал (старый синтаксис исходников R3 - texture2D, эффекты) - повтор через fxc, а не вылет
        // (классический конвейер r_pipeline 0 на SSAO HBAO); в лог - обе причины
        if (!ok && dxc && strcmp(dg::render_api(), "vulkan")) // net1127: на Vulkan fxc (DXBC) не подходит
        {
            const char* e = strstr(errors.c_str(), "error");
            Msg("! dg: DXC compile failed %s: %.400s - retry with fxc", file_name, e ? e : errors.c_str());
            std::vector<unsigned char> code_fxc;
            std::string errors_fxc;
            ok = dg::compile_fxc(static_cast<const char*>(fs->pointer()), fs->length(), pFunctionName, pTarget, macros,
                dxc_read_include, nullptr, Flags, &code_fxc, errors_fxc, dx9compatibility);
            if (ok)
                code.swap(code_fxc);
            else
                errors += "\n[fxc] " + errors_fxc;
        }
        if (ok)
        {
            IWriter* file = FS.w_open(file_name);
            file->w_u32(dx9compatibility);
            file->w_u32(fileCrc);
            file->w_u32(crc32(code.data(), u32(code.size()))); // Do not write anything below this line (crc32)
            file->w(code.data(), code.size());
            FS.w_close(file);
#ifdef DEBUG
            Log("- Compile shader:", file_name);
#endif
            _result = create_shader(pTarget, (DWORD*)code.data(), code.size(), filename, result, o.disasm,
                dx9compatibility);
        }
        else
        {
            const char* e = strstr(errors.c_str(), "error");
            Msg("! dg: %s compile failed %s: %.400s", dxc ? "DXC" : "fxc", file_name, e ? e : errors.c_str());
            _result = E_FAIL;
        }
        return _result;
    }
#else
    if (FAILED(_result))
    {
        includer Includer;
        LPD3DBLOB pShaderBuf = NULL;
        LPD3DBLOB pErrorBuf = NULL;
        _result = HW.D3DCompile(fs->pointer(), fs->length(), "", options.data(),
            &Includer, pFunctionName, pTarget, Flags, 0, &pShaderBuf, &pErrorBuf);

        if (FAILED(_result) && pErrorBuf)
        {
            cpcstr str = static_cast<cpcstr>(pErrorBuf->GetBufferPointer());
            if (strstr(str, "error X3523")) // is there a better way?
            {
                pErrorBuf = nullptr;
                Flags |= D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY;
                _result = HW.D3DCompile(fs->pointer(), fs->length(), "", options.data(),
                    &Includer, pFunctionName, pTarget, Flags, 0, &pShaderBuf, &pErrorBuf);
            }
        }

        if (SUCCEEDED(_result))
        {
            const bool dx9compatibility = Flags & D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY;
            IWriter* file = FS.w_open(file_name);

            file->w_u32(dx9compatibility);
            file->w_u32(fileCrc);

            u32 bytecodeCrc = crc32(pShaderBuf->GetBufferPointer(), pShaderBuf->GetBufferSize());
            file->w_u32(bytecodeCrc); // Do not write anything below this line, take a look at reading (crc32)

            file->w(pShaderBuf->GetBufferPointer(), pShaderBuf->GetBufferSize());
            FS.w_close(file);
#ifdef DEBUG
            Log("- Compile shader:", file_name);
#endif
            _result = create_shader(pTarget, (DWORD*)pShaderBuf->GetBufferPointer(), pShaderBuf->GetBufferSize(),
                filename, result, o.disasm, dx9compatibility);
        }
        else
        {
            Log("! ", file_name);
            if (pErrorBuf)
                Log("! error: ", (LPCSTR)pErrorBuf->GetBufferPointer());
            else
                Msg("Can't compile shader hr=0x%08x", _result);
        }
    }
#endif // XR_RENDER_DG

    return _result;
}
} // namespace xray::render::RENDER_NAMESPACE
