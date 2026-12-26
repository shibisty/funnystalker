#include "stdafx.h"
// mm8 (doc/library_plan.md LW3d): мир библиотеки мувимейкера - первая картинка.
//
// Что рисуется: сетки уровней моделей мира (один буфер вершин, один буфер индексов по 32 бита), каждая со своими
// расстановками подряд в буфере матриц. Данные кадра - список вызовов lw::draw_frame (dg_library.cpp), буферы -
// dg_library_gpu.cpp. Шейдеры lw_static.vs / .ps (каталог шейдеров рендера) пишут G-буфер, как статика уровня;
// текстур пока нет - цвет по виду материала. Вызов на команду: место ячейки и первая матрица - константой lw_rec.
// Следующий шаг (doc/library_plan.md) - один multi-draw на проход и текстуры.
#include "Engine/Render/xrRender/Blender.h"
#include "Engine/Render/xrRender/dg/dg_daylight.h"
#include "Engine/Render/xrRender/dg/dg_library.h"
#include "Engine/Render/xrRender/dg/dg_library_gpu.h"
#include "Engine/Render/xrRender/dg/dg_library_rt.h" // mm19: сцена для лучей, проверочный вид
#include "Engine/Render/xrRender/lw_draw.h"
#include "Core/xrCore/common/ExrFile.hpp"        // mm22
#include "Core/xrCore/common/LibraryArchive.hpp" // mm22: пути в UTF-8

#include <DirectXTex.h> // mm22: PNG
#include <wincodec.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
class CBlender_lw_static : public IBlender
{
public:
    CBlender_lw_static()
    {
        description.CLS = 0;
    }

    virtual LPCSTR getComment()
    {
        return "INTERNAL: library world, static";
    }

    virtual BOOL canBeDetailed()
    {
        return FALSE;
    }

    virtual BOOL canBeLMAPped()
    {
        return FALSE;
    }

    virtual void Compile(CBlender_Compile& C)
    {
        IBlender::Compile(C);
        C.r_Pass("lw_static", "lw_static", false, TRUE, TRUE);
        C.r_dx11Sampler("smp_base"); // mm9: текстуры мира (массив в t7 ставит lw_draw)
        // mm11: метка «геометрия» в трафарете, как у статики уровня (blender_deffer_*, Blender_BmmD_deferred). Без неё
        // точки мира для сведения кадра - небо: свет на них не считается, туман ложится как на даль, а то, что
        // рисуется по небу, ложится поверх мира (голубые плоскости mm9-mm10, серый мир mm11).
        C.r_Stencil(TRUE, D3DCMP_ALWAYS, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
        C.r_StencilRef(0x01);
        C.r_End();
    }
};

// mm13 (LW5б): земля мира - свой шейдер lw_ground (карта цвета, слои земли по весам вершины, рельеф). Массив текстур
// слоёв ставит lw_draw в t9.
class CBlender_lw_ground : public IBlender
{
public:
    CBlender_lw_ground()
    {
        description.CLS = 0;
    }

    virtual LPCSTR getComment()
    {
        return "INTERNAL: library world, ground";
    }

    virtual BOOL canBeDetailed()
    {
        return FALSE;
    }

    virtual BOOL canBeLMAPped()
    {
        return FALSE;
    }

    virtual void Compile(CBlender_Compile& C)
    {
        IBlender::Compile(C);
        C.r_Pass("lw_ground", "lw_ground", false, TRUE, TRUE);
        C.r_dx11Sampler("smp_base");
        C.r_Stencil(TRUE, D3DCMP_ALWAYS, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP); // метка «геометрия», как у lw_static
        C.r_StencilRef(0x01);
        C.r_End();
    }
};

// mm14 (LW3е): мир в карту тени солнца - только глубина (как shadow_direct_base у статики уровня); вырезаемое - по
// альфе своей текстуры (массив в t7).
class CBlender_lw_shadow : public IBlender
{
public:
    CBlender_lw_shadow()
    {
        description.CLS = 0;
    }

    virtual LPCSTR getComment()
    {
        return "INTERNAL: library world, sun shadow";
    }

    virtual BOOL canBeDetailed()
    {
        return FALSE;
    }

    virtual BOOL canBeLMAPped()
    {
        return FALSE;
    }

    virtual void Compile(CBlender_Compile& C)
    {
        IBlender::Compile(C);
        C.r_Pass("lw_shadow", "lw_shadow", false, TRUE, TRUE, FALSE);
        C.r_dx11Sampler("smp_base");
        C.r_End();
    }
};

// mm20 (LW12c): свет солнца на весь экран с тенью, посчитанной лучами, - вместо каскадов. Цели, трафарет и накопление - как
// у прохода дальнего каскада (blender_light_direct.cpp, SE_SUN_FAR), вершины - квад.
constexpr pcstr kLwSunTexture = "$user$lw_sun";

class CBlender_lw_sun : public IBlender
{
public:
    CBlender_lw_sun()
    {
        description.CLS = 0;
    }

    virtual LPCSTR getComment()
    {
        return "INTERNAL: library world, sun light with a ray traced shadow";
    }

    virtual BOOL canBeDetailed()
    {
        return FALSE;
    }

    virtual BOOL canBeLMAPped()
    {
        return FALSE;
    }

    virtual void Compile(CBlender_Compile& C)
    {
        IBlender::Compile(C);
        C.r_Pass("stub_notransform_2uv", "lw_sun", false, TRUE, FALSE, FALSE, D3DBLEND_ONE, D3DBLEND_ZERO);
        C.r_CullMode(D3DCULL_NONE);
        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_normal", r2_RT_N);
        C.r_dx11Texture("s_material", r2_material);
        C.r_dx11Texture("s_accumulator", r2_RT_accum);
        C.r_dx11Texture("s_lmap", r2_sunmask);
        C.r_dx11Texture("s_lw_sun", kLwSunTexture);
        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_linear");
        C.r_End();
    }
};

// xrCore/common/LibraryWorld.hpp: MeshVertex - место, нормаль байтами со знаком (/ 127), uv
VertexElement lw_decl[] = {
    { 0,  0,  D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
    { 0, 12, D3DDECLTYPE_UBYTE4N, D3DDECLMETHOD_DEFAULT,   D3DDECLUSAGE_NORMAL, 0 },
    { 0, 16,  D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
    D3DDECL_END()
};

constexpr u32 kLwTexSlot = 7; // регистр lw_tex в lw_static.ps и lw_ground.ps
constexpr u32 kLwDetSlot = 9; // регистр lw_det в lw_ground.ps (mm13)
constexpr u32 kLwRelSlot = 10; // mm21: регистр lw_rel в lw_static.ps - карты нормалей
constexpr u32 kLwShpSlot = 12; // mm24: регистр lw_shp в lw_static.ps - рельеф самой вещи
constexpr u32 kLwMskSlot = 11; // mm21: и lw_msk - маски (шероховатость, металл или высота, затенение)

ref_shader g_lw_sh;
ref_shader g_lw_gsh;      // mm13: шейдер земли
ref_shader g_lw_ssh;      // mm14: шейдер карты тени
bool g_lw_gtried = false; // пробовали собрать; не вышло - земля рисуется ровным цветом шейдером lw_static
ref_geom g_lw_geom;
ref_geom g_lw_geom_old; // mm14: прежняя геометрия доживает до следующей смены буферов
// mm14: поколение буферов, под которое собрана g_lw_geom (~0u - не собрана или как раз меняется). Читают и потоки
// каскадов тени: не сошлось с dg::lw_gpu_generation() - геометрию не трогать.
std::atomic<unsigned> g_lw_gen{ ~0u };
std::atomic<bool> g_lw_shadow_ready{ false }; // mm14: шейдер карты тени собран (читают потоки каскадов)
u32 g_lw_frame = u32(-1);
u32 g_lw_step = u32(-1); // mm14: кадр, в котором lw_frame_step уже отработал
bool g_lw_off = false;   // шейдеров нет или не собрались - не пробовать каждый кадр
ref_shader g_lw_sun_sh;     // mm20: свет солнца с тенью лучами
ref_rt g_lw_sun_rt;         // доля солнца, дошедшая до точки кадра
bool g_lw_sun_off = false;  // шейдера нет или не собрался - тень остаётся от карт
u32 g_lw_sun_frame = u32(-1); // кадр, чья тень посчитана
// mm22: кадр лучами
ref_rt g_lw_path_sky;    // небо, с которым кадр копится
bool g_lw_path_on = false;     // накопление начато
bool g_lw_path_ready = false;  // о готовом кадре уже сказано
unsigned g_lw_path_failed = 0; // начать не вышло столько раз подряд
struct LwPathKey // от чего зависит накопленное: сменилось - всё заново
{
    float cam[14]{};
    u32 width{}, height{}, scale{}, scene{};
    int bounces{};
    float sun{}, sky{}, lamps{}, limit{}, spot{};
    bool sharp{};
} g_lw_path_key;

// mm14: геометрия под нынешние буферы мира. Только главный поток. Буферы меняет только шаг мира (lw::frame), так что
// настоящая смена бывает сразу после него (lw_frame_step), когда задачи каскадов солнца этого кадра ещё не запущены;
// вызов из lw_draw - на случай кадра без такого шага - обычно ничего не делает.
void lw_geom_sync()
{
    rhi::Buffer* vb = dg::lw_gpu_vertices();
    rhi::Buffer* ib = dg::lw_gpu_indices();
    if (!vb || !ib)
        return;
    const unsigned gen = dg::lw_gpu_generation();
    if (gen == g_lw_gen.load(std::memory_order_relaxed) && g_lw_geom._get())
        return;
    g_lw_gen.store(~0u, std::memory_order_release);
    g_lw_geom_old = g_lw_geom;
    g_lw_geom.destroy();
    g_lw_geom.create(lw_decl, vb, ib);
    if (g_lw_geom._get())
        g_lw_gen.store(gen, std::memory_order_release);
}

lw::DrawFrame g_lw_list;

// mm21: числа материала - константы lw_m0..lw_m5 (lw::MaterialRow); шейдер берёт из них, что ему нужно.
void lw_set_material(CBackend& cmd_list, const lw::DrawFrame& list, u32 material)
{
    static const shared_str names[6] = { "lw_m0", "lw_m1", "lw_m2", "lw_m3", "lw_m4", "lw_m5" };
    static const lw::MaterialRow none;
    const lw::MaterialRow& row = list.materials && material < list.materials->size() ? (*list.materials)[material] : none;
    for (int k = 0; k < 6; ++k)
        cmd_list.set_c(names[k], Fvector4{ row.v[k * 4], row.v[k * 4 + 1], row.v[k * 4 + 2], row.v[k * 4 + 3] });
}

bool lw_gpu_resize_cb(int pool, std::uint32_t units)
{
    return dg::lw_gpu_resize(pool, units);
}

void lw_gpu_write_cb(int pool, std::uint32_t at, const void* data, std::uint32_t count)
{
    dg::lw_gpu_write(pool, at, data, count);
}

bool lw_gpu_tex_array_cb(int array, int format, std::uint32_t width, std::uint32_t height, std::uint32_t mips, std::uint32_t layers)
{
    return dg::lw_gpu_tex_array(array, format, width, height, mips, layers);
}

void lw_gpu_tex_write_cb(int array, std::uint32_t layer, std::uint32_t mip, std::uint32_t width, std::uint32_t height, const void* data, std::uint32_t bytes)
{
    dg::lw_gpu_tex_write(array, layer, mip, width, height, data, bytes);
}

void lw_gpu_tex_drop_cb(int array) // mm24
{
    dg::lw_gpu_tex_drop(array);
}

std::uint64_t lw_gpu_memory_cb()
{
    return dg::lw_gpu_memory();
}

void lw_gpu_flush_cb()
{
    dg::lw_gpu_flush();
}

void lw_gpu_release_cb()
{
    dg::lw_gpu_release();
}

// mm16: трассировка лучей - возможности устройства и структуры ускорения сеток
unsigned lw_gpu_rt_caps_cb(std::uint32_t* limits)
{
    unsigned l[3] = { 0, 0, 0 };
    const unsigned caps = dg::lw_gpu_rt_caps(l);
    for (int k = 0; limits && k < 3; ++k)
        limits[k] = l[k];
    return caps;
}

int lw_gpu_blas_build_cb(std::uint64_t id, std::uint32_t v0, std::uint32_t nv, const std::uint32_t* parts, std::uint32_t count, std::uint64_t* bytes)
{
    static_assert(sizeof(std::uint32_t) == sizeof(unsigned), "the world's part triples are passed as they are");
    unsigned long long size[2] = { 0, 0 };
    const int done = dg::lw_gpu_blas_build(id, v0, nv, reinterpret_cast<const unsigned*>(parts), count, size);
    bytes[0] = size[0];
    bytes[1] = size[1];
    return done;
}

void lw_gpu_blas_drop_cb(std::uint64_t id)
{
    dg::lw_gpu_blas_drop(id);
}

// mm19: общая сцена мира для лучей
bool lw_gpu_scene_build_cb(const lw::RtScene& scene, std::uint64_t* bytes)
{
    unsigned long long size = 0;
    const bool done = dg::lw_rt_scene_build(scene, &size);
    *bytes = size;
    return done;
}

void lw_gpu_scene_drop_cb()
{
    dg::lw_rt_scene_drop();
}
} // namespace

void lw_draw_connect()
{
    lw::Gpu gpu;
    gpu.resize = lw_gpu_resize_cb;
    gpu.write = lw_gpu_write_cb;
    gpu.tex_array = lw_gpu_tex_array_cb;
    gpu.tex_write = lw_gpu_tex_write_cb;
    gpu.tex_drop = lw_gpu_tex_drop_cb; // mm24
    gpu.memory = lw_gpu_memory_cb;
    gpu.flush = lw_gpu_flush_cb;
    gpu.release = lw_gpu_release_cb;
    gpu.rt_caps = lw_gpu_rt_caps_cb; // mm16
    gpu.blas_build = lw_gpu_blas_build_cb;
    gpu.blas_drop = lw_gpu_blas_drop_cb;
    gpu.scene_build = lw_gpu_scene_build_cb; // mm19
    gpu.scene_drop = lw_gpu_scene_drop_cb;
    lw::set_gpu(gpu);
}

void lw_draw_release()
{
    g_lw_shadow_ready.store(false, std::memory_order_release);
    g_lw_gen.store(~0u, std::memory_order_release);
    g_lw_geom.destroy();
    g_lw_geom_old.destroy();
    g_lw_sh.destroy();
    g_lw_gsh.destroy();
    g_lw_ssh.destroy();
    g_lw_sun_sh.destroy(); // mm20
    g_lw_sun_rt.destroy();
    g_lw_path_sky.destroy(); // mm22
    g_lw_path_on = false;
    g_lw_sun_off = false;
    g_lw_sun_frame = u32(-1);
    g_lw_gtried = false;
    g_lw_step = u32(-1);
    g_lw_off = false;
}

// mm15: раз в 300 кадров, пока мир рисуется, - строки о погоде кадра: чем ключ погоды и настройки неба гасят или
// поднимают свет. Нужны сводке стенда, чтобы картинку пасмурного дня разбирать по числам, а не на глаз. После смены
// настроек света облаков (dg_clouds_*) - ещё раз через два кадра: свет дня кадра считает сборка, уже после этого места.
static void lw_env_note(u32 frame)
{
    static float s_tuned[4] = { -1.f, -1.f, -1.f, -1.f };
    static u32 s_due = 0;
    const float tuned[4] = { ps_dg_clouds_floor, ps_dg_clouds_tone, ps_dg_clouds_day, ps_dg_clouds_under };
    if (std::memcmp(s_tuned, tuned, sizeof(tuned)) != 0)
    {
        std::memcpy(s_tuned, tuned, sizeof(tuned));
        s_due = frame + 2;
    }
    if (!(lw::level_hidden() || lw::shadow_wanted()) || (frame % 300 != 150 && frame != s_due))
        return;
    const auto& e = RHost().Environment().Descriptor();
    const float sun_lum = 0.3f * e.sun_color.x + 0.59f * e.sun_color.y + 0.11f * e.sun_color.z;
    const int minutes = int(std::fmod(e.world_seconds, 86400.0) / 60.0);
    Msg("* [LW] env: %02d:%02d, sun height %.2f, sun colour %.3f %.3f %.3f (lum %.3f), sky colour %.3f %.3f %.3f, hemi %.3f %.3f %.3f, "
        "ambient %.3f %.3f %.3f, rain %.2f, fog %.2f",
        minutes / 60, minutes % 60, -e.sun_dir.y, e.sun_color.x, e.sun_color.y, e.sun_color.z, sun_lum, e.sky_color.x, e.sky_color.y, e.sky_color.z,
        e.hemi_color.x, e.hemi_color.y, e.hemi_color.z, e.ambient.x, e.ambient.y, e.ambient.z, e.rain_density, e.fog_density);
    Msg("* [LW] env: clouds cover %.2f, type %.2f, alto %.2f, nimbo %.2f, storm %.2f; dg_sky_mix %.2f, dg_sky_scale %.2f, dg_sky_tone %.2f, "
        "dg_clouds_floor %.2f, dg_clouds_tone %.2f",
        e.dg_clouds[EnvDescriptorData::dgc_cover], e.dg_clouds[EnvDescriptorData::dgc_type], e.dg_clouds[EnvDescriptorData::dgc_alto],
        e.dg_clouds[EnvDescriptorData::dgc_nimbo], e.dg_clouds[EnvDescriptorData::dgc_storm], ps_dg_sky_mix, ps_dg_sky_scale, ps_dg_sky_tone,
        ps_dg_clouds_floor, ps_dg_clouds_tone);
    // свет дня под облачностью (dg/dg_daylight.h) - что посчитала сборка прошлого кадра
    const daylight::Light& d = daylight::last();
    Msg("* [LW] env: daylight - overcast %.2f, sun of a clear day %.3f, sun for the clouds %.3f, for the air under them %.3f; sky brightness x%.2f, "
        "cloud light x%.2f; dg_clouds_day %.2f, dg_clouds_under %.2f",
        d.over, d.sun_clear, d.sun_cloud, d.sun_air, d.air, d.gain, ps_dg_clouds_day, ps_dg_clouds_under);
}

// mm14: шаг мира в кадре - до задач каскадов солнца. Зовётся из CRender::Calculate перед фазами отсечения: фаза
// rp_cull_sun при r2_mt_render запускает задачи, которые тут же пишут карты тени рабочими потоками (lw_draw_shadow), а
// шаг мира меняет буферы видеокарты - растит, дописывает. Шаг в начале CRender::Render (как было до mm14) шёл уже
// во время этих задач: буфер индексов вырос, прежний был отпущен, а поток каскада поставил его в вызов - падение.
// Вызов lw::frame в CRender::Render остался: в том же кадре он ничего не делает (номер кадра тот же).
void lw_frame_step()
{
    if (!RHost().HasLevel() || RHost().MainMenuCanSkipSceneRendering())
        return; // как в CRender::Render: без уровня и под главным меню сцена не рисуется
    const u32 frame = RHost().Frame().dwFrame;
    if (g_lw_step == frame)
        return;
    g_lw_step = frame;
    const auto& view = RHost().View();
    const auto put = [](float* to, const Fvector& from)
    {
        to[0] = from.x;
        to[1] = from.y;
        to[2] = from.z;
    };
    lw::Camera cam;
    put(cam.pos, view.vCameraPosition);
    put(cam.dir, view.vCameraDirection);
    put(cam.top, view.vCameraTop);
    put(cam.right, view.vCameraRight);
    cam.fov_y = view.fFOV;
    cam.aspect = view.fASPECT;
    cam.height = RHost().Frame().dwHeight;
    cam.frame = frame;
    lw::frame(cam);
    lw_geom_sync();     // буферы могли смениться - геометрию под них сразу, до потоков каскадов
    lw_env_note(frame); // mm15
}

void lw_draw(CBackend& cmd_list)
{
    const u32 frame = RHost().Frame().dwFrame;
    if (g_lw_off || g_lw_frame == frame)
        return;
    if (!lw::draw_frame(frame, g_lw_list))
        return;
    g_lw_frame = frame;
    rhi::Buffer* vb = dg::lw_gpu_vertices();
    rhi::Buffer* ib = dg::lw_gpu_indices();
    rhi::BufferSRV* inst = dg::lw_gpu_instances();
    if (!vb || !ib || !inst)
        return;
    if (!g_lw_sh._get())
    {
        // без файла движок подставил бы заглушку или остановился - проверить самим
        string_path vs, ps;
        xr_sprintf(vs, "%slw_static.vs", RImplementation.getShaderPath());
        xr_sprintf(ps, "%slw_static.ps", RImplementation.getShaderPath());
        if (!FS.exist("$game_shaders$", vs) || !FS.exist("$game_shaders$", ps))
        {
            g_lw_off = true;
            Msg("! [LW] draw: no shader files '%s' and '%s' in $game_shaders$ (they lie in res/gamedata/shaders of the engine; "
                "stand_lw.bat copies them) - the world is not drawn",
                vs, ps);
            return;
        }
        CBlender_lw_static b;
        g_lw_sh.create(&b, "lw_static");
        const bool ok = g_lw_sh._get() && g_lw_sh->E[0]._get();
        Msg("%s [LW] draw: shader lw_static %s", ok ? "*" : "!", ok ? "ready" : "failed - the world is not drawn");
        if (!ok)
        {
            g_lw_off = true;
            return;
        }
    }
    lw_geom_sync(); // обычно уже сделано в lw_frame_step
    if (!g_lw_geom._get() || dg::lw_gpu_generation() != g_lw_gen.load(std::memory_order_relaxed))
        return;
    if (!g_lw_gtried) // mm13: шейдер земли - один раз; без него земля рисуется ровным цветом
    {
        g_lw_gtried = true;
        string_path vs, ps;
        xr_sprintf(vs, "%slw_ground.vs", RImplementation.getShaderPath());
        xr_sprintf(ps, "%slw_ground.ps", RImplementation.getShaderPath());
        if (!FS.exist("$game_shaders$", vs) || !FS.exist("$game_shaders$", ps))
            Msg("! [LW] draw: no shader files '%s' and '%s' in $game_shaders$ - the ground is drawn in a flat colour", vs, ps);
        else
        {
            CBlender_lw_ground b;
            g_lw_gsh.create(&b, "lw_ground");
            const bool ok = g_lw_gsh._get() && g_lw_gsh->E[0]._get();
            Msg("%s [LW] draw: shader lw_ground %s", ok ? "*" : "!", ok ? "ready" : "failed - the ground is drawn in a flat colour");
            if (!ok)
                g_lw_gsh.destroy();
        }
        // mm14: шейдер карты тени - тоже один раз и здесь, в главном проходе (каскады рисуются и рабочими потоками)
        xr_sprintf(vs, "%slw_shadow.vs", RImplementation.getShaderPath());
        xr_sprintf(ps, "%slw_shadow.ps", RImplementation.getShaderPath());
        if (!FS.exist("$game_shaders$", vs) || !FS.exist("$game_shaders$", ps))
            Msg("! [LW] draw: no shader files '%s' and '%s' in $game_shaders$ - the world casts no shadows", vs, ps);
        else
        {
            CBlender_lw_shadow b;
            g_lw_ssh.create(&b, "lw_shadow");
            const bool ok = g_lw_ssh._get() && g_lw_ssh->E[0]._get();
            Msg("%s [LW] draw: shader lw_shadow %s", ok ? "*" : "!", ok ? "ready" : "failed - the world casts no shadows");
            if (!ok)
                g_lw_ssh.destroy();
            g_lw_shadow_ready.store(ok, std::memory_order_release);
        }
    }
    const bool ground_ok = g_lw_gsh._get() && g_lw_gsh->E[0]._get();
    static const shared_str s_lw_rec("lw_rec"), s_lw_mat("lw_mat"), s_lw_map("lw_map"), s_lw_own("lw_own");
    static const shared_str s_lw_gnd0("lw_gnd0"), s_lw_gnd1("lw_gnd1"), s_lw_gnd2("lw_gnd2"), s_lw_gnd3("lw_gnd3"), s_lw_gnd4("lw_gnd4"), s_lw_gnd5("lw_gnd5");
    cmd_list.set_xform_world(Fidentity);
    // матрицы расстановок - вершинному шейдеру в t8 (как буферы травы у RenderIndirectDG)
    rhi::BufferSRV* srv[1] = { inst };
    dg::pso_index32(true); // индексы мира - 32 бита
    static const u32 cull_of[3] = { CULL_CCW, CULL_CW, CULL_NONE };
    const u32 one_sided = cull_of[g_lw_list.cull >= 0 && g_lw_list.cull < 3 ? g_lw_list.cull : 0];
    u32 cull = u32(-1), draws = 0;
    u64 triangles = 0;
    // mm9: массив текстур прохода - пиксельному шейдеру в t7 (Texture2DArray lw_tex); вызовы идут проходами по
    // массивам, так что смен немного. Нет массива - заглушка и цвет по виду материала (слой < 0).
    int array = -2, detail = -2, element = -1; // element: 0 - lw_static, 1 - lw_ground (mm13)
    bool textured = false, layered = false;
    int relief = -2, mask = -2; // mm21: массивы карт материала и строка его чисел
    int shape = -2; // mm24
    bool relieved = false, masked = false, shaped = false;
    u32 material = u32(-1);
    for (const lw::DrawItem& it : g_lw_list.items)
    {
        const int want_element = (it.ground && ground_ok) ? 1 : 0;
        if (want_element != element)
        {
            // смена шейдера: состояние прохода ставится заново - матрицы, грани и текстуры тоже
            cmd_list.set_Element(want_element ? g_lw_gsh->E[0] : g_lw_sh->E[0]);
            cmd_list.set_Geometry(g_lw_geom);
            bind_note_bsrv(cmd_list.context_id, bs_vs, 8, 1, srv);
            element = want_element;
            cull = u32(-1);
            array = detail = relief = mask = shape = -2;
            material = u32(-1);
        }
        const u32 want = it.two_sided ? CULL_NONE : one_sided;
        if (want != cull)
        {
            cmd_list.set_CullMode(want);
            cull = want;
        }
        // земля без своего шейдера: в её вершинах нет места на текстуре - рисуется ровным цветом
        const int want_array = (it.ground && !ground_ok) ? -1 : it.array;
        if (want_array != array)
        {
            array = want_array;
            cmd_list.SRVSManager.SetPSResource(kLwTexSlot, dg::lw_gpu_texture(array, textured));
        }
        cmd_list.set_c(s_lw_rec, Fvector4{ it.offset[0], it.offset[1], it.offset[2], float(it.base_instance) });
        cmd_list.set_c(s_lw_mat, Fvector4{ it.tint, textured ? it.layer : -1.f, it.alpha, it.lod });
        if (element == 1)
        {
            if (it.gdetail_array != detail)
            {
                detail = it.gdetail_array;
                cmd_list.SRVSManager.SetPSResource(kLwDetSlot, dg::lw_gpu_texture(detail, layered));
            }
            cmd_list.set_c(s_lw_gnd0, Fvector4{ it.guv[0], it.guv[1], it.guv[2], it.guv[3] });
            cmd_list.set_c(s_lw_gnd1, Fvector4{ it.gdetail[0], it.gdetail[1], it.gdetail[2], layered ? 1.f : 0.f });
            cmd_list.set_c(s_lw_gnd2, Fvector4{ it.glayers[0], it.glayers[1], it.glayers[2], it.glayers[3] });
            cmd_list.set_c(s_lw_gnd3, Fvector4{ g_lw_list.ground_blend, g_lw_list.ground_relief, 0.f, 0.f });
            cmd_list.set_c(s_lw_gnd4, Fvector4{ it.gworld[0], it.gworld[1], 0.f, 0.f });
            cmd_list.set_c(s_lw_gnd5, Fvector4{ it.gnormals[0], it.gnormals[1], it.gnormals[2], it.gnormals[3] }); // mm18
        }
        else // mm21: карты и числа материала
        {
            if (it.normal_array != relief)
            {
                relief = it.normal_array;
                cmd_list.SRVSManager.SetPSResource(kLwRelSlot, dg::lw_gpu_texture(relief, relieved));
            }
            if (it.mask_array != mask)
            {
                mask = it.mask_array;
                cmd_list.SRVSManager.SetPSResource(kLwMskSlot, dg::lw_gpu_texture(mask, masked));
            }
            if (it.material != material)
            {
                material = it.material;
                lw_set_material(cmd_list, g_lw_list, material);
            }
            if (it.detail_array != detail) // mm24: плитка основы - в том же месте, где у земли её слои
            {
                detail = it.detail_array;
                cmd_list.SRVSManager.SetPSResource(kLwDetSlot, dg::lw_gpu_texture(detail, layered));
            }
            if (it.shape_array != shape)
            {
                shape = it.shape_array;
                cmd_list.SRVSManager.SetPSResource(kLwShpSlot, dg::lw_gpu_texture(shape, shaped));
            }
            cmd_list.set_c(s_lw_own, Fvector4{ shaped ? it.shape_layer : -1.f, 0.f, 0.f, 0.f });
            cmd_list.set_c(s_lw_map,
                Fvector4{ relieved ? it.normal_layer : -1.f, masked ? it.mask_layer : -1.f, it.two_sided ? 1.f : 0.f, layered ? it.detail_layer : -1.f });
        }
        cmd_list.RenderInstanced(D3DPT_TRIANGLELIST, u32(it.base_vertex), 0, 0, it.first, it.count / 3, it.instances);
        ++draws;
        triangles += u64(it.count / 3) * it.instances;
    }
    dg::pso_index32(false);
    rhi::BufferSRV* none[1] = { nullptr };
    bind_note_bsrv(cmd_list.context_id, bs_vs, 8, 1, none);
    cmd_list.SRVSManager.SetPSResource(kLwTexSlot, nullptr);
    cmd_list.SRVSManager.SetPSResource(kLwDetSlot, nullptr);
    cmd_list.SRVSManager.SetPSResource(kLwRelSlot, nullptr);
    cmd_list.SRVSManager.SetPSResource(kLwShpSlot, nullptr);
    cmd_list.SRVSManager.SetPSResource(kLwMskSlot, nullptr);
    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_xform_world(Fidentity);
    lw::draw_done(frame, draws, triangles);
}

// Камера кадра для лучей: строки обратной матрицы вида и нужные числа проекции.
template <class Inputs>
static void lw_ray_camera(Inputs& in)
{
    const auto& view = RHost().View();
    const Fmatrix& iv = view.mInvView;
    const Fmatrix& pr = view.mProject;
    const float rows[4][3] = { { iv._11, iv._12, iv._13 }, { iv._21, iv._22, iv._23 }, { iv._31, iv._32, iv._33 }, { iv._41, iv._42, iv._43 } };
    std::memcpy(in.right, rows[0], sizeof(in.right));
    std::memcpy(in.up, rows[1], sizeof(in.up));
    std::memcpy(in.fwd, rows[2], sizeof(in.fwd));
    std::memcpy(in.cam, rows[3], sizeof(in.cam));
    in.proj[0] = pr._11;
    in.proj[1] = pr._22;
    in.proj[2] = pr._31;
    in.proj[3] = pr._32;
}

// mm19: проверочный вид лучами вместо кадра (lw_rt_view) - см. lw_draw.h
bool lw_draw_rays(const LwRayTargets& targets)
{
    dg::LwRtViewInputs in;
    in.mode = lw::rt_view();
    if (in.mode <= 0)
        return false;
    in.color = targets.color;
    in.position = targets.position;
    in.normal = targets.normal;
    in.output = targets.output;
    in.gbuffer_opt = RImplementation.o.gbuffer_opt;
    lw_ray_camera(in);
    const Fmatrix& pr = RHost().View().mProject;
    // плоскости отсечения - из проекции: луч видит то же, что растеризатор между ними
    if (pr._33 > 1.f && pr._43 < 0.f)
    {
        in.tmin = -pr._43 / pr._33;
        in.tmax = pr._43 / (1.f - pr._33);
    }
    in.anisotropy = ps_r__tf_Anisotropic;
    in.mip_bias = ps_r__tf_Mipbias + dg_mip_bias_extra + (dg_mip_bias_dlss ? ps_dg_dlss_mip : 0.f); // как у SSManager кадра
    // шейдеры G-буфера сдвигают точку вдоль нормали (def_virtualh * 0.5), но при dg_gbuffer_depth 1 глубину пишет проход
    // rp_gbuffer_depth из буфера глубины - без сдвига
    in.rough[0] = ps_dg_pbr_rough0; // mm21
    in.rough[1] = ps_dg_pbr_rough1;
    in.normal_shift = RImplementation.o.dg_gbuffer && ps_dg_gbuffer_depth ? 0.f : 0.025f;
    in.frame = RHost().Frame().dwFrame;
    return dg::lw_rt_view(in);
}

// mm20: тень от солнца лучами - см. lw_draw.h
void lw_sun_rays(const LwSunTargets& targets, const Fvector3& sun_dir)
{
    const lw::RtSun want = lw::rt_sun();
    if (want.rays <= 0 || g_lw_off || g_lw_sun_off || RImplementation.o.msaa || RImplementation.o.oldshadowcascades || !targets.position)
        return;
    if (!g_lw_sun_rt._get() || g_lw_sun_rt->dwWidth != targets.width || g_lw_sun_rt->dwHeight != targets.height)
    {
        g_lw_sun_rt.destroy();
        g_lw_sun_rt.create(kLwSunTexture, targets.width, targets.height, D3DFMT_R16F, 1, 1, { CRT::CreateUAV });
    }
    if (!g_lw_sun_sh._get())
    {
        string_path ps;
        xr_sprintf(ps, "%slw_sun.ps", RImplementation.getShaderPath());
        bool ok = false;
        if (g_lw_sun_rt->pSurface && FS.exist("$game_shaders$", ps))
        {
            CBlender_lw_sun b;
            g_lw_sun_sh.create(&b, "lw_sun");
            ok = g_lw_sun_sh._get() && g_lw_sun_sh->E[0]._get();
        }
        Msg("%s [LW] draw: shader lw_sun %s", ok ? "*" : "!", ok ? "ready" : "failed or has no file - the sun's shadow stays from the shadow maps");
        if (!ok)
        {
            g_lw_sun_off = true;
            return;
        }
    }
    dg::LwRtSunInputs in;
    in.position = targets.position;
    in.normal = targets.normal;
    in.output = g_lw_sun_rt->pSurface;
    in.gbuffer_opt = RImplementation.o.gbuffer_opt;
    lw_ray_camera(in);
    Fvector3 to_sun;
    to_sun.invert(sun_dir).normalize_safe();
    in.to_sun[0] = to_sun.x;
    in.to_sun[1] = to_sun.y;
    in.to_sun[2] = to_sun.z;
    in.rays = want.rays;
    in.spread = 0.004625f * want.size; // tg половины 0,53 градуса
    in.all = want.all;
    in.anisotropy = ps_r__tf_Anisotropic;
    in.mip_bias = ps_r__tf_Mipbias + dg_mip_bias_extra + (dg_mip_bias_dlss ? ps_dg_dlss_mip : 0.f);
    in.frame = RHost().Frame().dwFrame;
    if (dg::lw_rt_sun(in))
        g_lw_sun_frame = in.frame;
}

bool lw_sun_ready()
{
    return g_lw_sun_frame == RHost().Frame().dwFrame;
}

ShaderElement* lw_sun_element()
{
    return g_lw_sun_sh->E[0]._get();
}

// ---- mm22: кадр лучами с накоплением - см. lw_draw.h
bool lw_path_step(u32 width, u32 height)
{
    const lw::RtPath want = lw::rt_path();
    if (!want.on || g_lw_off || !dg::lw_rt_scene())
    {
        if (g_lw_path_on)
        {
            g_lw_path_on = false;
            dg::lw_rt_path_drop();
            g_lw_path_sky.destroy();
        }
        g_lw_path_failed = 0;
        return false;
    }
    if (g_lw_path_failed >= 3)
        return false;
    LwPathKey key;
    dg::LwRtPathInputs camera;
    lw_ray_camera(camera);
    std::memcpy(key.cam + 0, camera.cam, sizeof(camera.cam));
    std::memcpy(key.cam + 3, camera.right, sizeof(camera.right));
    std::memcpy(key.cam + 6, camera.up, sizeof(camera.up));
    std::memcpy(key.cam + 9, camera.fwd, sizeof(camera.fwd));
    key.cam[12] = camera.proj[0];
    key.cam[13] = camera.proj[1];
    key.width = width;
    key.height = height;
    key.scale = want.scale;
    key.scene = dg::lw_rt_scene_version();
    key.bounces = want.bounces;
    key.sun = want.sun;
    key.sky = want.sky;
    key.lamps = want.lamps;
    key.limit = want.limit;
    key.sharp = want.sharp;
    key.spot = want.spot;
    const LwPathKey& was = g_lw_path_key;
    bool same = g_lw_path_on && key.width == was.width && key.height == was.height && key.scale == was.scale && key.scene == was.scene &&
        key.bounces == was.bounces && key.sky == was.sky && key.lamps == was.lamps && key.limit == was.limit && key.sharp == was.sharp &&
        key.spot == was.spot && key.sun == was.sun;
    for (int k = 0; k < 14 && same; ++k)
        same = std::fabs(key.cam[k] - was.cam[k]) <= (k < 3 ? 1e-3f : 1e-5f);
    if (same)
        return false;
    g_lw_path_key = key;
    if (!g_lw_path_sky._get() || g_lw_path_sky->dwWidth != width || g_lw_path_sky->dwHeight != height)
    {
        g_lw_path_sky.destroy();
        g_lw_path_sky.create("$user$lw_path_sky", width, height, D3DFMT_A16B16G16R16F, 1);
    }
    return true;
}

const ref_rt& lw_path_sky_target()
{
    return g_lw_path_sky;
}

void lw_path_begin(const LwPathWorld& world)
{
    const LwPathKey& key = g_lw_path_key;
    const auto& env = RHost().Environment().Descriptor();
    dg::LwRtPathInputs in;
    in.width = key.width * key.scale;
    in.height = key.height * key.scale;
    in.scale = key.scale;
    in.sky = g_lw_path_sky->pSurface;
    in.exposure = world.exposure;
    in.env = world.env;
    in.clouds = world.clouds;
    in.cloud_at[0] = world.cloud_at[0];
    in.cloud_at[1] = world.cloud_at[1];
    in.cloud_size = world.cloud_size;
    lw_ray_camera(in);
    const Fmatrix& pr = RHost().View().mProject;
    if (pr._33 > 1.f && pr._43 < 0.f)
        in.tmin = -pr._43 / pr._33;
    const light* sun = (light*)RImplementation.Lights.sun._get(); // тот же, что у накопления света (accum_direct_cascade)
    Fvector3 to_sun;
    to_sun.invert(sun ? sun->direction : Fvector3(env.sun_dir)).normalize_safe();
    in.to_sun[0] = to_sun.x;
    in.to_sun[1] = to_sun.y;
    in.to_sun[2] = to_sun.z;
    if (sun) // у подземных уровней солнца нет
    {
        in.sun[0] = sun->color.r;
        in.sun[1] = sun->color.g;
        in.sun[2] = sun->color.b;
    }
    in.spread = 0.004625f * lw::rt_sun().size;
    in.dome[0] = env.sky_color.x * 0.66f; // sky2.vs, sky2.ps: цвет неба погоды x 2 x 0,33
    in.dome[1] = env.sky_color.y * 0.66f;
    in.dome[2] = env.sky_color.z * 0.66f;
    in.sun_power = key.sun;
    in.sky_power = key.sky;
    in.lamp_power = key.lamps;
    in.limit = key.limit;
    in.bounces = key.bounces;
    in.sharp = key.sharp;
    in.spot = key.spot;
    lw_path_numbers(in.fog, in.fog2, in.tint, in.grade);
    const float r = 1.f / std::max(env.fog_far - env.fog_near, 1e-3f); // cl_fog_params
    in.fog_far[0] = r;
    in.fog_far[1] = -env.fog_near * r;
    in.haze[0] = env.fog_color.x;
    in.haze[1] = env.fog_color.y;
    in.haze[2] = env.fog_color.z;
    in.haze[3] = g_dg_sky_ready ? g_dg_sky[3] : 0.f;
    in.tone[0] = float(ps_dg_tonemap);
    in.tone[1] = ps_dg_tonemap_exposure;
    in.anisotropy = ps_r__tf_Anisotropic;
    const bool first = !g_lw_path_on;
    g_lw_path_on = dg::lw_rt_path_begin(in);
    g_lw_path_ready = false;
    g_lw_path_failed = g_lw_path_on ? 0u : g_lw_path_failed + 1u;
    if (!g_lw_path_on)
        Msg("! [LW] path: the frame by rays has not started%s", g_lw_path_failed >= 3 ? " - no more tries (lw_path 0 and 1 to try again)" : "");
    else if (first)
        Msg("* [LW] path: %ux%u, %d bounces, %u lamps; the sun %.3f %.3f %.3f towards (%.3f, %.3f, %.3f), the sky cube x (%.3f, %.3f, %.3f)%s%s", in.width,
            in.height, in.bounces, dg::lw_rt_path_state().lamps, in.sun[0], in.sun[1], in.sun[2], in.to_sun[0], in.to_sun[1], in.to_sun[2], in.dome[0], in.dome[1],
            in.dome[2], in.env ? "" : ", no sky cube", in.clouds && in.cloud_size > 0.f ? ", the clouds' shadow" : "");
}

namespace
{
// Снимок в файл: сначала рядом, под временным именем, - кто ждёт файл, не увидит его недописанным.
bool lw_shot_write(const std::string& name, const dg::LwRtPathImage& image, bool exr, std::string& full, std::size_t& bytes)
{
    namespace fs = std::filesystem;
    fs::path to = library::fs_path(name);
    if (!to.has_parent_path())
    {
        string_path folder;
        FS.update_path(folder, "$screenshots$", "");
        to = fs::path(folder) / to;
    }
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    full = library::fs_utf8(to);
    std::vector<std::uint8_t> file;
    if (exr)
        file = library::exr_file(image.half.data(), image.width, image.height);
    else
    {
        std::vector<std::uint8_t> pixels(std::size_t(image.width) * image.height * 4);
        for (std::size_t k = 0; k < pixels.size(); ++k)
            pixels[k] = k % 4 == 3 ? 255 : static_cast<std::uint8_t>(std::clamp(library::half_number(image.half[k]), 0.f, 1.f) * 255.f + 0.5f);
        DirectX::Image picture{ image.width, image.height, DXGI_FORMAT_R8G8B8A8_UNORM, std::size_t(image.width) * 4, pixels.size(), pixels.data() };
        DirectX::Blob saved;
        if (FAILED(SaveToWICMemory(picture, DirectX::WIC_FLAGS_NONE, GUID_ContainerFormatPng, saved)))
            return false;
        const std::uint8_t* p = static_cast<const std::uint8_t*>(saved.GetBufferPointer());
        file.assign(p, p + saved.GetBufferSize());
    }
    bytes = file.size();
    fs::path part = to;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
        if (!out)
            return false;
    }
    fs::rename(part, to, ec);
    return !ec;
}
} // namespace

bool lw_path_draw(Diligent::ITexture* low, Diligent::ITexture* high, Diligent::ITexture* fog, Diligent::ITexture* exposure)
{
    if (!g_lw_path_on)
        return false;
    const lw::RtPath want = lw::rt_path();
    if (!want.on)
        return false;
    const unsigned done = dg::lw_rt_path_trace(fog, want.ms, want.samples);
    const dg::LwRtPathState st = dg::lw_rt_path_state();
    if (done >= want.samples && !g_lw_path_ready)
    {
        g_lw_path_ready = true;
        Msg("* [LW] path: ready - %u paths a pixel at %ux%u in %.1f s; one path in every pixel takes the video card %.1f ms; lamps %u", done, st.width, st.height,
            st.seconds, st.gpu_ms, st.lamps);
    }
    // снимок: пути накоплены, и экспозиция успела привыкнуть к картинке лучами (она бывает вдвое темнее обычной)
    constexpr double settle = 6.0;
    if (want.shot && done >= want.samples && st.seconds >= settle)
    {
        std::string end = want.file.size() > 4 ? want.file.substr(want.file.size() - 4) : std::string();
        for (char& c : end)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const bool exr = end == ".exr";
        dg::LwRtPathImage image;
        std::string full, text;
        std::size_t bytes = 0;
        if (!exr && end != ".png")
            text = "! [LW] shot: " + want.file + " - the name must end with .png or .exr";
        else if (!dg::lw_rt_path_read(exr, exposure, image) || !lw_shot_write(want.file, image, exr, full, bytes))
            text = "! [LW] shot: " + want.file + " was not written";
        else
        {
            string1024 line;
            xr_sprintf(line, " written - %ux%u, %.1f MB, %u paths a pixel, %.1f s", image.width, image.height, double(bytes) / 1048576.0, done, st.seconds);
            text = "* [LW] shot: " + full + line;
        }
        lw::shot_done(want.shot, text.c_str());
    }
    return dg::lw_rt_path_show(low, high, exposure);
}

bool lw_shadow_wanted()
{
    return lw::shadow_wanted() && g_lw_shadow_ready.load(std::memory_order_acquire);
}

// mm14: мир в карту тени каскада. Зовётся из потока, который пишет каскад (cmd_list - его список команд), обычно
// рабочего, пока главный поток уже рисует кадр. Опора - порядок в кадре: шаг мира и геометрия под буферы сделаны в
// lw_frame_step до запуска задач каскадов, шейдер собран главным проходом одного из прошлых кадров; до конца кадра
// буферы мира не меняются. lw::shadow_frame отдаёт список только для кадра, чей шаг уже прошёл.
void lw_draw_shadow(CBackend& cmd_list, const CFrustum& frustum)
{
    if (g_lw_off || !lw_shadow_wanted())
        return;
    const u32 frame = RHost().Frame().dwFrame;
    float planes[FRUSTUM_MAXPLANES * 4];
    const u32 count = u32(frustum.p_count < FRUSTUM_MAXPLANES ? frustum.p_count : FRUSTUM_MAXPLANES);
    for (u32 k = 0; k < count; ++k)
    {
        planes[k * 4 + 0] = frustum.planes[k].n.x;
        planes[k * 4 + 1] = frustum.planes[k].n.y;
        planes[k * 4 + 2] = frustum.planes[k].n.z;
        planes[k * 4 + 3] = frustum.planes[k].d;
    }
    lw::DrawFrame list;
    if (!lw::shadow_frame(frame, planes, count, list))
        return;
    // после списка, не до него: между проверкой и списком шаг мира мог бы сменить буферы
    rhi::BufferSRV* inst = dg::lw_gpu_instances();
    if (!inst || !g_lw_geom._get() || dg::lw_gpu_generation() != g_lw_gen.load(std::memory_order_acquire))
        return;
    static const shared_str s_lw_rec("lw_rec"), s_lw_mat("lw_mat");
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_Element(g_lw_ssh->E[0]);
    cmd_list.set_Geometry(g_lw_geom);
    rhi::BufferSRV* srv[1] = { inst };
    bind_note_bsrv(cmd_list.context_id, bs_vs, 8, 1, srv);
    dg::pso_index32(true);
    static const u32 cull_of[3] = { CULL_CCW, CULL_CW, CULL_NONE };
    const u32 one_sided = cull_of[list.cull >= 0 && list.cull < 3 ? list.cull : 0];
    u32 cull = u32(-1), draws = 0;
    u64 triangles = 0;
    int array = -2;
    bool textured = false;
    u32 material = u32(-1); // mm21: повтор картинки - у вырезаемого от него зависит, где дыры
    for (const lw::DrawItem& it : list.items)
    {
        const u32 want = it.two_sided ? CULL_NONE : one_sided;
        if (want != cull)
        {
            cmd_list.set_CullMode(want);
            cull = want;
        }
        // текстура нужна только вырезаемому; у земли в вершинах нет места на текстуре
        const int want_array = (it.alpha > 0.f && !it.ground) ? it.array : -1;
        if (want_array != array)
        {
            array = want_array;
            cmd_list.SRVSManager.SetPSResource(kLwTexSlot, dg::lw_gpu_texture(array, textured));
        }
        cmd_list.set_c(s_lw_rec, Fvector4{ it.offset[0], it.offset[1], it.offset[2], float(it.base_instance) });
        cmd_list.set_c(s_lw_mat, Fvector4{ it.tint, textured ? it.layer : -1.f, it.alpha, it.lod });
        if (it.alpha > 0.f && it.material != material)
        {
            material = it.material;
            lw_set_material(cmd_list, list, material);
        }
        cmd_list.RenderInstanced(D3DPT_TRIANGLELIST, u32(it.base_vertex), 0, 0, it.first, it.count / 3, it.instances);
        ++draws;
        triangles += u64(it.count / 3) * it.instances;
    }
    dg::pso_index32(false);
    rhi::BufferSRV* none[1] = { nullptr };
    bind_note_bsrv(cmd_list.context_id, bs_vs, 8, 1, none);
    cmd_list.SRVSManager.SetPSResource(kLwTexSlot, nullptr);
    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_xform_world(Fidentity);
    lw::shadow_done(frame, draws, triangles);
}
} // namespace xray::render::RENDER_NAMESPACE
