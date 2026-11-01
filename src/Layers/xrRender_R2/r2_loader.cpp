#include "stdafx.h"
#include "xrCore/Threading/TaskManager.hpp"

#include "Layers/xrRender/ResourceManager.h"
#include "Layers/xrRender/FBasicVisual.h"
#include "xrCore/FMesh.hpp"
#include "Common/LevelStructure.hpp"
#include "xrCore/stream_reader.h"
#include "Layers/xrRender/FVisual.h"
#include "Layers/xrRender/FProgressive.h" // net901: уровни SWI для GD3/GD4
#include "xrCore/frame_census.h" // net906
#include <tuple>
#include <functional>
#include <bit> // net1095 (VG5)
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include "Layers/xrRenderPC_DG/dg_passes.h" // net891: gd3_*
#include "Layers/xrRenderPC_DG/dg_gi.h" // net1098: GI
#include "Layers/xrRender/TextureDescrManager.h" // net888: dt_scaler_scale
#include "xrCommon/xr_map.h"
#include "Common/B3Format.hpp" // net379, net380: level.b3 (конвейер ресурсов B3)

#if defined(USE_DX11)
#include "Layers/xrRender/FHierrarhyVisual.h"
#include "Layers/xrRender/FTreeVisual.h" // net899 (GD5)
#include "Layers/xrRender/FLOD.h" // net942 (FP4.2)
#include "Layers/xrRenderDX11/3DFluid/dx113DFluidVolume.h"
#endif

namespace xray::render::RENDER_NAMESPACE
{
#ifdef XR_RENDER_DG
void dg_probe_wait(); // net635: r4_rendertarget_phase_combine.cpp
#endif
void CRender::level_Load(IReader* fs)
{
    ZoneScoped;

    R_ASSERT(RHost().HasLevel());
    R_ASSERT(!b_loaded);

    // Begin
    RHost().LoadBegin();
    Resources->DeferredLoad(TRUE);
    IReader* chunk;

    // net1085 (VG2a): файл запечённой статики выбран и есть - шейдеры статики компилируются без тесселяции (до их создания)
    vg_active = false;
#ifdef XR_RENDER_DG
    if (ps_dg_vg > 0 && !GEnv.isDedicatedServer)
    {
        string_path fn;
        char name[32];
        if (ps_dg_vg == 1)
            xr_strcpy(name, "level.vg");
        else
            xr_sprintf(name, "level.vg_e%d", ps_dg_vg);
        vg_active = !!FS.exist(fn, "$level$", name);
        if (!vg_active)
            Msg("~ [VG] dg_vg %d: no %s next to the level - tessellation stays", ps_dg_vg, name);
    }
#endif

    // Shaders
    RHost().LoadTitle("st_loading_shaders");
    {
        ZoneScopedN("Load shaders");
        chunk = fs->open_chunk(fsL_SHADERS);
        R_ASSERT2(chunk, "Level doesn't builded correctly.");
        u32 count = chunk->r_u32();
        Shaders.resize(count);
        for (u32 i = 0; i < count; i++) // skip first shader as "reserved" one
        {
            string512 n_sh, n_tlist;
            LPCSTR n = LPCSTR(chunk->pointer());
            chunk->skip_stringZ();
            if (0 == n[0])
                continue;
            xr_strcpy(n_sh, n);
            pstr delim = strchr(n_sh, '/');
            *delim = 0;
            xr_strcpy(n_tlist, delim + 1);
            Shaders[i] = Resources->Create(n_sh, n_tlist);
        }
        chunk->close();
    }

    // Components
    Wallmarks = xr_new<CWallmarksEngine>();
    Details = xr_new<CDetailManager>();

    if (!GEnv.isDedicatedServer)
    {
        // VB,IB,SWI
        RHost().LoadTitle("st_loading_geometry");
        {
            CStreamReader* geom = FS.rs_open("$level$", "level.geom");
            R_ASSERT2(geom, "level.geom");
            LoadBuffers(geom, false);
            LoadSWIs(geom);
            FS.r_close(geom);
        }

        //...and alternate/fast geometry
        if (CStreamReader* geom = FS.rs_open("$level$", "level.geomX"))
        {
            LoadBuffers(geom, true);
            FS.r_close(geom);
            m_fast_geom_loaded = true;
        }

        // Visuals
        RHost().LoadTitle("st_loading_spatial_db");
        chunk = fs->open_chunk(fsL_VISUALS);
        LoadVisuals(chunk);
        chunk->close();
        LoadProxies(); // net379 (B3.2)
        LoadLods(); // net949 (FP5.2)
        LoadVg(); // net1085 (VG2a)
        LoadHorizon(); // net954 (FP6.2)
#ifdef XR_RENDER_DG
        LogGdBuckets(); // net885 (GD3): сколько корзин дал бы отбор на GPU
        GdMaterialsBuild(); // net888 (GD2.3)
#endif

        // Details
        RHost().LoadTitle("st_loading_details");
        Details->Load();
    }

    // Sectors
    RHost().LoadTitle("st_loading_sectors_portals");
    LoadSectors(fs);

#if defined(USE_DX11)
    // 3D Fluid
    Load3DFluid();
#endif

    // HOM
    HOM.Load();

    // Lights
    RHost().LoadTitle("st_loading_lights");
    LoadLights(fs);

    // End
    RHost().LoadEnd();

    // signal loaded
    b_loaded = TRUE;

    // Опись загруженного - по одной строке на загрузку уровня.
    //
    // Чистый r3 рисует солнце, r3 после свопа - нет, хотя фаза включена и карта
    // теней наполняется. Значит расходится не логика, а данные, а данных при
    // загрузке уровня много и они разного происхождения. Дешевле напечатать
    // размеры один раз и сравнить две строки, чем перебирать подсистемы по
    // одной: первая загрузка и загрузка после свопа обязаны совпасть до числа.
    DiagMsg("~ renderer level loaded: visuals=%u sectors=%u portals=%s swi=%u vb=%u/%u ib=%u/%u "
        "shaders=%u largest_sector=%u details=%s lights=%u/%u sun=%s",
        u32(Visuals.size()), u32(get_imm_context().Sectors.size()), rmPortals ? "set" : "NULL",
        u32(SWIs.size()), u32(nVB.size()), u32(xVB.size()), u32(nIB.size()), u32(xIB.size()),
        u32(Shaders.size()), u32(get_largest_sector()), Details ? "set" : "NULL",
        u32(Lights.static_count()), u32(Lights.hemi_count()), Lights.sun ? "set" : "NULL");
}

void CRender::level_Unload()
{
    ZoneScoped;
#ifdef XR_RENDER_DG
    r_rain.dg_sorted_smap.destroy(); // net617
    gd_mats.clear(); // net888 (GD2.3)
    gd_textures.clear();
    gd_mat_of_pass.clear();
    gd_bpasses.clear(); // net889
    gd3_buckets.clear(); // net891
    gd3_active = false;
    gd4_buckets.clear(); // net896
    gd4_active = false;
    dg::bindless_reset();
#endif

    if (!RHost().HasLevel())
        return;
    if (!b_loaded)
        return;

    // HOM - после его задачи, если она в полёте (см. CDetailManager::Unload).
    if (ProcessHOMTask)
    {
        TaskScheduler->Wait(*ProcessHOMTask);
        ProcessHOMTask = nullptr;
    }
#ifdef XR_RENDER_DG
    dg_probe_wait(); // net635: лучи зондов в фоне - по статике уровня
#endif
    HOM.Unload();

    //*** Details
    Details->Unload();

    //*** Sectors
    // 1.
    xr_delete(rmPortals);
    last_sector_id = IRender_Sector::INVALID_SECTOR_ID;
    RHost().View().vCameraPositionSaved.set(0, 0, 0);

    // 2.
    cleanup_contexts();

    //*** Lights
    // Glows.Unload			();
    Lights.Unload();

    //*** Visuals
    for (dxRender_Visual* visual : Visuals)
    {
        visual->Release();
        xr_delete(visual);
    }
    Visuals.clear();

    //*** SWI
    for (auto& swi : SWIs)
        xr_free(swi.sw);
    SWIs.clear();

    //*** VB/IB
    for (auto& indexBuffer : nVB)
    {
        indexBuffer.Release();
    }
    nVB.clear();

    for (auto& vertexBuffer : xVB)
    {
        vertexBuffer.Release();
    }
    xVB.clear();

    for (auto& indexBuffer : nIB)
    {
        indexBuffer.Release();
    }
    nIB.clear();

    for (auto& vertexBuffer : xIB)
    {
        vertexBuffer.Release();
    }
    xIB.clear();

    for (auto& indexBuffer : pIB) // net379: видимые (их прокси) уже удалены выше
    {
        indexBuffer.Release();
    }
    pIB.clear();
    lod_of.clear(); // net949: геометрии LOD - до буфера
    UnloadVg(); // net1085
    horizon_geom.destroy(); // net954
    if (horizon_vb.IsValid()) // net959: без level.b3 / кольца буферов нет
        horizon_vb.Release();
    if (horizon_ib.IsValid())
        horizon_ib.Release();
    horizon_verts = horizon_tris = 0;
    for (auto& indexBuffer : lodIB)
        indexBuffer.Release();
    lodIB.clear();

    nDC.clear();
    xDC.clear();
    nVBref.clear(); // net883
    xVBref.clear();
    nIBref.clear();
    xIBref.clear();

    m_fast_geom_loaded = false;

    //*** Components
    xr_delete(Details);
    xr_delete(Wallmarks);

    //*** Shaders
    Shaders.clear();
    b_loaded = FALSE;
    if (ps_r__clear_models_on_unload)
    {
        Models->ClearPool(true);
        Visuals.clear();
        Resources->Dump(false);
        //static int unload_counter = 0;
        //Msg("The Level Unloaded.======================== %d", ++unload_counter);
    }
}

namespace
{
// net883 (GD2): страницы геометрии. Ключ -dg_no_geom_pages - как раньше (буфер файла = буфер устройства);
// -dg_geom_page_mb N - предел страницы (по умолчанию 256 МБ; большие миры - несколько страниц на формат)
bool geom_pages_on()
{
#ifdef XR_RENDER_DG
    return !strstr(Core.Params, "-dg_no_geom_pages");
#else
    return false;
#endif
}

size_t geom_page_cap()
{
    size_t mb = 256;
    if (const char* p = strstr(Core.Params, "-dg_geom_page_mb "))
    {
        const int v = atoi(p + 17);
        if (v >= 4)
            mb = size_t(v);
    }
    return mb << 20;
}

struct GeomPageAcc
{
    u32 key; // первый буфер страницы (его формат)
    size_t bytes;
};

// страница для куска bytes формата key (same(k) - формат буфера k совпадает); последняя подходящая
template <typename Same>
u32 geom_page_pick(xr_vector<GeomPageAcc>& pages, u32 key, size_t bytes, bool paged, size_t cap, const Same& same)
{
    if (paged)
    {
        for (u32 p = u32(pages.size()); p-- > 0;)
            if (same(pages[p].key) && pages[p].bytes + bytes <= cap)
                return p;
    }
    pages.push_back({key, 0});
    return u32(pages.size() - 1);
}
} // namespace

void CRender::LoadBuffers(CStreamReader* base_fs, bool alternative)
{
    ZoneScoped;

    R_ASSERT2(base_fs, "Could not load geometry. File not found.");
    Resources->Evict();
    const bool paged = geom_pages_on();
    const size_t cap = geom_page_cap();
    u32 vb_files = 0, ib_files = 0;
    size_t vb_bytes = 0, ib_bytes = 0;

    // Vertex buffers
    {
        ZoneScopedN("Load VBs");
        xr_vector<VertexDeclarator>& decls = alternative ? xDC : nDC;
        xr_vector<VertexStagingBuffer>& vbuffers = alternative ? xVB : nVB;
        xr_vector<GeomPageRef>& refs = alternative ? xVBref : nVBref;
        constexpr size_t buffer_size = (MAXD3DDECLLENGTH + 1) * sizeof(VertexElement);

        // проход 1: форматы и размеры, выбор страниц (net883)
        CStreamReader* fs = base_fs->open_chunk(fsL_VB);
        R_ASSERT2(fs, "Could not load geometry. File 'level.geom?' corrupted.");
        const u32 count = fs->r_u32();
        decls.resize(count);
        refs.resize(count);
        xr_vector<size_t> sizes(count), page_at(count);
        xr_vector<GeomPageAcc> pages;
        for (u32 i = 0; i < count; i++)
        {
            // decl
            VertexElement* dcl = (VertexElement*)xr_alloca(buffer_size);
            fs->r(dcl, buffer_size);
            fs->advance(-(int)buffer_size);

            const u32 dcl_len = GetDeclLength(dcl) + 1;
            decls[i].resize(dcl_len);
            fs->r(decls[i].begin(), dcl_len * sizeof(VertexElement));

            // count, size
            const u32 vCount = fs->r_u32();
            const u32 vSize = GetDeclVertexSize(dcl, 0);
#ifndef MASTER_GOLD
            Msg("* [Loading VB] %d verts, %d Kb", vCount, (vCount * vSize) / 1024);
#endif
            sizes[i] = size_t(vCount) * vSize;
            const auto same = [&](u32 k) {
                return decls[k].size() == decls[i].size() &&
                    0 == std::memcmp(decls[k].begin(), decls[i].begin(), decls[i].size() * sizeof(VertexElement));
            };
            const u32 p = geom_page_pick(pages, i, sizes[i], paged, cap, same);
            page_at[i] = pages[p].bytes;
            refs[i] = {p, u32(pages[p].bytes / vSize)};
            pages[p].bytes += sizes[i];
            fs->advance(int(sizes[i]));
        }
        fs->close();

        // проход 2: страницы и данные
        vbuffers.resize(pages.size());
        xr_vector<u8*> mapped(pages.size());
        for (size_t p = 0; p < pages.size(); ++p)
        {
            vbuffers[p].Create(pages[p].bytes);
            mapped[p] = static_cast<u8*>(vbuffers[p].Map());
        }
        fs = base_fs->open_chunk(fsL_VB);
        R_ASSERT2(fs && fs->r_u32() == count, "Could not load geometry. File 'level.geom?' corrupted.");
        for (u32 i = 0; i < count; i++)
        {
            fs->advance(int(decls[i].size() * sizeof(VertexElement)));
            fs->r_u32(); // vCount
            fs->r(mapped[refs[i].page] + page_at[i], sizes[i]);
            vb_bytes += sizes[i];
        }
        fs->close();
        for (auto& vb : vbuffers)
            vb.Unmap(true); // upload vertex data
        vb_files = count;
    }

    // Index buffers
    {
        ZoneScopedN("Load IBs");
        xr_vector<IndexStagingBuffer>& ibuffers = alternative ? xIB : nIB;
        xr_vector<GeomPageRef>& refs = alternative ? xIBref : nIBref;

        CStreamReader* fs = base_fs->open_chunk(fsL_IB);
        const u32 count = fs->r_u32();
        refs.resize(count);
        xr_vector<size_t> sizes(count), page_at(count);
        xr_vector<GeomPageAcc> pages;
        for (u32 i = 0; i < count; i++)
        {
            const u32 iCount = fs->r_u32();
#ifndef MASTER_GOLD
            Msg("* [Loading IB] %d indices, %d Kb", iCount, (iCount * 2) / 1024);
#endif
            sizes[i] = size_t(iCount) * 2;
            const u32 p = geom_page_pick(pages, i, sizes[i], paged, cap, [](u32) { return true; });
            page_at[i] = pages[p].bytes;
            refs[i] = {p, u32(pages[p].bytes / 2)};
            pages[p].bytes += sizes[i];
            fs->advance(int(sizes[i]));
        }
        fs->close();

        ibuffers.resize(pages.size());
        xr_vector<u8*> mapped(pages.size());
        for (size_t p = 0; p < pages.size(); ++p)
        {
            ibuffers[p].Create(pages[p].bytes);
            mapped[p] = static_cast<u8*>(ibuffers[p].Map());
        }
        fs = base_fs->open_chunk(fsL_IB);
        R_ASSERT2(fs && fs->r_u32() == count, "Could not load geometry. File 'level.geom?' corrupted.");
        for (u32 i = 0; i < count; i++)
        {
            fs->r_u32(); // iCount
            fs->r(mapped[refs[i].page] + page_at[i], sizes[i]);
            ib_bytes += sizes[i];
        }
        fs->close();
        for (auto& ib : ibuffers)
            ib.Unmap(true); // upload index data
        ib_files = count;
    }

    Msg("* [GD] level.geom%s: VB %u -> %u pages (%u MB), IB %u -> %u pages (%u MB)%s", alternative ? "x" : "",
        vb_files, u32((alternative ? xVB : nVB).size()), u32(vb_bytes >> 20), ib_files,
        u32((alternative ? xIB : nIB).size()), u32(ib_bytes >> 20), paged ? "" : " (-dg_no_geom_pages)");
}

#ifdef XR_RENDER_DG
// net885 (GD3, gpu_driven_plan.md): перепись корзин статики уровня. Отбор на GPU рисует каждую корзину (проход +
// геометрия), где может оказаться видимое, - число корзин на весь уровень, а не видимых в кадре. Считаем: проходы
// приоритета 0 (HQ и LQ), программы прохода без текстур (state + шейдеры: число PSO при bindless-материалах),
// пары с геометрией (страницей) и наборы текстур
void CRender::LogGdBuckets()
{
    xr_set<const SPass*> passes;
    xr_set<std::pair<const SPass*, const SGeometry*>> buckets;
    xr_set<std::tuple<const void*, const void*, const void*, const void*, const void*, const void*>> programs;
    xr_set<std::pair<std::tuple<const void*, const void*, const void*, const void*, const void*, const void*>, const SGeometry*>> prog_geom;
    xr_set<const STextureList*> tlists;
    xr_set<const CTexture*> textures;
    struct ProgInfo
    {
        const SPass* pass{};
        xr_set<const SPass*> passes;
        xr_set<const dxRender_Visual*> visuals;
        u64 tris{};
        xr_map<shared_str, xr_set<const void*>> handlers; // net887: обработчики констант по проходам
        u32 with_c{}, with_m{};
    };
    xr_map<std::tuple<const void*, const void*, const void*, const void*, const void*, const void*>, ProgInfo> prog_info;
    u32 visuals = 0, prio_other = 0, multi_pass = 0;
    u64 tris = 0;
    for (dxRender_Visual* v : Visuals)
    {
        if (!v || (v->Type != MT_NORMAL && v->Type != MT_PROGRESSIVE) || !v->shader)
            continue;
        const Fvisual* fv = static_cast<const Fvisual*>(v);
        ++visuals;
        tris += fv->dwPrimitives;
        for (const int id : {SE_R2_NORMAL_HQ, SE_R2_NORMAL_LQ})
        {
            const ShaderElement* e = v->shader->E[id]._get();
            if (!e)
                continue;
            if (e->flags.iPriority / 2 != 0) // как mapNormalPasses[iPriority / 2]
            {
                ++prio_other;
                continue;
            }
            if (e->passes.size() > 1)
                ++multi_pass;
            for (const ref_pass& rp : e->passes)
            {
                const SPass* p = rp._get();
                if (!p)
                    continue;
                passes.insert(p);
                buckets.insert({p, fv->rm_geom._get()});
                const auto prog = std::make_tuple((const void*)p->state._get(), (const void*)p->ps._get(),
                    (const void*)p->vs._get(), (const void*)p->gs._get(), (const void*)p->hs._get(), (const void*)p->ds._get());
                programs.insert(prog);
                prog_geom.insert({prog, fv->rm_geom._get()});
                ProgInfo& pi = prog_info[prog]; // net886: состав программ - для bindless-материалов
                if (!pi.pass)
                    pi.pass = p;
                const bool fresh = pi.passes.insert(p).second;
                pi.visuals.insert(v);
                if (id == SE_R2_NORMAL_HQ)
                    pi.tris += fv->dwPrimitives;
                if (fresh && p->constants._get()) // net887
                    for (const ref_constant& c : p->constants->table)
                        if (c && c->handler)
                            pi.handlers[c->name].insert(c->handler);
                if (fresh && p->C._get() && !p->C->empty())
                    ++pi.with_c;
                if (fresh && p->M._get() && !p->M->empty())
                    ++pi.with_m;
                if (p->T._get())
                {
                    tlists.insert(p->T._get());
                    for (const auto& t : *p->T)
                        textures.insert(t.second._get());
                }
            }
        }
    }
    Msg("* [GD3] static buckets: %u visuals (%llu tris); passes %u (with geometry %u), programs %u (with geometry %u), "
        "texture sets %u, textures %u; priority/2!=0 %u, multi-pass %u",
        visuals, (unsigned long long)tris, u32(passes.size()), u32(buckets.size()), u32(programs.size()),
        u32(prog_geom.size()), u32(tlists.size()), u32(textures.size()), prio_other, multi_pass);
    // net886: программы по убыванию треугольников - шейдеры, проходы, видимые, слоты текстур
    xr_vector<const ProgInfo*> list;
    for (const auto& kv : prog_info)
        list.push_back(&kv.second);
    std::sort(list.begin(), list.end(), [](const ProgInfo* a, const ProgInfo* b) { return a->tris > b->tris; });
    for (const ProgInfo* pi : list)
    {
        const SPass* p = pi->pass;
        string1024 slots{};
        if (p->constants._get())
            for (const ref_constant& c : p->constants->table)
                if (c && (c->type == RC_dx11texture || c->type == RC_sampler))
                {
                    xr_strcat(slots, c->name.c_str());
                    xr_strcat(slots, c->type == RC_sampler ? "(s) " : " ");
                }
        string1024 varying{}; // net887: константы, у которых обработчик разный по проходам - в таблицу материала
        for (const auto& h : pi->handlers)
            if (h.second.size() > 1)
            {
                string64 one;
                xr_sprintf(one, "%s:%u ", h.first.c_str(), u32(h.second.size()));
                xr_strcat(varying, one);
            }
        Msg("*   [GD3] prog vs=%s ps=%s passes=%u visuals=%u tris=%llu tex/smp: %s",
            p->vs._get() ? p->vs->cName.c_str() : "-", p->ps._get() ? p->ps->cName.c_str() : "-",
            u32(pi->passes.size()), u32(pi->visuals.size()), (unsigned long long)pi->tris, slots);
        Msg("*   [GD3]   per-pass constants: %s; C lists %u, M lists %u", varying[0] ? varying : "-", pi->with_c, pi->with_m);
    }
}
#endif

#ifdef XR_RENDER_DG
// net888 (GD2.3, gpu_driven_plan.md §3b): таблица материалов статики для bindless. Материал - проход приоритета 0,
// чьи текстуры - только из 7 слотов материала (lens/glass/террейн/анимированные - старым путём). Текстуры грузятся
// и пересоздаются движком - виды сверяются раз в кадр (GdMaterialsSync), изменился вид - новый слот и таблица заново
namespace
{
const char* const kGdSlots[7] = {"s_base", "s_bump", "s_bumpX", "s_detail", "s_detailBump", "s_detailBumpX", "s_hemi"};
} // namespace

void CRender::GdMaterialsBuild()
{
    gd_mats.clear();
    gd_mat_of_pass.clear();
    gd_textures.clear();
    gd_bpasses.clear(); // net889
    gd3_buckets.clear(); // net891
    gd3_active = false;
    gd4_buckets.clear(); // net896
    gd4_active = false;
    gd5_buckets.clear(); // net899
    gd5_passes.clear();
    gd5_made.clear();
    gd5_active = false;
    gd_mat_frame = u32(-1);
    dg::bindless_reset();
    if (!dg::bindless_supported())
    {
        Msg("~ [GD2.3] bindless not supported - materials off");
        Gd4Build(); // net896: тени - без bindless
        return;
    }
    xr_map<const CTexture*, u32> tex_index;
    u32 skipped_slots = 0, skipped_seq = 0;
    for (dxRender_Visual* v : Visuals)
    {
        if (!v || (v->Type != MT_NORMAL && v->Type != MT_PROGRESSIVE) || !v->shader)
            continue;
        for (const int id : {SE_R2_NORMAL_HQ, SE_R2_NORMAL_LQ})
        {
            const ShaderElement* e = v->shader->E[id]._get();
            if (!e || e->flags.iPriority / 2 != 0)
                continue;
            for (const ref_pass& rp : e->passes)
            {
                const SPass* p = rp._get();
                if (!p || gd_mat_of_pass.count(p) || !p->constants._get())
                    continue;
                GdMat m{};
                for (auto& t : m.tex)
                    t = u32(-1);
                bool ok = true;
                for (const ref_constant& c : p->constants->table)
                {
                    if (!c || c->type != RC_dx11texture)
                        continue;
                    int slot = -1;
                    for (int k = 0; k < 7; ++k)
                        if (!xr_strcmp(c->name.c_str(), kGdSlots[k]))
                            slot = k;
                    if (slot < 0)
                    {
                        ok = false; // текстура вне материала (s_dg_lens, s_dg_glass, террейн)
                        ++skipped_slots;
                        break;
                    }
                    CTexture* tex = nullptr;
                    if (p->T._get())
                        for (const auto& t : *p->T)
                            if (t.first == c->samp.index)
                                tex = t.second._get();
                    if (!tex)
                    {
                        ok = false; // net889: шейдер ждёт текстуру слота, а её нет - старым путём (пустой вид)
                        ++skipped_slots;
                        break;
                    }
                    if (tex->is_sequence())
                    {
                        ok = false; // анимированная
                        ++skipped_seq;
                        break;
                    }
                    auto it = tex_index.find(tex);
                    if (it == tex_index.end())
                    {
                        it = tex_index.emplace(tex, u32(gd_textures.size())).first;
                        gd_textures.push_back({tex, nullptr, u32(-1)});
                    }
                    m.tex[slot] = it->second;
                    if (slot == 0)
                        m.mtl = tex->m_material;
                }
                if (!ok)
                    continue;
                if (const ref_constant dt = p->constants->get("dt_params"))
                    if (dt->handler)
                        dt_scaler_scale(dt->handler, m.dt_scale);
                gd_mat_of_pass.emplace(p, u32(gd_mats.size()));
                gd_mats.push_back(m);
            }
        }
    }
    // net899: текстуры материалов - загрузить сейчас. Без предзагрузки (СДК) текстура грузится при первой установке
    // проходом, а статику GD3 рисуют корзины без её прохода - слоты оставались пустыми (5411 unresolved)
    u32 loaded_now = 0;
    for (GdTex& t : gd_textures)
        if (t.tex && !t.tex->flags.bLoaded)
        {
            t.tex->Load();
            ++loaded_now;
        }
    if (loaded_now)
        Msg("* [GD2.3] textures loaded for the material table: %u", loaded_now);
    Msg("* [GD2.3] materials: %u (textures %u); passes skipped: %u other slots, %u animated", u32(gd_mats.size()),
        u32(gd_textures.size()), skipped_slots, skipped_seq);
    GdBindlessPasses(); // net889
    Gd3Build(); // net891
    Gd4Build(); // net896
    Gd5Build(); // net899
    GdMaterialsSync();
}

// net889 (GD2.3): bindless-проход на программу - те же состояние и шейдеры, собранные с DG_GD_BINDLESS (текстуры
// материала - из таблиц, номер материала - SV_StartInstanceLocation). Обработчики констант - из прохода-образца по
// имени; регистры сэмплеров должны совпасть (состояние прохода ставит сэмплеры по ним) - иначе программа старым путём
void CRender::GdBindlessPasses()
{
    using ProgKey = std::tuple<const void*, const void*, const void*, const void*, const void*, const void*>;
    xr_map<ProgKey, u32> prog_bpass; // u32(-1) - не вышло
    xr_map<const SPass*, u32> pass_of_mat;
    for (const auto& [p, m] : gd_mat_of_pass)
        pass_of_mat[p] = m;
    u32 made = 0, failed = 0;
    const auto raw_name = [](const shared_str& n) {
        pcstr s = n.c_str();
        return strncmp(s, "dg|", 3) ? s : s + 3;
    };
    for (const auto& [p, mi] : pass_of_mat)
    {
        const ProgKey key{p->state._get(), p->ps._get(), p->vs._get(), p->gs._get(), p->hs._get(), p->ds._get()};
        auto it = prog_bpass.find(key);
        if (it == prog_bpass.end())
        {
            u32 idx = u32(-1);
            if (p->ps._get() && p->vs._get() && (!p->gs._get() || !p->gs->sh) && (!p->hs._get() || !p->hs->sh) &&
                (!p->ds._get() || !p->ds->sh) &&
                !strchr(p->ps->cName.c_str(), '(') && !strchr(p->vs->cName.c_str(), '(') &&
                // net890: только шейдеры статики с DG_MAT_VS/DG_MAT_PS (deffer_base_*; не wmark, не deffer_impl)
                !strncmp(raw_name(p->vs->cName), "deffer_base_", 12) && !strncmp(raw_name(p->ps->cName), "deffer_base_", 12))
            {
                string_path vs_name, ps_name;
                xr_sprintf(vs_name, "%s(DG_GD_BINDLESS,)", raw_name(p->vs->cName));
                xr_sprintf(ps_name, "%s(DG_GD_BINDLESS,)", raw_name(p->ps->cName));
                addShaderOption("DG_GD_BINDLESS", "1");
                SPass proto;
                proto.ps = Resources->_CreatePS(ps_name);
                proto.vs = Resources->_CreateVS(vs_name, 0);
                clearAllShaderOptions();
                proto.gs = p->gs;
                proto.hs = p->hs;
                proto.ds = p->ds;
                proto.cs = p->cs;
                proto.state = p->state;
                R_constant_table ctable;
                ctable.merge(&proto.ps->constants);
                ctable.merge(&proto.vs->constants);
                bool ok = proto.ps->sh && proto.vs->sh;
                for (ref_constant& c : ctable.table)
                {
                    const ref_constant o = p->constants->get(c->name);
                    if (!o)
                        continue;
                    c->handler = o->handler;
                    if ((c->type == RC_sampler || c->type == RC_dx11texture) && c->samp.index != o->samp.index)
                        ok = false; // регистр сэмплера/текстуры другой - состояние прохода не подходит
                }
                if (ok)
                {
                    proto.constants = Resources->_CreateConstantTable(ctable);
                    STextureList none;
                    proto.T = Resources->_CreateTextureList(none);
                    idx = u32(gd_bpasses.size());
                    gd_bpasses.emplace_back(Resources->_CreatePass(proto));
                    ++made;
                }
                else
                {
                    ++failed;
                    Msg("~ [GD2.3] bindless pass not made for vs=%s ps=%s (shaders or sampler registers)",
                        p->vs->cName.c_str(), p->ps->cName.c_str());
                }
            }
            else
                ++failed;
            it = prog_bpass.emplace(key, idx).first;
        }
        gd_mats[mi].bpass = it->second;
    }
    u32 covered = 0;
    for (const GdMat& m : gd_mats)
        covered += m.bpass != u32(-1);
    Msg("* [GD2.3] bindless passes: %u programs (%u not made), materials covered %u of %u", made, failed, covered,
        u32(gd_mats.size()));
}

extern float r_dtex_range; // net891: r2.cpp, порог HQ/LQ
extern float r_ssaDISCARD, r_ssaGLOD_start, r_ssaGLOD_end, r_ssaLOD_A; // r__dsgraph_build.cpp - net899 (GD5)
// net891 (GD3 шаг 1, gpu_driven_plan.md): отбор статики на GPU. Экземпляр - видимый normal (не progressive), у
// которого оба элемента (HQ, LQ) - однопроходные, приоритета 0 и с bindless-проходом; корзина - (bindless-проход,
// геометрия). Основной проход такие видимые (и иерархии из одних таких) не обходит - их рисуют корзины (dg_gd 3)
bool CRender::gd3_on() const { return gd3_active && ps_dg_gd >= 3; }

void CRender::Gd3Build()
{
    gd3_buckets.clear();
    gd3_instances = 0;
    gd3_active = false;
    gd3_frame = u32(-1);
    for (dxRender_Visual* v : Visuals)
        if (v)
            v->dg_gd3 = false;
    if (gd_bpasses.empty())
        return;
    xr_map<std::pair<const SPass*, const SGeometry*>, u32> bucket_of;
    xr_vector<dg::Gd3Instance> inst;
    xr_vector<std::pair<u32, u32>> refs; // экземпляр -> корзины HQ/LQ (для заполнения слотов после подсчёта)
    // net901: строки LOD; net949: по 4 u32 - {индексов, первый индекс, корзины окна HQ | LQ << 16, ошибка (float)}
    xr_vector<u32> sw;
    const auto f2u = [](float x) { u32 u; std::memcpy(&u, &x, 4); return u; };
    u32 skipped = 0, progressive = 0, own = 0, special = 0, with_lod = 0, lod_rows = 0, tess = 0; // net1023: tess
    u32 vg_visuals = 0, vg_instances = 0; // net1087 (VG3)
    for (dxRender_Visual* v : Visuals)
    {
        // net901: и progressive - уровень SWI выбирает отбор на GPU (как calcLOD + FProgressive::Render)
        if (!v || (v->Type != MT_NORMAL && v->Type != MT_PROGRESSIVE) || !v->shader)
            continue;
        Fvisual* fv = static_cast<Fvisual*>(v);
        u32 bk[2] = {u32(-1), u32(-1)}, mat[2] = {0, 0};
        SPass* bps[2] = {nullptr, nullptr}; // net949: проходы корзин - и для окон LOD
        bool ok = fv->rm_geom._get() && fv->dwPrimitives;
        bool by_own = false;
        // net908: искажение и свечение (L_special) обход добавляет в свои списки по пути - такую статику не берём
        if (ok && v->shader->E[4]._get() && (v->shader->E[4]->flags.bDistort || v->shader->E[4]->flags.bDgGlass)) // net1062: + стеклоблок
        {
            ++special;
            if (v->shader->E[4]->flags.bDgGlass)
                Msg("* [GD3] glassblock visual excluded (transparent pass)"); // net1064
            ok = false;
        }
        // net1087 (VG3): запись level.vg у видимого - рисуется кластерами запечённой сетки (геометрия группы вершин)
        u32 vg_rec = u32(-1);
        if (const auto vgi = vg_of.find(v); vgi != vg_of.end() && vg_record_group[vgi->second] != u32(-1))
            vg_rec = vgi->second;
        SGeometry* const bucket_geom = vg_rec != u32(-1) ? vg_geom[vg_record_group[vg_rec]]._get() : fv->rm_geom._get();
        const int ids[2] = {SE_R2_NORMAL_HQ, SE_R2_NORMAL_LQ};
        for (int q = 0; q < 2 && ok; ++q)
        {
            const ShaderElement* e = v->shader->E[ids[q]]._get();
            if (!e || e->flags.iPriority / 2 != 0 || e->passes.size() != 1 || !e->passes[0]._get() ||
                e->flags.bStrictB2F || e->flags.bWmark || e->flags.bEmissive) // net908: эти обход раскладывает иначе
            {
                ok = false;
                break;
            }
            // net1023: проход с тесселяцией (HS/DS, r_pom_tess / TESS_HM) - корзинам нельзя: RenderCountDG его не рисует
            // (топология патчей), а основной проход видимые корзин обходит - статика пропадала. Такие - старым путём
            if (const SPass* p0 = e->passes[0]._get();
                (p0->hs._get() && p0->hs->sh) || (p0->ds._get() && p0->ds->sh))
            {
                ++tess;
                ok = false;
                break;
            }
            // net908: без bindless-прохода (террейн, DG_SURF_*, программы, где он не собран) - корзина по своему
            // проходу: его текстуры и константы ставит set_Pass, номер материала (StartInstanceLocation) не нужен
            const auto it = gd_mat_of_pass.find(e->passes[0]._get());
            SPass* bp = nullptr;
            if (it != gd_mat_of_pass.end() && gd_mats[it->second].bpass != u32(-1))
            {
                bp = gd_bpasses[gd_mats[it->second].bpass]._get();
                mat[q] = it->second;
            }
            else
            {
                bp = e->passes[0]._get();
                mat[q] = 0;
                by_own = true;
            }
            bps[q] = bp;
            const auto key = std::make_pair((const SPass*)bp, (const SGeometry*)bucket_geom);
            auto b = bucket_of.find(key);
            if (b == bucket_of.end())
            {
                b = bucket_of.emplace(key, u32(gd3_buckets.size())).first;
                gd3_buckets.push_back({bp, bucket_geom, 0, 0});
            }
            bk[q] = b->second;
        }
        if (!ok)
        {
            ++skipped;
            continue;
        }
        if (vg_rec != u32(-1))
        {
            // net1087 (VG3): кластер = экземпляр; строка LOD - одно окно кластера, индекс DAG - в pad (+1)
            const xray::assets::VgVisual& rec = vg_records[vg_rec];
            u32 added = 0;
            for (u32 c = rec.first_cluster; c < rec.first_cluster + rec.cluster_count && c < vg_clusters.size(); ++c)
            {
                const VgCluster& K = vg_clusters[c];
                if (!K.index_count)
                    continue;
                dg::Gd3Instance CI{};
                CI.sphere[0] = vg_b3[c].sphere[0];
                CI.sphere[1] = vg_b3[c].sphere[1];
                CI.sphere[2] = vg_b3[c].sphere[2];
                CI.sphere[3] = vg_b3[c].sphere[3];
                CI.bucket[0] = bk[0];
                CI.bucket[1] = bk[1];
                CI.mat[0] = mat[0];
                CI.mat[1] = mat[1];
                CI.sw_base = u32(sw.size() / 4);
                CI.sw_count = 1;
                CI.base_vertex = K.base_vertex;
                CI.pad = c + 1u; // net1095: положение - в g_vg_loc
                sw.push_back(K.index_count);
                sw.push_back(K.first_index);
                sw.push_back(u32(-1));
                sw.push_back(f2u(0.f));
                inst.push_back(CI);
                ++gd3_buckets[bk[0]].cap;
                if (bk[1] != bk[0])
                    ++gd3_buckets[bk[1]].cap;
                ++added;
            }
            if (added)
            {
                v->dg_gd3 = true;
                vg_visuals += 1;
                vg_instances += added;
                own += by_own;
                continue;
            }
            ++skipped; // кластеров нет - видимое старым путём (исходная сетка)
            continue;
        }
        dg::Gd3Instance I{};
        I.sphere[0] = v->vis.sphere.P.x;
        I.sphere[1] = v->vis.sphere.P.y;
        I.sphere[2] = v->vis.sphere.P.z;
        I.sphere[3] = v->vis.sphere.R;
        I.bucket[0] = bk[0];
        I.bucket[1] = bk[1];
        I.mat[0] = mat[0];
        I.mat[1] = mat[1];
        I.sw_base = u32(sw.size() / 4);
        xr_vector<u32> lod_caps; // net949: корзины окон LOD (ёмкость - после принятия экземпляра)
        if (v->Type == MT_PROGRESSIVE)
        {
            xr_vector<u32> pairs;
            I.sw_count = static_cast<FProgressive*>(v)->gd_lod_rows(false, pairs);
            if (!I.sw_count)
            {
                ++skipped;
                continue;
            }
            for (size_t k = 0; k + 1 < pairs.size(); k += 2)
            {
                sw.push_back(pairs[k]);
                sw.push_back(pairs[k + 1]);
                sw.push_back(u32(-1));
                sw.push_back(f2u(-1.f));
            }
            ++progressive;
        }
        else
        {
            sw.push_back(fv->dwPrimitives * 3);
            sw.push_back(fv->iBase);
            sw.push_back(u32(-1));
            sw.push_back(f2u(0.f));
            I.sw_count = 1;
            // net949 (FP5.2): окна LOD из level.b3 - та же корзина по проходу, геометрия - вершины видимого + пул LOD
            const auto li = lod_of.find(v);
            if (li != lod_of.end() && li->second.geom._get())
            {
                const LodInfo& L = li->second;
                u32 lb[2];
                for (int q = 0; q < 2; ++q)
                {
                    const auto key = std::make_pair((const SPass*)bps[q], (const SGeometry*)L.geom._get());
                    auto b = bucket_of.find(key);
                    if (b == bucket_of.end())
                    {
                        b = bucket_of.emplace(key, u32(gd3_buckets.size())).first;
                        gd3_buckets.push_back({bps[q], L.geom._get(), 0, 0});
                    }
                    lb[q] = b->second;
                }
                if (lb[0] < 0xffff && lb[1] < 0xffff)
                {
                    for (u32 l = 0; l < L.levels; ++l)
                    {
                        sw.push_back(L.count[l]);
                        sw.push_back(L.first[l]);
                        sw.push_back(lb[0] | (lb[1] << 16));
                        sw.push_back(f2u(L.error[l]));
                    }
                    I.sw_count += L.levels;
                    lod_rows += L.levels;
                    ++with_lod;
                    lod_caps.push_back(lb[0]);
                    if (lb[1] != lb[0])
                        lod_caps.push_back(lb[1]);
                }
            }
        }
        I.base_vertex = int(fv->vBase);
        inst.push_back(I);
        ++gd3_buckets[bk[0]].cap;
        if (bk[1] != bk[0])
            ++gd3_buckets[bk[1]].cap;
        for (u32 b : lod_caps) // net949: экземпляр может рисоваться и окном LOD
            ++gd3_buckets[b].cap;
        v->dg_gd3 = true;
        own += by_own;
    }
    if (inst.empty())
        return;
    xr_vector<u32> base(gd3_buckets.size());
    u32 draws = 0;
    for (size_t b = 0; b < gd3_buckets.size(); ++b)
    {
        gd3_buckets[b].base = draws;
        base[b] = draws;
        draws += gd3_buckets[b].cap;
    }
    if (with_lod)
        Msg("* [FP5.2] static LOD: %u visuals with %u LOD windows in GD3", with_lod, lod_rows);
    xr_vector<float> vg_dag_gpu; // net1087 (VG3): по 12 float на кластер
    vg_dag_gpu.reserve(vg_b3.size() * 12);
    for (const xray::assets::VgPageCluster& d : vg_b3)
    {
        vg_dag_gpu.insert(vg_dag_gpu.end(), {d.lod_sphere[0], d.lod_sphere[1], d.lod_sphere[2], d.lod_sphere[3],
            d.parent_sphere[0], d.parent_sphere[1], d.parent_sphere[2], d.error, d.parent_sphere[3], d.parent_error, 0.f, 0.f});
    }
    if (vg_visuals)
        Msg("* [VG] GD3: %u visuals as %u cluster instances (DAG error threshold dg_vg_px %.2f px)", vg_visuals, vg_instances,
            ps_dg_vg_px);
    if (!dg::gd3_upload(inst.data(), u32(inst.size()), sw.data(), u32(sw.size() / 4), base.data(), u32(base.size()), draws,
            vg_dag_gpu.empty() ? nullptr : vg_dag_gpu.data(), u32(vg_b3.size())))
    {
        for (dxRender_Visual* v : Visuals)
            if (v)
                v->dg_gd3 = false;
        gd3_buckets.clear();
        return;
    }
    // иерархии из одних таких видимых - тоже не обходятся (обход секторов их не посещает)
    xr_map<const dxRender_Visual*, bool> memo;
    const std::function<bool(dxRender_Visual*)> all = [&](dxRender_Visual* v) -> bool {
        if (v->Type != MT_HIERRARHY)
            return v->dg_gd3;
        const auto m = memo.find(v);
        if (m != memo.end())
            return m->second;
        bool r = true;
        for (dxRender_Visual* c : static_cast<FHierrarhyVisual*>(v)->children)
            r = all(c) && r;
        memo.emplace(v, r);
        v->dg_gd3 = r;
        return r;
    };
    u32 hier = 0;
    for (dxRender_Visual* v : Visuals)
        if (v && v->Type == MT_HIERRARHY && all(v))
            ++hier;
    gd3_instances = u32(inst.size());
    gd3_active = true;
    Msg("* [GD3] GPU culling: %u instances (%u progressive, %u by own pass; %u statics not eligible, %u with L_special, "
        "%u tessellated), %u buckets, %u draw slots, %u hierarchies skipped by the CPU traversal", gd3_instances,
        progressive, own, skipped, special, tess, u32(gd3_buckets.size()), draws, hier);
}

void CRender::Gd3Cull(CBackend& cmd_list)
{
    if (!gd3_on())
        return;
    const auto& view = RHost().View();
    CFrustum fr;
    Fmatrix vp = view.mFullTransform;
    fr.CreateFromMatrix(vp, FRUSTUM_P_ALL);
    dg::Gd3Frame f{};
    for (u32 i = 0; i < 6; ++i)
    {
        if (i < u32(fr.p_count)) // плоскости CFrustum - наружу; шейдеру - внутрь
        {
            f.planes[i][0] = -fr.planes[i].n.x;
            f.planes[i][1] = -fr.planes[i].n.y;
            f.planes[i][2] = -fr.planes[i].n.z;
            f.planes[i][3] = -fr.planes[i].d;
        }
        else
            f.planes[i][3] = 1.f;
    }
    f.eye[0] = view.vCameraPosition.x;
    f.eye[1] = view.vCameraPosition.y;
    f.eye[2] = view.vCameraPosition.z;
    f.dtex_range = r_dtex_range; // r2.cpp (объявление - выше, в пространстве рендера)
    f.glod_start = r_ssaGLOD_start; // net901
    f.glod_end = r_ssaGLOD_end;
    f.lod_scale = RHost().View().mProject._22 * float(RHost().Frame().dwHeight) * 0.5f; // net949 (FP5.2)
    f.lod_px = ps_r__lod_px;
    f.vg_px = ps_dg_vg_px; // net1087 (VG3)
    // net904: проход 1 - отсев по пирамиде прошлого кадра с его матрицами; скачок камеры - без отсева
    std::memcpy(f.view, gd3_prev_view, sizeof(f.view));
    std::memcpy(f.proj, gd3_prev_proj, sizeof(f.proj));
    f.znear = view.mProject._33 != 0.f ? -view.mProject._43 / view.mProject._33 : 0.1f;
    f.hiz = ps_dg_gd_hiz && gd3_prev_valid && gd3_prev_cam.distance_to(view.vCameraPosition) < 5.f;
    bool ran = dg::gd3_cull(f);
    if (gd5_main_on()) // net899 (GD5): деревья в G-буфере - вид 0, та же пирамида
    {
        dg::Gd5Frame t{};
        std::memcpy(t.planes[0], f.planes, sizeof(f.planes));
        t.plane_count[0] = 6;
        t.active[0] = true;
        t.cam[0] = f.eye[0];
        t.cam[1] = f.eye[1];
        t.cam[2] = f.eye[2];
        t.ssa_discard[0] = r_ssaDISCARD;
        t.glod_start = r_ssaGLOD_start;
        t.glod_end = r_ssaGLOD_end;
        t.dtex_range = r_dtex_range;
        std::memcpy(t.view, f.view, sizeof(t.view)); // net906: Hi-Z деревьев - как у статики
        std::memcpy(t.proj, f.proj, sizeof(t.proj));
        t.znear = f.znear;
        t.hiz = f.hiz;
        t.fp4 = fp4_on(); // net942 (FP4.2)
        t.fp4_ssa = r_ssaLOD_A;
        t.fp4_band = ps_dg_fp4_band; // net946
        ran = dg::gd5_cull(t, 0, 1) || ran;
    }
    if (ran)
        cmd_list.Invalidate(); // контекст Diligent сброшен проходом - цели и состояние движку поставить заново
}

// net896 (GD4 шаг 1, gpu_driven_plan.md): тени солнца - отбор статики на GPU по каскадам. Экземпляр - видимый normal,
// у которого элемент теней однопроходный, приоритета 0, без текстур (непрозрачная тень) и без тесселяции. Геометрия
// как у Fvisual::Render при тени: вариант 0 - быстрый путь (m_fast) или полная, вариант 1 - прокси level.b3 (m_proxy),
// нет прокси - вариант 0. Каскады солнца такую статику не обходят (o.gd4_cascade), её рисуют корзины (dg_gd_sun 1)
bool CRender::gd4_on() const { return gd4_active && ps_dg_gd_sun > 0; }

void CRender::Gd3Draw(CBackend& cmd_list, u32 region)
{
    rhi::Buffer* gargs = nullptr;
    rhi::Buffer* gcounts = nullptr;
    if (!dg::gd3_buffers(gargs, gcounts))
        return;
    u32 draws = 0, nb = 0;
    dg::gd3_layout(draws, nb);
    // net907: мировая матрица - единичная. Проход 2 Hi-Z идёт после render_graph(0): там осталась матрица последнего
    // динамического объекта, и открывшаяся статика рисовалась сдвинутой (рыжие полотна на кадр-два)
    cmd_list.set_xform_world(Fidentity);
    SPass* cur = nullptr;
    for (u32 b = 0; b < u32(gd3_buckets.size()) && b < nb; ++b)
    {
        if (!gd3_buckets[b].cap)
            continue;
        if (gd3_buckets[b].bp != cur)
        {
            cur = gd3_buckets[b].bp;
            cmd_list.set_Pass(cur);
        }
        cmd_list.set_Geometry(gd3_buckets[b].geom);
        cmd_list.RenderCountDG(gargs, region * draws + gd3_buckets[b].base, gd3_buckets[b].cap, gcounts, (region * nb + b) * 4);
    }
}

// net904 (Hi-Z в два прохода): после рисования G-буфера (корзины прохода 1 и старый путь) - пирамида дальней z этого
// кадра, проверка кандидатов (не прошли пирамиду прошлого кадра), рисование открывшихся; матрицы - в «прошлые»
void CRender::Gd3HizPass2(CBackend& cmd_list)
{
    if (!gd3_on() || !ps_dg_gd_hiz || gd3_frame != RHost().Frame().dwFrame || !Target || !Target->rt_MSAADepth)
    {
        gd3_prev_valid = false;
        return;
    }
    const auto& view = RHost().View();
    const Fmatrix& V = view.mView;
    const Fmatrix& P = view.mProject;
    dg::Gd3Frame f{};
    const float rows[3][4] = {{V._11, V._21, V._31, V._41}, {V._12, V._22, V._32, V._42}, {V._13, V._23, V._33, V._43}};
    std::memcpy(f.view, rows, sizeof(rows));
    f.proj[0] = P._11;
    f.proj[1] = P._22;
    f.proj[2] = P._31;
    f.proj[3] = P._32;
    f.znear = P._33 != 0.f ? -P._43 / P._33 : 0.1f;
    f.eye[0] = view.vCameraPosition.x;
    f.eye[1] = view.vCameraPosition.y;
    f.eye[2] = view.vCameraPosition.z;
    f.dtex_range = r_dtex_range;
    f.glod_start = r_ssaGLOD_start;
    f.glod_end = r_ssaGLOD_end;
    f.lod_scale = RHost().View().mProject._22 * float(RHost().Frame().dwHeight) * 0.5f; // net949 (FP5.2)
    f.lod_px = ps_r__lod_px;
    f.vg_px = ps_dg_vg_px; // net1087 (VG3)
    f.hiz = true;
    f.debug = ps_dg_gd_hiz_dbg != 0; // net905
    if (!dg::gd3_hiz_phase2(f, Target->rt_MSAADepth->pSurface, P._33, P._43))
    {
        gd3_prev_valid = false;
        cmd_list.Invalidate();
        Target->phase_scene_begin();
        return;
    }
    cmd_list.Invalidate(); // контекст сброшен проходом - цели G-буфера заново (без очистки)
    Target->phase_scene_begin();
    Gd3Draw(cmd_list, 1);
    if (gd5_main_on() && gd5_frame == RHost().Frame().dwFrame) // net906: деревья - проход 2 по той же пирамиде
    {
        dg::Gd5Frame t{};
        t.cam[0] = f.eye[0];
        t.cam[1] = f.eye[1];
        t.cam[2] = f.eye[2];
        t.ssa_discard[0] = r_ssaDISCARD;
        t.glod_start = r_ssaGLOD_start;
        t.glod_end = r_ssaGLOD_end;
        t.dtex_range = r_dtex_range;
        std::memcpy(t.view, f.view, sizeof(t.view));
        std::memcpy(t.proj, f.proj, sizeof(t.proj));
        t.znear = f.znear;
        t.hiz = true;
        if (dg::gd5_hiz_phase2(t))
        {
            cmd_list.Invalidate();
            Target->phase_scene_begin();
            Gd5Draw(cmd_list, dg::kGd5HizRegion, false);
        }
    }
    std::memcpy(gd3_prev_view, rows, sizeof(rows));
    std::memcpy(gd3_prev_proj, f.proj, sizeof(f.proj));
    gd3_prev_cam = view.vCameraPosition;
    gd3_prev_valid = true;
}

void CRender::Gd5Draw(CBackend& cmd_list, u32 region, bool shadow)
{
    rhi::Buffer* args = nullptr;
    rhi::Buffer* counts = nullptr;
    u32 draws = 0, nb = 0;
    if (!dg::gd5_buffers(args, counts, draws, nb))
        return;
    cmd_list.set_xform_world(Fidentity); // net907: см. Gd3Draw
    SPass* cur = nullptr;
    u32 drawn = 0;
    for (u32 b = 0; b < u32(gd5_buckets.size()) && b < nb; ++b)
    {
        const Gd5Bucket& B = gd5_buckets[b];
        if (B.shadow != shadow || !B.cap)
            continue;
        if (B.pass != cur)
        {
            cur = B.pass;
            cmd_list.set_Pass(cur);
#ifdef USE_DX11
            cmd_list.LOD.set_LOD(1.f);
#endif
            static_cast<FTreeVisual*>(B.tree)->FTreeVisual::Render(cmd_list, 1.f, shadow);
            // net947 (FP4): полоса перехода сетка -> импостор - сетка уходит дизерингом (dg_tree_inst.h)
            static const shared_str s_fp4_tree("dg_fp4_tree");
            cmd_list.set_c(s_fp4_tree, Fvector4{r_ssaLOD_A, std::max(ps_dg_fp4_band, 1.f),
                !shadow && fp4_on() ? 1.f : 0.f, 0.f});
        }
        cmd_list.set_Geometry(B.geom);
        cmd_list.RenderCountDG(args, region * draws + B.base, B.cap, counts, (region * nb + b) * 4);
        ++drawn;
    }
    if (frame_census::enabled())
        frame_census::add_count("trees", shadow ? "gd5_smap_buckets" : (region == dg::kGd5HizRegion ? "gd5_hiz_buckets" : "gd5_buckets"), drawn);
}

void CRender::Gd4Build()
{
    gd4_buckets.clear();
    gd4_active = false;
    for (dxRender_Visual* v : Visuals)
        if (v)
            v->dg_gd4 = false;
    xr_map<std::pair<const SPass*, const SGeometry*>, u32> bucket_of;
    xr_vector<dg::Gd4Instance> inst;
    xr_vector<u32> sw; // net901: строки LOD; net951: по 8 u32 (dg_passes.h)
    u32 no_shadow = 0, textured = 0, other = 0, progressive = 0, with_lod = 0;
    u32 vg_shadow_clusters = 0, vg_shadow_visuals = 0; // net1088 (VG4)
    const auto row = [&](u32 count, u32 first, u32 bucket_id, int basev, float err) {
        u32 e;
        std::memcpy(&e, &err, 4);
        const u32 r[8] = {count, first, bucket_id, u32(basev), e, 0, 0, 0};
        sw.insert(sw.end(), r, r + 8);
    };
    const auto bucket = [&](SPass* p, SGeometry* g) -> u32 {
        const auto key = std::make_pair((const SPass*)p, (const SGeometry*)g);
        auto b = bucket_of.find(key);
        if (b == bucket_of.end())
        {
            b = bucket_of.emplace(key, u32(gd4_buckets.size())).first;
            gd4_buckets.push_back({p, g, 0, 0});
        }
        return b->second;
    };
    for (dxRender_Visual* v : Visuals)
    {
        if (!v || (v->Type != MT_NORMAL && v->Type != MT_PROGRESSIVE) || !v->shader) // net901: и progressive
            continue;
        Fvisual* fv = static_cast<Fvisual*>(v);
        const ShaderElement* e = v->shader->E[SE_R2_SHADOW]._get();
        if (!e)
        {
            ++no_shadow;
            continue;
        }
        SPass* p = e->passes.size() == 1 ? e->passes[0]._get() : nullptr;
        if (!p || e->flags.iPriority / 2 != 0 || (p->hs._get() && p->hs->sh) || (p->ds._get() && p->ds->sh) ||
            !p->constants._get())
        {
            ++other;
            continue;
        }
        bool tex = false;
        for (const ref_constant& c : p->constants->table)
            tex = tex || (c && c->type == RC_dx11texture);
        if (tex)
            ++textured; // net901: альфа-тест в тени - тоже корзиной (текстуры - прохода, как у старого пути)
        if (const auto vgi = vg_of.find(v); vgi != vg_of.end() && vg_record_group[vgi->second] != u32(-1) && !vg_b3.empty())
        {
            // net1088 (VG4): кластер запечённой статики = экземпляр; тот же DAG и порог dg_vg_px по камере, что в G-буфере
            const xray::assets::VgVisual& rec = vg_records[vgi->second];
            SGeometry* const gv = vg_geom[vg_record_group[vgi->second]]._get();
            const u32 b = bucket(p, gv);
            u32 added = 0;
            for (u32 c = rec.first_cluster; gv && c < rec.first_cluster + rec.cluster_count && c < vg_clusters.size(); ++c)
            {
                const VgCluster& K = vg_clusters[c];
                if (!K.index_count)
                    continue;
                dg::Gd4Instance CI{};
                for (int k = 0; k < 4; ++k)
                    CI.sphere[k] = vg_b3[c].sphere[k];
                CI.bucket[0] = CI.bucket[1] = b;
                CI.sw_base[0] = CI.sw_base[1] = u32(sw.size() / 8);
                CI.sw_count[0] = CI.sw_count[1] = 1;
                CI.base_vertex[0] = CI.base_vertex[1] = K.base_vertex;
                CI.dag = c + 1u;
                row(K.index_count, K.first_index, u32(-1), K.base_vertex, 0.f);
                inst.push_back(CI);
                ++gd4_buckets[b].cap;
                ++added;
            }
            if (added)
            {
                v->dg_gd4 = true;
                vg_shadow_clusters += added;
                ++vg_shadow_visuals;
                continue;
            }
        }
        // геометрия - как Fvisual/FProgressive::Render при тени: быстрый путь (m_fast), иначе полная
        const IRender_Mesh* m0 = fv->m_fast ? fv->m_fast : nullptr;
        SGeometry* g0 = m0 ? m0->rm_geom._get() : fv->rm_geom._get();
        dg::Gd4Instance I{};
        const int bv0 = int(m0 ? m0->vBase : fv->vBase);
        I.sw_base[0] = u32(sw.size() / 8);
        if (v->Type == MT_PROGRESSIVE)
        {
            xr_vector<u32> pairs;
            I.sw_count[0] = static_cast<FProgressive*>(v)->gd_lod_rows(m0 != nullptr, pairs);
            for (size_t k = 0; k + 1 < pairs.size(); k += 2)
                row(pairs[k], pairs[k + 1], u32(-1), bv0, -1.f);
        }
        else if (m0 ? m0->dwPrimitives : fv->dwPrimitives)
        {
            row((m0 ? m0->dwPrimitives : fv->dwPrimitives) * 3, m0 ? m0->iBase : fv->iBase, u32(-1), bv0, 0.f);
            I.sw_count[0] = 1;
        }
        if (!g0 || !I.sw_count[0])
        {
            ++other;
            continue;
        }
        progressive += v->Type == MT_PROGRESSIVE;
        I.sphere[0] = v->vis.sphere.P.x;
        I.sphere[1] = v->vis.sphere.P.y;
        I.sphere[2] = v->vis.sphere.P.z;
        I.sphere[3] = v->vis.sphere.R;
        I.bucket[0] = bucket(p, g0);
        I.base_vertex[0] = bv0;
        // net951 (FP5.3): окна LOD level.b3 (вершины level.geom + пул LOD) - в оба варианта после их строки, грубее её
        const LodInfo* L = nullptr;
        if (v->Type == MT_NORMAL)
            if (const auto li = lod_of.find(v); li != lod_of.end() && li->second.geom._get())
                L = &li->second;
        u32 lod_bucket = u32(-1);
        const auto add_lods = [&](float base_err) -> u32 {
            if (!L)
                return 0;
            if (lod_bucket == u32(-1))
                lod_bucket = bucket(p, L->geom._get());
            u32 added = 0;
            for (u32 l = 0; l < L->levels; ++l)
                if (L->error[l] > base_err)
                {
                    row(L->count[l], L->first[l], lod_bucket, int(fv->vBase), L->error[l]);
                    ++added;
                }
            return added;
        };
        if (v->Type == MT_NORMAL)
            I.sw_count[0] += add_lods(0.f);
        const IRender_Mesh* px = fv->m_proxy;
        if (px && px->rm_geom._get() && px->dwPrimitives)
        {
            I.bucket[1] = bucket(p, px->rm_geom._get());
            I.sw_base[1] = u32(sw.size() / 8);
            I.sw_count[1] = 1;
            I.base_vertex[1] = int(px->vBase);
            row(px->dwPrimitives * 3, px->iBase, u32(-1), int(px->vBase), 0.05f); // прокси - 5 см
            if (v->Type == MT_NORMAL)
                I.sw_count[1] += add_lods(0.05f);
        }
        else
        {
            I.bucket[1] = I.bucket[0];
            I.sw_base[1] = I.sw_base[0];
            I.sw_count[1] = I.sw_count[0];
            I.base_vertex[1] = I.base_vertex[0];
        }
        ++gd4_buckets[I.bucket[0]].cap;
        if (I.bucket[1] != I.bucket[0])
            ++gd4_buckets[I.bucket[1]].cap;
        if (lod_bucket != u32(-1) && lod_bucket != I.bucket[0] && lod_bucket != I.bucket[1])
        {
            ++gd4_buckets[lod_bucket].cap;
            ++with_lod;
        }
        inst.push_back(I);
        v->dg_gd4 = true;
    }
    if (inst.empty())
        return;
    xr_vector<float> vg_dag_gpu4; // net1088 (VG4): DAG - как у GD3
    vg_dag_gpu4.reserve(vg_b3.size() * 12);
    for (const xray::assets::VgPageCluster& d : vg_b3)
        vg_dag_gpu4.insert(vg_dag_gpu4.end(), {d.lod_sphere[0], d.lod_sphere[1], d.lod_sphere[2], d.lod_sphere[3],
            d.parent_sphere[0], d.parent_sphere[1], d.parent_sphere[2], d.error, d.parent_sphere[3], d.parent_error, 0.f, 0.f});
    xr_vector<u32> base(gd4_buckets.size());
    u32 draws = 0;
    for (size_t b = 0; b < gd4_buckets.size(); ++b)
    {
        gd4_buckets[b].base = draws;
        base[b] = draws;
        draws += gd4_buckets[b].cap;
    }
    if (vg_shadow_visuals)
        Msg("* [VG] GD4: %u visuals as %u cluster instances in shadows (dg_vg_px %.2f px)", vg_shadow_visuals,
            vg_shadow_clusters, ps_dg_vg_px);
    if (with_lod)
        Msg("* [FP5.3] static LOD in sun shadows: %u visuals", with_lod);
    if (!dg::gd4_upload(inst.data(), u32(inst.size()), sw.data(), u32(sw.size() / 8), base.data(), u32(base.size()), draws,
            vg_dag_gpu4.empty() ? nullptr : vg_dag_gpu4.data(), u32(vg_b3.size())))
    {
        for (dxRender_Visual* v : Visuals)
            if (v)
                v->dg_gd4 = false;
        gd4_buckets.clear();
        return;
    }
    xr_map<const dxRender_Visual*, bool> memo;
    const std::function<bool(dxRender_Visual*)> all = [&](dxRender_Visual* v) -> bool {
        if (v->Type != MT_HIERRARHY)
            return v->dg_gd4;
        const auto m = memo.find(v);
        if (m != memo.end())
            return m->second;
        bool r = true;
        for (dxRender_Visual* c : static_cast<FHierrarhyVisual*>(v)->children)
            r = all(c) && r;
        memo.emplace(v, r);
        v->dg_gd4 = r;
        return r;
    };
    u32 hier = 0;
    for (dxRender_Visual* v : Visuals)
        if (v && v->Type == MT_HIERRARHY && all(v))
            ++hier;
    gd4_active = true;
    Msg("* [GD4] sun shadows on GPU: %u instances (%u progressive, %u alpha-tested), %u buckets, %u draw slots per "
        "cascade; not eligible: %u without shadow, %u other; %u hierarchies skipped by the cascades", u32(inst.size()),
        progressive, textured, u32(gd4_buckets.size()), draws, no_shadow, other, hier);
}

void CRender::Gd4SunCull(const dg::Gd4Frame& f)
{
    if (gd4_on())
    {
        dg::Gd4Frame g = f; // net951 (FP5.3): LOD статики в каскадах - по экранной ошибке камеры, как GD3
        g.lod_scale = RHost().View().mProject._22 * float(RHost().Frame().dwHeight) * 0.5f;
        g.lod_px = ps_r__lod_px;
        g.vg_px = ps_dg_vg_px; // net1088 (VG4)
        dg::gd4_cull(g);
    }
    if (gd5_sun_on()) // net899 (GD5): деревья в каскадах - виды 1..4
    {
        dg::Gd5Frame t{};
        for (u32 c = 0; c < dg::kGd4Cascades; ++c)
        {
            std::memcpy(t.planes[1 + c], f.planes[c], sizeof(f.planes[c]));
            t.plane_count[1 + c] = f.plane_count[c];
            t.active[1 + c] = f.active[c];
        }
        t.cam[0] = f.cam[0];
        t.cam[1] = f.cam[1];
        t.cam[2] = f.cam[2];
        t.ssa_discard[1] = f.ssa_discard;
        t.glod_start = r_ssaGLOD_start;
        t.glod_end = r_ssaGLOD_end;
        t.dtex_range = r_dtex_range;
        t.fp4 = fp4_on(); // net944 (FP4.3): дальние группы - тень импостором
        t.fp4_ssa = r_ssaLOD_A;
        t.fp4_band = ps_dg_fp4_band; // net946
        dg::gd5_cull(t, 1, dg::kGd4Cascades);
    }
}

// net908: тени источников (прожектор, грань точечного) - статика (GD4) и деревья (GD5) отбором на GPU в область
// источника. Карты источников пишутся на немедленном контексте по одной: отбор - перед каждой, область одна на все
bool CRender::gd_lights_on() const { return ps_dg_gd_lights && gd4_on(); }

void CRender::Gd4LightCull(const Fmatrix& combine)
{
    CFrustum fr;
    Fmatrix m = combine;
    fr.CreateFromMatrix(m, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
    const auto& view = RHost().View();
    dg::Gd4Frame f{};
    const u32 np = std::min(u32(fr.p_count), 8u);
    for (u32 i = 0; i < np; ++i) // плоскости CFrustum - наружу; шейдеру - внутрь
    {
        f.planes[0][i][0] = -fr.planes[i].n.x;
        f.planes[0][i][1] = -fr.planes[i].n.y;
        f.planes[0][i][2] = -fr.planes[i].n.z;
        f.planes[0][i][3] = -fr.planes[i].d;
    }
    f.plane_count[0] = np;
    f.active[0] = true;
    f.cam[0] = view.vCameraPosition.x;
    f.cam[1] = view.vCameraPosition.y;
    f.cam[2] = view.vCameraPosition.z;
    f.ssa_discard = 0.f; // как обход источника - без отсева по размеру
    f.glod_start = r_ssaGLOD_start;
    f.glod_end = r_ssaGLOD_end;
    f.lod_scale = view.mProject._22 * float(RHost().Frame().dwHeight) * 0.5f; // net1088 (VG4): ошибка кластеров - по камере
    f.vg_px = ps_dg_vg_px;
    dg::gd4_cull(f, dg::kGd4Light, 1);
    if (gd5_sun_on())
    {
        dg::Gd5Frame t{};
        std::memcpy(t.planes[dg::kGd5Light], f.planes[0], sizeof(f.planes[0]));
        t.plane_count[dg::kGd5Light] = np;
        t.active[dg::kGd5Light] = true;
        t.cam[0] = f.cam[0];
        t.cam[1] = f.cam[1];
        t.cam[2] = f.cam[2];
        t.glod_start = r_ssaGLOD_start;
        t.glod_end = r_ssaGLOD_end;
        t.dtex_range = r_dtex_range;
        dg::gd5_cull(t, dg::kGd5Light, 1);
    }
}

// net899 (GD5 шаг 1, gpu_driven_plan.md): деревья - отбор на GPU для G-буфера и каскадов солнца. Проход дерева -
// тот же, с вершинным шейдером, собранным с DG_GD_TREE (данные дерева - g_tree[StartInstanceLocation]); текстуры,
// состояние и пиксельный шейдер - прохода-образца
SPass* CRender::Gd5Pass(SPass* p)
{
    auto& made = gd5_made;
    if (!p)
        return nullptr;
    const auto it = made.find(p);
    if (it != made.end())
        return it->second;
    SPass* out = nullptr;
    const auto raw_name = [](const shared_str& n) {
        pcstr s = n.c_str();
        return strncmp(s, "dg|", 3) ? s : s + 3;
    };
    if (p->vs._get() && p->ps._get() && (!p->gs._get() || !p->gs->sh) && (!p->hs._get() || !p->hs->sh) &&
        (!p->ds._get() || !p->ds->sh) && p->constants._get() && !strchr(p->vs->cName.c_str(), '(') &&
        p->constants->get("tree_inst")) // вершинный шейдер дерева с dg_tree_inst.h
    {
        string_path vs_name;
        xr_sprintf(vs_name, "%s(DG_GD_TREE,)", raw_name(p->vs->cName));
        addShaderOption("DG_GD_TREE", "1");
        SPass proto;
        proto.vs = Resources->_CreateVS(vs_name, 0);
        clearAllShaderOptions();
        proto.ps = p->ps;
        proto.gs = p->gs;
        proto.hs = p->hs;
        proto.ds = p->ds;
        proto.cs = p->cs;
        proto.state = p->state;
        proto.T = p->T;
        proto.C = p->C;
        proto.M = p->M;
        bool ok = proto.vs._get() && proto.vs->sh;
        R_constant_table ctable;
        if (ok)
        {
            ctable.merge(&proto.ps->constants);
            ctable.merge(&proto.vs->constants);
            for (ref_constant& c : ctable.table)
            {
                const ref_constant o = p->constants->get(c->name);
                if (!o)
                    continue;
                c->handler = o->handler;
                if ((c->type == RC_sampler || c->type == RC_dx11texture) && c->samp.index != o->samp.index)
                    ok = false;
            }
            ok = ok && !ctable.get("tree_inst"); // вариант без массива экземпляров
        }
        if (ok)
        {
            proto.constants = Resources->_CreateConstantTable(ctable);
            gd5_passes.emplace_back(Resources->_CreatePass(proto));
            out = gd5_passes.back()._get();
        }
        else
            Msg("~ [GD5] tree pass not made for vs=%s ps=%s", p->vs->cName.c_str(), p->ps->cName.c_str());
    }
    made.emplace(p, out);
    return out;
}

// флаг иерархий - «все дети с флагом» (обход секторов и каскадов их не посещает); дети считаются заново
static u32 gd_mark_hierarchies(xr_vector<dxRender_Visual*>& visuals, bool dxRender_Visual::*flag)
{
    xr_map<const dxRender_Visual*, bool> memo;
    const std::function<bool(dxRender_Visual*)> all = [&](dxRender_Visual* v) -> bool {
        if (v->Type != MT_HIERRARHY)
            return v->*flag;
        const auto m = memo.find(v);
        if (m != memo.end())
            return m->second;
        bool r = true;
        for (dxRender_Visual* c : static_cast<FHierrarhyVisual*>(v)->children)
            r = all(c) && r;
        memo.emplace(v, r);
        v->*flag = r;
        return r;
    };
    u32 hier = 0;
    for (dxRender_Visual* v : visuals)
        if (v && v->Type == MT_HIERRARHY && all(v))
            ++hier;
    return hier;
}

void CRender::Gd5Build()
{
    gd5_buckets.clear();
    gd5_passes.clear();
    gd5_active = false;
    gd5_frame = u32(-1);
    if (!ps_dg_gd_trees || !dg::bindless_supported())
    {
        Msg("* [GD5] trees on GPU: off (%s)", ps_dg_gd_trees ? "no bindless" : "dg_gd_trees 0");
        return;
    }
    gd5_made.clear();
    fp4_species.clear(); // net939
    xr_map<std::tuple<const SPass*, const SGeometry*, bool>, u32> bucket_of;
    xr_map<std::tuple<const SGeometry*, u32, u32, u32, u32>, u32> sw_of;
    struct Fp4Mesh
    {
        u32 inst = 0, prims = 0;
        float radius_sum = 0;
        shared_str tex;
    };
    xr_map<u32, Fp4Mesh> fp4_census; // net937 (FP4.0)
    xr_map<const dxRender_Visual*, u32> fp4_piece; // net938: кусок дерева -> уникальная сетка
    xr_map<const dxRender_Visual*, u32> fp4_inst; // net942: кусок дерева -> экземпляр GD5
    xr_vector<dg::Fp4Group> fp4_groups; // net942
    xr_vector<dg::Gd5Instance> inst;
    xr_vector<float> tree;
    xr_vector<u32> sw;
    xr_vector<FTreeVisual*> trees;
    u32 total = 0, main_ok = 0, shadow_ok = 0, no_shadow = 0;
    const auto eligible = [](const ShaderElement* e) {
        return e && e->flags.iPriority / 2 == 0 && e->passes.size() == 1 && e->passes[0]._get() &&
            !e->flags.bStrictB2F && !e->flags.bEmissive && !e->flags.bDistort;
    };
    const auto bucket = [&](SPass* p, SGeometry* g, bool shadow, dxRender_Visual* v) -> u32 {
        const auto key = std::make_tuple((const SPass*)p, (const SGeometry*)g, shadow);
        auto b = bucket_of.find(key);
        if (b == bucket_of.end())
        {
            b = bucket_of.emplace(key, u32(gd5_buckets.size())).first;
            gd5_buckets.push_back({p, g, v, 0, 0, shadow});
        }
        ++gd5_buckets[b->second].cap;
        return b->second;
    };
    for (dxRender_Visual* v : Visuals)
    {
        if (!v || (v->Type != MT_TREE_ST && v->Type != MT_TREE_PM) || !v->shader)
            continue;
        ++total;
        FTreeVisual* t = static_cast<FTreeVisual*>(v);
        SGeometry* g = t->geom()._get();
        const u32 levels = t->gd_levels();
        if (!g || !levels)
            continue;
        const ShaderElement* hq = v->shader->E[SE_R2_NORMAL_HQ]._get();
        const ShaderElement* lq = v->shader->E[SE_R2_NORMAL_LQ]._get();
        const ShaderElement* sh = v->shader->E[SE_R2_SHADOW]._get();
        SPass* phq = eligible(hq) ? Gd5Pass(hq->passes[0]._get()) : nullptr;
        SPass* plq = eligible(lq) ? Gd5Pass(lq->passes[0]._get()) : nullptr;
        SPass* psh = eligible(sh) ? Gd5Pass(sh->passes[0]._get()) : nullptr;
        const bool main = phq && plq;
        const bool shadow = psh != nullptr;
        if (!main && !shadow)
            continue;
        const FTreeVisual::DrawRange r0 = t->gd_level(0);
        const auto skey = std::make_tuple((const SGeometry*)g, r0.iBase, r0.vBase, levels, r0.prims);
        auto s = sw_of.find(skey);
        if (s == sw_of.end())
        {
            s = sw_of.emplace(skey, u32(sw.size() / 2)).first;
            for (u32 l = 0; l < levels; ++l)
            {
                const FTreeVisual::DrawRange r = t->gd_level(l);
                sw.push_back(r.prims * 3);
                sw.push_back(r.iBase);
            }
        }
        dg::Gd5Instance I{};
        I.sphere[0] = v->vis.sphere.P.x;
        I.sphere[1] = v->vis.sphere.P.y;
        I.sphere[2] = v->vis.sphere.P.z;
        I.sphere[3] = v->vis.sphere.R;
        I.bucket[0] = main ? bucket(phq, g, false, v) : ~0u;
        I.bucket[1] = main ? (plq == phq ? I.bucket[0] : bucket(plq, g, false, v)) : ~0u;
        I.bucket[2] = shadow ? bucket(psh, g, true, v) : ~0u;
        I.sw_base = s->second;
        I.sw_count = levels;
        {
            // net937 (FP4.0): опись уникальных сеток деревьев - экземпляры, треугольники, радиус, текстура
            auto& u = fp4_census[s->second];
            fp4_piece[v] = s->second; // net938
            fp4_inst[v] = u32(inst.size()); // net942
            ++u.inst;
            u.prims = r0.prims;
            u.radius_sum += v->vis.sphere.R;
            if (!u.tex.size() && phq && phq->T._get() && phq->T->size())
                u.tex = (*phq->T)[0].second ? (*phq->T)[0].second->cName : shared_str();
        }
        I.base_vertex = int(r0.vBase);
        inst.push_back(I);
        float row[24];
        t->gd_tree_data(row);
        tree.insert(tree.end(), row, row + 24);
        trees.push_back(t);
        main_ok += main;
        shadow_ok += shadow;
        no_shadow += !sh;
        t->dg_gd3 = main;
        t->dg_gd4 = shadow || !sh;
    }
    const auto unflag = [&] {
        for (FTreeVisual* t : trees)
            t->dg_gd3 = t->dg_gd4 = false;
        gd_mark_hierarchies(Visuals, &dxRender_Visual::dg_gd3);
        gd_mark_hierarchies(Visuals, &dxRender_Visual::dg_gd4);
        gd5_buckets.clear();
    };
    if (inst.empty())
    {
        Msg("* [GD5] trees on GPU: none of %u trees eligible", total);
        unflag();
        return;
    }
    {
        // net938: дерево = группа FLOD (куски: ствол, листва... - разные сетки и материалы); порода = набор кусков
        {
            xr_map<xr_vector<u32>, std::pair<u32, float>> species; // набор сеток -> (деревьев, сумма радиусов)
            xr_map<xr_vector<u32>, u32> species_idx; // net939: набор сеток -> fp4_species
            fp4_species.clear();
            fp4_next = 0;
            fp4_ms = 0.f;
            u32 grouped = 0;
            fp4_groups.clear();
            for (dxRender_Visual* v : Visuals)
                if (v && v->Type == MT_LOD)
                    static_cast<FLOD*>(v)->dg_fp4 = false;
            for (dxRender_Visual* v : Visuals)
            {
                if (!v || v->Type != MT_LOD)
                    continue;
                xr_vector<u32> key;
                for (dxRender_Visual* c : static_cast<FHierrarhyVisual*>(v)->children)
                {
                    const auto it = fp4_piece.find(c);
                    if (it != fp4_piece.end())
                        key.push_back(it->second);
                }
                if (key.empty())
                    continue;
                std::sort(key.begin(), key.end());
                key.erase(std::unique(key.begin(), key.end()), key.end());
                auto& sp = species[key];
                ++sp.first;
                sp.second += v->vis.sphere.R;
                ++grouped;
                auto si = species_idx.find(key);
                if (si == species_idx.end())
                {
                    si = species_idx.emplace(key, u32(fp4_species.size())).first;
                    Fp4Species S;
                    for (dxRender_Visual* c : static_cast<FHierrarhyVisual*>(v)->children)
                        if (fp4_piece.count(c))
                            S.pieces.push_back(c);
                    S.sphere = v->vis.sphere;
                    fp4_species.push_back(std::move(S));
                }
                ++fp4_species[si->second].trees;
                // net942 (FP4.2): группа импостора - сфера, поворот образец -> группа, главный экземпляр
                const Fp4Species& S = fp4_species[si->second];
                const dxRender_Visual* rep = S.pieces.empty() ? nullptr : S.pieces[0];
                const u32 rep_mesh = rep ? fp4_piece[rep] : u32(-1);
                const dxRender_Visual* prim = nullptr;
                for (dxRender_Visual* c : static_cast<FHierrarhyVisual*>(v)->children)
                    if (fp4_piece.count(c) && fp4_piece[c] == rep_mesh)
                    {
                        prim = c;
                        break;
                    }
                if (!rep || !prim || !fp4_inst.count(prim))
                    continue;
                const auto axes = [](const Fmatrix& X, Fvector& i, Fvector& j, Fvector& k) {
                    i.set(X.i);
                    j.set(X.j);
                    k.set(X.k);
                    i.normalize_safe();
                    j.normalize_safe();
                    k.normalize_safe();
                };
                Fvector ri, rj, rk, gi, gj, gk;
                axes(static_cast<const FTreeVisual*>(rep)->gd_xform(), ri, rj, rk);
                axes(static_cast<const FTreeVisual*>(prim)->gd_xform(), gi, gj, gk);
                // d_g = d_b * Rr^T * Rg: строка a = Rr.i[a] * Rg.i + Rr.j[a] * Rg.j + Rr.k[a] * Rg.k
                const auto row = [&](int a, float* out) {
                    Fvector r{};
                    r.mad(gi, ri[a]);
                    r.mad(gj, rj[a]);
                    r.mad(gk, rk[a]);
                    out[0] = r.x;
                    out[1] = r.y;
                    out[2] = r.z;
                };
                dg::Fp4Group G{};
                G.sphere[0] = v->vis.sphere.P.x;
                G.sphere[1] = v->vis.sphere.P.y;
                G.sphere[2] = v->vis.sphere.P.z;
                G.sphere[3] = v->vis.sphere.R;
                row(0, G.m0);
                row(1, G.m1);
                row(2, G.m2);
                const u32 spc = si->second, pi = fp4_inst[prim];
                std::memcpy(&G.m0[3], &spc, 4);
                G.m1[3] = static_cast<FLOD*>(v)->lod_factor;
                std::memcpy(&G.m2[3], &pi, 4);
                G.extra[0] = std::max(S.sphere.R, 0.5f);
                G.extra[1] = S.sphere.R;
                const u32 gidx = u32(fp4_groups.size());
                fp4_groups.push_back(G);
                for (dxRender_Visual* c : static_cast<FHierrarhyVisual*>(v)->children)
                    if (const auto it = fp4_inst.find(c); it != fp4_inst.end())
                    {
                        inst[it->second].pad[0] = gidx + 1;
                        // net947: строка g_tree - полоса перехода сетки (dg_tree_inst.h): радиус x lod_factor, высота центра
                        tree[size_t(it->second) * 24 + 22] = G.sphere[3] * G.m1[3];
                        tree[size_t(it->second) * 24 + 23] = G.sphere[1];
                    }
                static_cast<FLOD*>(v)->dg_fp4 = true;
            }
            u32 single = 0;
            for (auto& [k, sp] : species)
                single += k.size() == 1;
            Msg("* [FP4.0] species (FLOD groups by set of meshes): %u for %u trees in groups, single-mesh %u; atlas per "
                "species 8x8x64 px albedo + 8x8x32 px normal/depth - %.1f MB",
                u32(species.size()), grouped, single, double(species.size()) * (512 * 512 * 4 + 256 * 256 * 4) / (1024.0 * 1024.0));
        }
    }
    xr_vector<u32> base(gd5_buckets.size());
    u32 draws = 0;
    for (size_t b = 0; b < gd5_buckets.size(); ++b)
    {
        gd5_buckets[b].base = draws;
        base[b] = draws;
        draws += gd5_buckets[b].cap;
    }
    if (!dg::gd5_upload(inst.data(), tree.data(), u32(inst.size()), sw.data(), u32(sw.size() / 2), base.data(),
            u32(base.size()), draws))
    {
        unflag();
        return;
    }
    // net958 (FP6.3): дальний лес на кольце горизонта - группы импосторов пород уровня (крупные деревья, по числу
    // экземпляров), без сеток и отбора: их список постоянный
    u32 far_first = u32(fp4_groups.size()), far_n = 0;
    if (!fp4_groups.empty() && !far_trees.empty())
    {
        xr_vector<u32> cand;
        u32 total = 0;
        for (u32 si = 0; si < fp4_species.size(); ++si)
            if (fp4_species[si].sphere.R >= 3.f && !fp4_species[si].pieces.empty())
            {
                cand.push_back(si);
                total += fp4_species[si].trees;
            }
        for (const FarTree& t : far_trees)
        {
            if (cand.empty() || !total)
                break;
            u32 pick = u32(t.pick * float(total)), si = cand.back();
            for (u32 c : cand)
            {
                if (pick < fp4_species[c].trees)
                {
                    si = c;
                    break;
                }
                pick -= fp4_species[c].trees;
            }
            const Fp4Species& S = fp4_species[si];
            const Fvector base = static_cast<const FTreeVisual*>(S.pieces[0])->gd_xform().c;
            const float up = S.sphere.P.y - base.y; // центр сферы над основанием
            dg::Fp4Group G{};
            G.sphere[0] = t.p.x;
            G.sphere[1] = t.p.y + up * t.scale;
            G.sphere[2] = t.p.z;
            G.sphere[3] = S.sphere.R * t.scale;
            const float cs = _cos(t.yaw), sn = _sin(t.yaw); // поворот вокруг Y: образец -> дерево
            G.m0[0] = cs, G.m0[1] = 0.f, G.m0[2] = -sn;
            G.m1[0] = 0.f, G.m1[1] = 1.f, G.m1[2] = 0.f;
            G.m2[0] = sn, G.m2[1] = 0.f, G.m2[2] = cs;
            std::memcpy(&G.m0[3], &si, 4);
            G.m1[3] = 1.f;
            const u32 none = u32(-1);
            std::memcpy(&G.m2[3], &none, 4);
            G.extra[0] = std::max(S.sphere.R, 0.5f);
            G.extra[1] = S.sphere.R;
            fp4_groups.push_back(G);
            ++far_n;
        }
        if (far_n)
            Msg("* [FP6.3] far forest: %u trees of %u species on the horizon ring", far_n, u32(cand.size()));
    }
    if (!fp4_groups.empty() && dg::fp4_upload(fp4_groups.data(), u32(fp4_groups.size()), far_first, far_n)) // net942 (FP4.2)
        fp4_group_count = u32(fp4_groups.size());
    else
        fp4_group_count = 0;
    const u32 h3 = gd_mark_hierarchies(Visuals, &dxRender_Visual::dg_gd3);
    const u32 h4 = gd_mark_hierarchies(Visuals, &dxRender_Visual::dg_gd4);
    gd5_active = true;
    Msg("* [GD5] trees on GPU: %u of %u trees (G-buffer %u, sun shadow %u, without shadow %u), %u passes, %u buckets, "
        "%u LOD rows, %u draw slots per view; hierarchies skipped: main %u, sun %u", u32(inst.size()), total, main_ok,
        shadow_ok, no_shadow, u32(gd5_passes.size()), u32(gd5_buckets.size()), u32(sw.size() / 2), draws, h3, h4);
    {
        // net937 (FP4.0): что нужно импосторам - число уникальных сеток (атласов), их вес, щиты FLOD
        xr_vector<std::pair<u32, u32>> by_inst; // (экземпляров, ключ)
        u64 prims_all = 0;
        for (auto& [k, u] : fp4_census)
        {
            by_inst.emplace_back(u.inst, k);
            prims_all += u64(u.prims) * u.inst;
        }
        std::sort(by_inst.begin(), by_inst.end(), [](auto& a, auto& b) { return a.first > b.first; });
        u32 flod = 0, flod_children = 0;
        float flod_r = 0;
        for (dxRender_Visual* v : Visuals)
            if (v && v->Type == MT_LOD)
            {
                ++flod;
                flod_r += v->vis.sphere.R;
                flod_children += u32(static_cast<FHierrarhyVisual*>(v)->children.size());
            }
        const u32 n = u32(fp4_census.size());
        Msg("* [FP4.0] tree meshes: %u unique for %u trees, LOD0 triangles of all trees %.2f M; FLOD groups %u (children %u, "
            "mean radius %.1f m); impostor atlas 8x8 frames: 64 px - %.1f MB, 128 px - %.1f MB (albedo+normal/depth RGBA8)",
            n, u32(inst.size()), double(prims_all) / 1e6, flod, flod_children, flod ? flod_r / flod : 0.f,
            double(n) * 2 * 512 * 512 * 4 / (1024.0 * 1024.0), double(n) * 2 * 1024 * 1024 * 4 / (1024.0 * 1024.0));
        for (size_t i = 0; i < by_inst.size() && i < 12; ++i)
        {
            const Fp4Mesh& u = fp4_census[by_inst[i].second];
            Msg("*   [FP4.0] %4u trees, %5u tris, mean radius %.1f m, %s", u.inst, u.prims, u.radius_sum / u.inst,
                u.tex.c_str() ? u.tex.c_str() : "?");
        }
    }
}

void CRender::GdMaterialsSync()
{
    if (gd_mats.empty() || gd_mat_frame == RHost().Frame().dwFrame)
        return;
    gd_mat_frame = RHost().Frame().dwFrame;
    bool dirty = false;
    u32 missing = 0;
    for (GdTex& t : gd_textures)
    {
        rhi::SRV* view = t.tex->get_SRView();
        if (view == t.view)
            continue;
        t.view = view;
        t.slot = view ? dg::bindless_texture_slot(view) : u32(-1);
        dirty = true;
    }
    if (!dirty)
        return;
    static xr_vector<dg::BindlessMaterial> table;
    table.assign(gd_mats.size(), dg::BindlessMaterial{});
    for (size_t i = 0; i < gd_mats.size(); ++i)
    {
        const GdMat& m = gd_mats[i];
        dg::BindlessMaterial& b = table[i];
        for (int k = 0; k < 7; ++k)
        {
            b.tex[k] = m.tex[k] == u32(-1) ? ~0u : gd_textures[m.tex[k]].slot;
            if (m.tex[k] != u32(-1) && b.tex[k] == ~0u)
                ++missing;
        }
        b.dt_scale = m.dt_scale;
        b.mtl = m.mtl;
        bool ready = true; // net889: все текстуры материала с видом - можно рисовать bindless
        for (int k = 0; k < 7; ++k)
            ready = ready && !(m.tex[k] != u32(-1) && b.tex[k] == ~0u);
        gd_mats[i].ready = ready;
    }
    dg::bindless_upload_materials(table.data(), u32(table.size()));
    const dg::BindlessStats st = dg::bindless_stats();
    if (st.uploads <= 5 || st.uploads % 50 == 0)
        Msg("* [GD2.3] material table uploaded: %u materials, %u texture slots, %u unresolved (upload #%llu)",
        u32(table.size()), st.slots, missing, st.uploads);
}
#endif

// net954 (FP6.2, far_plan.md §2c): дальний террейн. Карта высот и цвета земли уровня (B3_HEIGHTMAP, net952/953) ->
// сетка от центра уровня до края + 3 км: внутри уровня шаг 32 м, снаружи растёт в 1,2 раза. Внутри - под землёй
// (минимум карты в окрестности узла - 3 м: настоящий террейн её закрывает), за краем - высота края (пустые клетки
// заполнены ближайшей землёй) + холмы шумом, растущие с расстоянием; цвет края уходит в средний цвет земли
namespace
{
float horizon_hash(int x, int z)
{
    u32 h = u32(x) * 374761393u + u32(z) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFFu) / 65535.f;
}
float horizon_value(float x, float z)
{
    const int ix = int(std::floor(x)), iz = int(std::floor(z));
    const float fx = x - float(ix), fz = z - float(iz);
    const float sx = fx * fx * (3.f - 2.f * fx), sz = fz * fz * (3.f - 2.f * fz);
    const float a = horizon_hash(ix, iz), b = horizon_hash(ix + 1, iz), c = horizon_hash(ix, iz + 1), d = horizon_hash(ix + 1, iz + 1);
    return a + (b - a) * sx + (c - a) * sz + (a - b - c + d) * sx * sz;
}
float horizon_fbm(float x, float z)
{
    return 0.55f * horizon_value(x / 600.f, z / 600.f) + 0.30f * horizon_value(x / 230.f + 17.f, z / 230.f - 9.f) +
        0.15f * horizon_value(x / 95.f - 31.f, z / 95.f + 5.f);
}
} // namespace

void CRender::LoadHorizon()
{
    far_trees.clear(); // net958
    namespace xa = xray::assets;
    string_path fn;
    if (!FS.exist(fn, "$level$", "level.b3"))
        return;
    IReader* F = FS.r_open(fn);
    if (!F)
        return;
    xa::B3Header header{};
    xa::B3Heightmap hm{};
    xr_vector<u16> hq;
    xr_vector<u32> col;
    bool ok = F->find_chunk(xa::B3_HEADER) >= sizeof(header);
    if (ok)
    {
        F->r(&header, sizeof(header));
        ok = header.version == xa::b3_version;
    }
    if (ok && F->find_chunk(xa::B3_HEIGHTMAP) >= sizeof(hm))
    {
        F->r(&hm, sizeof(hm));
        const size_t n = size_t(hm.w) * hm.h;
        ok = hm.w > 1 && hm.h > 1 && hm.w <= 4096 && hm.h <= 4096 && hm.cell > 0.f && hm.covered;
        if (ok)
        {
            hq.resize(n);
            col.resize(n);
            F->r(hq.data(), u32(n * 2));
            F->r(col.data(), u32(n * 4));
        }
    }
    else
        ok = false;
    FS.r_close(F);
    if (!ok)
    {
        Msg("~ [FP6.2] level.b3 without heightmap - no horizon (xrAssetsBuild -all <gamedata>)");
        return;
    }
    CTimer timer;
    timer.Start();
    const int W = int(hm.w), H = int(hm.h);
    const size_t N = size_t(W) * H;
    // 1. Высоты и цвет; пустые клетки - ближайшей землёй (обход в ширину), расстояние до земли - в клетках
    xr_vector<float> hgt(N, 0.f);
    xr_vector<u32> clr(N, 0u), dist(N, u32(-1));
    xr_vector<int> queue;
    queue.reserve(N);
    double avg[3]{};
    u32 avg_n = 0;
    for (size_t c = 0; c < N; ++c)
        if (hq[c] != 0xFFFF)
        {
            hgt[c] = hm.hmin + float(hq[c]) / 65534.f * (hm.hmax - hm.hmin);
            clr[c] = col[c];
            dist[c] = 0;
            queue.push_back(int(c));
            avg[0] += col[c] & 0xFF;
            avg[1] += (col[c] >> 8) & 0xFF;
            avg[2] += (col[c] >> 16) & 0xFF;
            ++avg_n;
        }
    for (size_t q = 0; q < queue.size(); ++q)
    {
        const int c = queue[q], x = c % W, z = c / W;
        const int nb[4][2] = {{x - 1, z}, {x + 1, z}, {x, z - 1}, {x, z + 1}};
        for (const auto& p : nb)
        {
            if (p[0] < 0 || p[1] < 0 || p[0] >= W || p[1] >= H)
                continue;
            const int k = p[1] * W + p[0];
            if (dist[k] != u32(-1))
                continue;
            dist[k] = dist[c] + 1;
            hgt[k] = hgt[c];
            clr[k] = clr[c];
            queue.push_back(k);
        }
    }
    // net956: внешнее - пустые клетки, связанные с краем карты (за краем земли уровня); пустые внутри (пруды, дома,
    // дороги не террейном) - не внешние, там кольца нет. Расстояние до внешнего - в клетках (у края земли - полоса)
    xr_vector<u8> outer(N, 0);
    xr_vector<u32> dist_out(N, u32(-1));
    queue.clear();
    for (int z = 0; z < H; ++z)
        for (int x = 0; x < W; ++x)
        {
            const size_t c = size_t(z) * W + x;
            if ((x == 0 || z == 0 || x == W - 1 || z == H - 1) && hq[c] == 0xFFFF)
            {
                outer[c] = 1;
                queue.push_back(int(c));
            }
        }
    for (size_t q = 0; q < queue.size(); ++q) // заливка внешнего по пустым клеткам
    {
        const int c = queue[q], x = c % W, z = c / W;
        const int nb[4][2] = {{x - 1, z}, {x + 1, z}, {x, z - 1}, {x, z + 1}};
        for (const auto& p : nb)
        {
            if (p[0] < 0 || p[1] < 0 || p[0] >= W || p[1] >= H)
                continue;
            const int k = p[1] * W + p[0];
            if (outer[k] || hq[k] != 0xFFFF)
                continue;
            outer[k] = 1;
            queue.push_back(k);
        }
    }
    queue.clear();
    for (size_t c = 0; c < N; ++c)
        if (outer[c])
        {
            dist_out[c] = 0;
            queue.push_back(int(c));
        }
    for (int z = 0; z < H; ++z) // край карты - тоже край земли
        for (int x = 0; x < W; ++x)
        {
            const size_t c = size_t(z) * W + x;
            if ((x == 0 || z == 0 || x == W - 1 || z == H - 1) && dist_out[c] == u32(-1))
            {
                dist_out[c] = 1;
                queue.push_back(int(c));
            }
        }
    for (size_t q = 0; q < queue.size(); ++q)
    {
        const int c = queue[q], x = c % W, z = c / W;
        const int nb[4][2] = {{x - 1, z}, {x + 1, z}, {x, z - 1}, {x, z + 1}};
        for (const auto& p : nb)
        {
            if (p[0] < 0 || p[1] < 0 || p[0] >= W || p[1] >= H)
                continue;
            const int k = p[1] * W + p[0];
            if (dist_out[k] != u32(-1))
                continue;
            dist_out[k] = dist_out[c] + 1;
            queue.push_back(k);
        }
    }
    const float avg_c[3] = {float(avg[0] / avg_n), float(avg[1] / avg_n), float(avg[2] / avg_n)};
    const float x0 = hm.x0, z0 = hm.z0, x1 = hm.x0 + hm.cell * W, z1 = hm.z0 + hm.cell * H;
    const auto cell_of = [&](float x, float z, int& cx, int& cz) {
        cx = std::clamp(int((x - x0) / hm.cell), 0, W - 1);
        cz = std::clamp(int((z - z0) / hm.cell), 0, H - 1);
    };
    // 2. Узлы по осям: внутри карты шаг 8 м (у края земли кольцо должно лечь вплотную), снаружи растёт в 1,25 раза
    const auto axis = [](float a0, float a1, xr_vector<float>& out) {
        constexpr float ext = 3000.f;
        xr_vector<float> left;
        for (float s = 8.f, a = a0; a0 - a < ext;)
        {
            s *= 1.25f;
            a -= s;
            left.push_back(a);
        }
        out.assign(left.rbegin(), left.rend());
        for (float a = a0; a < a1; a += 8.f)
            out.push_back(a);
        out.push_back(a1);
        for (float s = 8.f, a = a1; a - a1 < ext;)
        {
            s *= 1.25f;
            a += s;
            out.push_back(a);
        }
    };
    xr_vector<float> ax, az;
    axis(x0, x1, ax);
    axis(z0, z1, az);
    const int NX = int(ax.size()), NZ = int(az.size());
    if (size_t(NX) * NZ > 65000)
    {
        Msg("! [FP6.2] horizon grid too large (%d x %d)", NX, NZ);
        return;
    }
    struct V
    {
        Fvector p;
        u32 color;
        Fvector2 t;
    };
    static_assert(sizeof(V) == 24, "F_LIT");
    xr_vector<V> verts(size_t(NX) * NZ);
    xr_vector<u8> show(size_t(NX) * NZ, 0); // узел у края земли или за ним - треугольники с ним рисуются
    constexpr float kBand = 24.f; // м внутрь земли от края: кольцо под краем (стык), глубже - не рисуется
    for (int j = 0; j < NZ; ++j)
        for (int i = 0; i < NX; ++i)
        {
            const float x = ax[i], z = az[j];
            const float dx = std::max({x0 - x, 0.f, x - x1}), dz = std::max({z0 - z, 0.f, z - z1});
            const float d_box = _sqrt(dx * dx + dz * dz);
            int cx, cz;
            cell_of(x, z, cx, cz);
            const size_t c = size_t(cz) * W + cx;
            // расстояние за краем земли: внутри карты - до ближайшей земли (внешние клетки), снаружи - плюс до карты
            const bool out_cell = outer[c] != 0;
            const float d = (out_cell ? float(dist[c]) * hm.cell : 0.f) + d_box;
            const float inner = out_cell || d_box > 0.f ? 0.f : float(dist_out[c]) * hm.cell; // м внутрь от края
            float h;
            if (d > 0.f)
            {
                // за краем: высота края + холмы (полные к 400 м) + подъём к горизонту (70 м к 2 км)
                const float t = std::min(d / 400.f, 1.f), u = std::min(d / 2000.f, 1.f);
                h = hgt[c] - 0.3f + 45.f * t * t * (3.f - 2.f * t) * horizon_fbm(x, z) + 70.f * u * u * (3.f - 2.f * u);
            }
            else
            {
                // земля уровня: минимум в 8 м - 0,3 м (треугольники между узлами не выше земли)
                float hmin_r = hgt[c];
                for (int zz = std::max(0, cz - 2); zz <= std::min(H - 1, cz + 2); ++zz)
                    for (int xx = std::max(0, cx - 2); xx <= std::min(W - 1, cx + 2); ++xx)
                        hmin_r = std::min(hmin_r, hgt[size_t(zz) * W + xx]);
                h = hmin_r - 0.3f - std::max(inner - kBand, 0.f) * 0.2f;
            }
            show[size_t(j) * NX + i] = d > 0.f || inner <= kBand;
            const float k = std::min(d / 800.f, 1.f);
            const u32 e = clr[c];
            float rgb[3] = {float(e & 0xFF), float((e >> 8) & 0xFF), float((e >> 16) & 0xFF)};
            const float shade = 0.85f + 0.3f * horizon_value(x / 150.f, z / 150.f);
            for (int a2 = 0; a2 < 3; ++a2)
            {
                const float mixed = (rgb[a2] + (avg_c[a2] - rgb[a2]) * k) * (d > 0.f ? shade : 1.f);
                rgb[a2] = std::clamp(mixed + (rgb[a2] - mixed) * (1.f - std::min(d / 100.f, 1.f)), 0.f, 255.f);
            }
            V& v = verts[size_t(j) * NX + i];
            v.p.set(x, h, z);
            v.color = color_rgba(u32(rgb[0]), u32(rgb[1]), u32(rgb[2]), 255);
            v.t.set(0.f, 0.f);
        }
    // 3. Нормали - по соседним узлам (xz нормали - в uv, y >= 0)
    for (int j = 0; j < NZ; ++j)
        for (int i = 0; i < NX; ++i)
        {
            const V& l = verts[size_t(j) * NX + std::max(i - 1, 0)];
            const V& r = verts[size_t(j) * NX + std::min(i + 1, NX - 1)];
            const V& b = verts[size_t(std::max(j - 1, 0)) * NX + i];
            const V& f = verts[size_t(std::min(j + 1, NZ - 1)) * NX + i];
            Fvector tx, tz, n;
            tx.sub(r.p, l.p);
            tz.sub(f.p, b.p);
            n.crossproduct(tz, tx);
            n.normalize_safe();
            if (n.y < 0.f)
                n.invert();
            verts[size_t(j) * NX + i].t.set(n.x, n.z);
        }
    // net958 (FP6.3): дальний лес - точки за краем земли (10 м .. 1,2 км), сетка 22 м с разбросом, пятнами по шуму;
    // основание - высота кольца (билинейно по узлам)
    far_trees.clear();
    {
        const auto node_h = [&](float x, float z) {
            const int i0 = int(std::upper_bound(ax.begin(), ax.end(), x) - ax.begin()) - 1;
            const int j0 = int(std::upper_bound(az.begin(), az.end(), z) - az.begin()) - 1;
            const int i1 = std::clamp(i0, 0, NX - 2), j1 = std::clamp(j0, 0, NZ - 2);
            const float fx = std::clamp((x - ax[i1]) / (ax[i1 + 1] - ax[i1]), 0.f, 1.f);
            const float fz = std::clamp((z - az[j1]) / (az[j1 + 1] - az[j1]), 0.f, 1.f);
            const float h00 = verts[size_t(j1) * NX + i1].p.y, h10 = verts[size_t(j1) * NX + i1 + 1].p.y;
            const float h01 = verts[size_t(j1 + 1) * NX + i1].p.y, h11 = verts[size_t(j1 + 1) * NX + i1 + 1].p.y;
            return (h00 * (1.f - fx) + h10 * fx) * (1.f - fz) + (h01 * (1.f - fx) + h11 * fx) * fz;
        };
        constexpr float step = 22.f, reach = 1200.f;
        for (float z = z0 - reach; z <= z1 + reach; z += step)
            for (float x = x0 - reach; x <= x1 + reach; x += step)
            {
                const int gx = int(std::floor(x / step)), gz = int(std::floor(z / step));
                const float px = x + (horizon_hash(gx, gz) - 0.5f) * step, pz = z + (horizon_hash(gz + 7, gx - 3) - 0.5f) * step;
                const float dx = std::max({x0 - px, 0.f, px - x1}), dz = std::max({z0 - pz, 0.f, pz - z1});
                const float d_box = _sqrt(dx * dx + dz * dz);
                int cx, cz;
                cell_of(px, pz, cx, cz);
                const size_t c = size_t(cz) * W + cx;
                const float d = (outer[c] ? float(dist[c]) * hm.cell : 0.f) + d_box;
                if (d < 10.f || d > reach)
                    continue;
                // пятна леса: шум 350 м, у края реже (не закрывать стык), дальше гуще
                const float mask = horizon_value(px / 350.f + 3.f, pz / 350.f - 11.f) * 0.75f + horizon_value(px / 90.f, pz / 90.f) * 0.25f;
                const float need = 0.62f - 0.12f * std::min(d / 600.f, 1.f);
                if (mask < need || horizon_hash(gx * 3 + 1, gz * 5 + 2) > 0.85f)
                    continue;
                FarTree t;
                t.p.set(px, node_h(px, pz) - 0.2f, pz);
                t.yaw = horizon_hash(gx + 101, gz - 57) * PI_MUL_2;
                t.scale = 0.8f + 0.45f * horizon_hash(gx - 13, gz + 29);
                t.pick = horizon_hash(gx + 7, gz + 77);
                far_trees.push_back(t);
            }
    }
    xr_vector<u16> idx;
    idx.reserve(size_t(NX - 1) * (NZ - 1) * 6);
    for (int j = 0; j + 1 < NZ; ++j)
        for (int i = 0; i + 1 < NX; ++i)
        {
            const u16 a = u16(j * NX + i), b = u16(a + 1), c = u16(a + NX), d = u16(c + 1);
            if (!show[a] && !show[b] && !show[c] && !show[d]) // net956: глубоко под землёй уровня - не нужен
                continue;
            // обход - как у террейна (лицом вверх при отсечении CCW)
            idx.insert(idx.end(), {a, c, b, b, c, d});
        }
    horizon_vb.Create(verts.size() * sizeof(V));
    std::memcpy(horizon_vb.Map(), verts.data(), verts.size() * sizeof(V));
    horizon_vb.Unmap(true);
    horizon_ib.Create(idx.size() * sizeof(u16));
    std::memcpy(horizon_ib.Map(), idx.data(), idx.size() * sizeof(u16));
    horizon_ib.Unmap(true);
    horizon_geom.create(FVF::F_LIT, horizon_vb, horizon_ib);
    horizon_verts = u32(verts.size());
    horizon_tris = u32(idx.size() / 3);
    Msg("* [FP6.2] horizon: %d x %d nodes (%u tris, net956 - only at the outer edge of ground), level %.0f x %.0f m + 3 km, heightmap %d x %d (ground %u), %.1f ms",
        NX, NZ, horizon_tris, x1 - x0, z1 - z0, W, H, hm.covered, timer.GetElapsed_sec() * 1000.f);
}

// net949 (FP5.2, far_plan.md §2b): LOD статики из level.b3 (чанки 12, 13; xrAssetsBuild net948) - окна индексов поверх
// вершин видимого level.geom; пул - один буфер индексов. Видимый, чьё окно не сошлось с записью, - без LOD
void CRender::LoadLods()
{
    namespace xa = xray::assets;
    lod_of.clear();
    string_path fn;
    if (!FS.exist(fn, "$level$", "level.b3"))
        return;
    IReader* F = FS.r_open(fn);
    if (!F)
        return;
    xa::B3Header header{};
    xr_vector<xa::B3LodVisual> records;
    xr_vector<u16> indices;
    bool ok = F->find_chunk(xa::B3_HEADER) >= sizeof(header);
    if (ok)
    {
        F->r(&header, sizeof(header));
        ok = header.version == xa::b3_version;
    }
    if (ok && F->find_chunk(xa::B3_LOD_VISUALS))
    {
        records.resize(F->r_u32());
        F->r(records.data(), u32(records.size() * sizeof(xa::B3LodVisual)));
    }
    if (ok && F->find_chunk(xa::B3_LOD_INDICES))
    {
        indices.resize(F->r_u32());
        F->r(indices.data(), u32(indices.size() * sizeof(u16)));
    }
    FS.r_close(F);
    if (!ok || records.empty() || indices.empty())
    {
        Msg("~ [FP5.2] level.b3 without static LOD - rebuild it (xrAssetsBuild -all <gamedata>)");
        return;
    }
    lodIB.resize(1);
    lodIB[0].Create(indices.size() * sizeof(u16));
    std::memcpy(lodIB[0].Map(), indices.data(), indices.size() * sizeof(u16));
    lodIB[0].Unmap(true);
    u32 attached = 0, differs = 0;
    u64 tris[4]{};
    for (const xa::B3LodVisual& r : records)
    {
        if (r.visual >= Visuals.size() || !r.levels || r.levels > xa::b3_lod_levels || r.vb >= nVBref.size() ||
            r.ib >= nIBref.size())
        {
            ++differs;
            continue;
        }
        dxRender_Visual* v = Visuals[r.visual];
        if (!v || v->Type != MT_NORMAL)
        {
            ++differs;
            continue;
        }
        Fvisual* fv = static_cast<Fvisual*>(v);
        const bool same = fv->p_rm_Vertices == getVB(r.vb) && fv->p_rm_Indices == getIB(r.ib) &&
            fv->vBase == r.vbase + getVB_Offset(r.vb) && fv->iBase == r.ibase + getIB_Offset(r.ib) &&
            fv->dwPrimitives * 3 == r.icount && fv->vCount == r.vcount;
        bool in_pool = true;
        for (u32 l = 0; l < r.levels; ++l)
            in_pool = in_pool && u64(r.lod[l].offset) + r.lod[l].count <= indices.size() && r.lod[l].count >= 3;
        if (!same || !in_pool)
        {
            ++differs;
            continue;
        }
        LodInfo& L = lod_of[v];
        L.levels = r.levels;
        for (u32 l = 0; l < r.levels; ++l)
        {
            L.first[l] = r.lod[l].offset;
            L.count[l] = r.lod[l].count;
            L.error[l] = r.lod[l].error;
            tris[l + 1] += r.lod[l].count / 3;
        }
        L.geom.create(getVB_Format(r.vb), *getVB(r.vb), lodIB[0]);
        tris[0] += r.icount / 3;
        ++attached;
    }
    Msg("* [FP5.2] level.b3: static LOD for %u visuals (%u skipped - level differs), tris %llu -> %llu / %llu / %llu",
        attached, differs, (unsigned long long)tris[0], (unsigned long long)tris[1], (unsigned long long)tris[2],
        (unsigned long long)tris[3]);
}

#ifdef XR_RENDER_DG
namespace
{
// net1095 (VG5): свободные участки пула (смещение, длина), по возрастанию смещения; слияние соседних при освобождении
struct VgRanges
{
    xr_vector<std::pair<u32, u32>> r;
    void init(u32 cap)
    {
        r.clear();
        if (cap)
            r.emplace_back(0u, cap);
    }
    bool alloc(u32 len, u32& off)
    {
        for (size_t i = 0; i < r.size(); ++i)
            if (r[i].second >= len)
            {
                off = r[i].first;
                r[i].first += len;
                r[i].second -= len;
                if (!r[i].second)
                    r.erase(r.begin() + i);
                return true;
            }
        return false;
    }
    void release(u32 off, u32 len)
    {
        size_t i = 0;
        while (i < r.size() && r[i].first < off)
            ++i;
        r.insert(r.begin() + i, std::make_pair(off, len));
        if (i + 1 < r.size() && r[i].first + r[i].second == r[i + 1].first)
        {
            r[i].second += r[i + 1].second;
            r.erase(r.begin() + i + 1);
        }
        if (i > 0 && r[i - 1].first + r[i - 1].second == r[i].first)
        {
            r[i - 1].second += r[i].second;
            r.erase(r.begin() + i);
        }
    }
};

int vg_seek(FILE* f, u64 pos)
{
#ifdef _WIN32
    return _fseeki64(f, static_cast<long long>(pos), SEEK_SET);
#else
    return fseeko(f, static_cast<off_t>(pos), SEEK_SET);
#endif
}

struct VgLoaded
{
    u32 page{};
    xr_vector<u8> data; // пусто - не прочиталась
};

constexpr u32 kVgEvictAge = 12; // кадров без использования до вытеснения (запросы GPU приходят с задержкой)
} // namespace

struct CRender::VgStream
{
    xray::assets::VgHeader header{};
    xray::assets::VgInfo2 info{};
    xr_vector<xray::assets::VgPage> pages;
    xr_vector<u32> group_page;
    xr_vector<u32> loc;                 // по 4 u32 на кластер - копия GPU-таблицы g_vg_loc
    xr_vector<u32> par_first, par_list; // страница -> кластеры, чьи дети лежат на ней
    xr_vector<u32> page_pool;           // страница -> группа вершин (~0u - запись без видимого, страница не нужна)
    struct Rt
    {
        u32 state{}; // 0 - нет, 1 - читается, 2 - в памяти
        u32 vb{}, ib{}, ilen{};
        u32 stamp{};
        u32 child_res{}; // страниц детей в памяти (с такой страницей вытеснять нельзя)
        u32 at{};        // место в resident
    };
    xr_vector<Rt> rt;
    xr_vector<u32> resident; // не корневые страницы в памяти
    xr_vector<VgRanges> vfree;
    xr_vector<u32> vstride;
    VgRanges ifree;
    xr_vector<u32> dirty; // кластеры, у которых loc изменился с прошлой отправки
    string_path file{};
    u64 data_abs{};
    u32 frame{};
    u32 in_flight{};
    struct
    {
        u64 loads{}, evicts{}, dropped{}, requests{}, failed{}, bytes{};
    } st{}, last{};
    u32 log_frame{};
    // поток чтения: страницы читаются по смещению в файле (мимо FS - 1 ГБ файл целиком не нужен)
    std::thread th;
    std::mutex m;
    std::condition_variable cv;
    std::deque<u32> todo;
    xr_vector<VgLoaded> done;
    bool quit{};

    void run()
    {
        FILE* f = std::fopen(file, "rb");
        for (;;)
        {
            u32 p;
            {
                std::unique_lock lock(m);
                cv.wait(lock, [&] { return quit || !todo.empty(); });
                if (quit)
                    break;
                p = todo.front();
                todo.pop_front();
            }
            VgLoaded L;
            L.page = p;
            const xray::assets::VgPage& pg = pages[p];
            if (f && vg_seek(f, data_abs + pg.offset) == 0)
            {
                L.data.resize(pg.bytes);
                if (std::fread(L.data.data(), 1, pg.bytes, f) != pg.bytes)
                    L.data.clear();
            }
            std::lock_guard lock(m);
            done.push_back(std::move(L));
        }
        if (f)
            std::fclose(f);
    }
    void stop()
    {
        {
            std::lock_guard lock(m);
            quit = true;
        }
        cv.notify_all();
        if (th.joinable())
            th.join();
    }
    void touch(u32 c) { dirty.push_back(c); }
};
#endif

void CRender::UnloadVg()
{
#ifdef XR_RENDER_DG
    if (vg_stream)
    {
        vg_stream->stop();
        xr_delete(vg_stream);
        dg::vg_stream_release();
    }
    dg::gi_release(); // net1098
#endif
    vg_of.clear();
    vg_geom.clear();
    for (auto& b : vgVB)
        if (b.IsValid())
            b.Release();
    vgVB.clear();
    for (auto& b : vgIB)
        if (b.IsValid())
            b.Release();
    vgIB.clear();
    vg_records.clear();
    vg_record_group.clear();
    vg_b3.clear();
    vg_clusters.clear();
}

#ifdef XR_RENDER_DG
// net1095 (VG5): страница в память пулов: вершины и индексы - участками буферов, loc кластеров страницы и флаги детей у
// родителей. false - не хватило места (нечего вытеснять) или страница не годится
bool CRender::VgPageIn(u32 P, const u8* blob)
{
    namespace xa = xray::assets;
    VgStream& S = *vg_stream;
    const xa::VgPage& pg = S.pages[P];
    const u32 g = S.page_pool[P];
    if (g == u32(-1) || !blob)
        return false;
    const u32 stride = S.vstride[g];
    const u32 vbytes = (pg.vertex_count * stride + 3u) & ~3u;
    const u32 ilen = (pg.index_count + 1u) & ~1u;
    u32 vb = 0, ib = 0;
    while (!S.vfree[g].alloc(pg.vertex_count, vb))
        if (!VgEvict(g))
            return false;
    while (!S.ifree.alloc(ilen, ib))
        if (!VgEvict(u32(-1)))
        {
            S.vfree[g].release(vb, pg.vertex_count);
            return false;
        }
    VertexBufferHandle vh = vgVB[g];
    IndexBufferHandle ih = vgIB[0];
    if (!dg::vg_pool_update(vh, vb * stride, vbytes, blob) || !dg::vg_pool_update(ih, ib * 2u, ilen * 2u, blob + vbytes))
    {
        S.vfree[g].release(vb, pg.vertex_count);
        S.ifree.release(ib, ilen);
        return false;
    }
    VgStream::Rt& rt = S.rt[P];
    rt.state = 2;
    rt.vb = vb;
    rt.ib = ib;
    rt.ilen = ilen;
    rt.stamp = S.frame;
    for (u32 c = pg.first_cluster; c < pg.first_cluster + pg.cluster_count; ++c)
    {
        const xa::VgPageCluster& cl = vg_b3[c];
        const bool ref = cl.group_in != xa::vg_no_group && S.rt[S.group_page[cl.group_in]].state == 2;
        u32* L = &S.loc[size_t(c) * 4];
        L[0] = ib + cl.first_index;
        L[1] = vb;
        L[2] = 1u | (P << 2) | (ref ? 2u : 0u);
        L[3] = cl.group_in;
        S.touch(c);
    }
    for (u32 k = S.par_first[P]; k < S.par_first[P + 1]; ++k)
    {
        const u32 X = S.par_list[k];
        S.loc[size_t(X) * 4 + 2] |= 2u;
        S.touch(X);
        ++S.rt[vg_b3[X].page].child_res;
    }
    if (!(pg.flags & xa::vg_page_root))
    {
        rt.at = u32(S.resident.size());
        S.resident.push_back(P);
    }
    return true;
}

void CRender::VgPageOut(u32 P)
{
    namespace xa = xray::assets;
    VgStream& S = *vg_stream;
    const xa::VgPage& pg = S.pages[P];
    VgStream::Rt& rt = S.rt[P];
    for (u32 c = pg.first_cluster; c < pg.first_cluster + pg.cluster_count; ++c)
    {
        S.loc[size_t(c) * 4 + 2] &= ~1u;
        S.touch(c);
    }
    for (u32 k = S.par_first[P]; k < S.par_first[P + 1]; ++k)
    {
        const u32 X = S.par_list[k];
        S.loc[size_t(X) * 4 + 2] &= ~2u;
        S.touch(X);
        --S.rt[vg_b3[X].page].child_res;
    }
    S.vfree[S.page_pool[P]].release(rt.vb, pg.vertex_count);
    S.ifree.release(rt.ib, rt.ilen);
    if (!(pg.flags & xa::vg_page_root))
    {
        const u32 last = S.resident.back();
        S.resident[rt.at] = last;
        S.rt[last].at = rt.at;
        S.resident.pop_back();
    }
    rt.state = 0;
    ++S.st.evicts;
}

// вытесняет давнейшую страницу группы вершин (~0u - любой группы), у которой нет детей в памяти; false - некого
bool CRender::VgEvict(u32 group)
{
    VgStream& S = *vg_stream;
    u32 best = u32(-1), best_stamp = u32(-1);
    for (u32 P : S.resident)
    {
        const VgStream::Rt& rt = S.rt[P];
        if (rt.child_res || S.frame - rt.stamp < kVgEvictAge || (group != u32(-1) && S.page_pool[P] != group))
            continue;
        if (rt.stamp < best_stamp)
        {
            best = P;
            best_stamp = rt.stamp;
        }
    }
    if (best == u32(-1))
        return false;
    VgPageOut(best);
    return true;
}

void CRender::VgStreamFrame()
{
    if (!vg_stream)
        return;
    VgStream& S = *vg_stream;
    ++S.frame;
    xr_vector<VgLoaded> done;
    {
        std::lock_guard lock(S.m);
        done.swap(S.done);
    }
    for (VgLoaded& L : done)
    {
        --S.in_flight;
        if (S.rt[L.page].state != 1)
            continue;
        S.rt[L.page].state = 0;
        // родитель мог выйти из памяти, пока страница читалась - дети без родителя не нужны
        bool parent_ok = S.par_first[L.page] == S.par_first[L.page + 1];
        for (u32 k = S.par_first[L.page]; !parent_ok && k < S.par_first[L.page + 1]; ++k)
            parent_ok = S.rt[vg_b3[S.par_list[k]].page].state == 2;
        if (!parent_ok || L.data.size() != S.pages[L.page].bytes)
        {
            ++S.st.dropped;
            continue;
        }
        if (!VgPageIn(L.page, L.data.data()))
        {
            ++S.st.failed;
            continue;
        }
        ++S.st.loads;
        S.st.bytes += L.data.size();
    }
    const unsigned* w = nullptr;
    unsigned gw = 0, pw = 0;
    if (dg::vg_stream_poll(w, gw, pw))
    {
        const u32 pages = u32(S.pages.size());
        for (u32 i = 0; i < pw; ++i)
            for (u32 bits = w[gw + i]; bits; bits &= bits - 1)
            {
                const u32 p = i * 32u + u32(std::countr_zero(bits));
                if (p < pages && S.rt[p].state == 2)
                    S.rt[p].stamp = S.frame;
            }
        u32 issued = 0;
        const u32 cap = u32(std::max(ps_dg_vg_pages, 1));
        for (u32 i = 0; i < gw; ++i)
            for (u32 bits = w[i]; bits; bits &= bits - 1)
            {
                const u32 g = i * 32u + u32(std::countr_zero(bits));
                if (g >= S.group_page.size())
                    continue;
                const u32 P = S.group_page[g];
                if (S.page_pool[P] == u32(-1) || S.rt[P].state != 0)
                    continue;
                ++S.st.requests;
                if (issued >= cap || S.in_flight >= 256)
                    continue;
                S.rt[P].state = 1;
                ++S.in_flight;
                ++issued;
                std::lock_guard lock(S.m);
                S.todo.push_back(P);
            }
        if (issued)
            S.cv.notify_one();
    }
    if (!S.dirty.empty())
    {
        std::sort(S.dirty.begin(), S.dirty.end());
        S.dirty.erase(std::unique(S.dirty.begin(), S.dirty.end()), S.dirty.end());
        size_t i = 0;
        while (i < S.dirty.size())
        {
            const u32 first = S.dirty[i];
            u32 last = first;
            ++i;
            while (i < S.dirty.size() && S.dirty[i] - last <= 8)
                last = S.dirty[i++];
            dg::vg_loc_update(first, last - first + 1, &S.loc[size_t(first) * 4]);
        }
        S.dirty.clear();
    }
    if (ps_dg_vg_log && S.frame - S.log_frame >= 300)
    {
        u32 resident = 0;
        for (const VgStream::Rt& r : S.rt)
            resident += r.state == 2;
        Msg("* [VG] stream: %u/%zu pages resident, +%llu loaded (%.1f MB), %llu evicted, %llu requests, %llu dropped, %llu no room, %u reading",
            resident, S.pages.size(), (unsigned long long)(S.st.loads - S.last.loads),
            double(S.st.bytes - S.last.bytes) / (1024.0 * 1024.0), (unsigned long long)(S.st.evicts - S.last.evicts),
            (unsigned long long)(S.st.requests - S.last.requests), (unsigned long long)(S.st.dropped - S.last.dropped),
            (unsigned long long)(S.st.failed - S.last.failed), S.in_flight);
        S.last = S.st;
        S.log_frame = S.frame;
    }
}
#endif

// net1085 (VG2a, gpu_driven_plan.md 3d): level.vg (xrAssetsBuild -vg_edge) - запечённая плотная сетка статики и кластеры
// с DAG. net1095 (VG5): файл версии 2 - страницы групп DAG; вершины и индексы страниц - в пулы по группам вершин
// (объявление вершины, шаг) и один пул индексов; корневые страницы грузятся сразу, остальные - по запросам GPU
// (бюджет dg_vg_mem, 0 - все страницы сразу). Запись без видимого или с другим числом треугольников (уровень
// пересобран) пропускается
void CRender::LoadVg()
{
#ifdef XR_RENDER_DG
    namespace xa = xray::assets;
    UnloadVg();
    if (!vg_active)
        return;
    CTimer timer;
    timer.Start();
    string_path fn;
    char name[32];
    if (ps_dg_vg == 1)
        xr_strcpy(name, "level.vg");
    else
        xr_sprintf(name, "level.vg_e%d", ps_dg_vg);
    if (!FS.exist(fn, "$level$", name))
        return;
    FILE* F = std::fopen(fn, "rb");
    if (!F)
        return;
    // чанки файла: заголовок, страницы (не читаются - только смещение), таблицы
    xr_vector<u8> info_raw, rec_raw, cl_raw, grp_raw, pg_raw;
    xa::VgHeader header{};
    bool has_header = false, has_info = false;
    u64 data_abs = 0, data_size = 0;
    xa::VgInfo2 info{};
    {
        u64 pos = 0;
        for (;;)
        {
            u32 hd[2];
            if (vg_seek(F, pos) != 0 || std::fread(hd, 4, 2, F) != 2)
                break;
            const u64 body = pos + 8;
            const auto take = [&](xr_vector<u8>& out) {
                out.resize(hd[1]);
                return std::fread(out.data(), 1, hd[1], F) == hd[1];
            };
            switch (hd[0])
            {
            case xa::VG_HEADER:
                has_header = hd[1] >= sizeof(header) && std::fread(&header, sizeof(header), 1, F) == 1;
                break;
            case xa::VG2_INFO:
                has_info = hd[1] == sizeof(info) && std::fread(&info, sizeof(info), 1, F) == 1;
                break;
            case xa::VG2_PAGE_DATA:
                data_abs = body;
                data_size = hd[1];
                break;
            case xa::VG_VISUALS:
                take(rec_raw);
                break;
            case xa::VG2_CLUSTERS:
                take(cl_raw);
                break;
            case xa::VG2_GROUPS:
                take(grp_raw);
                break;
            case xa::VG2_PAGES:
                take(pg_raw);
                break;
            default:
                break;
            }
            pos = body + hd[1];
        }
    }
    if (!has_header || header.magic != xa::vg_magic)
    {
        Msg("! [VG] %s: not a level.vg file - rebuild it (xrAssetsBuild -vg_edge <cm>)", name);
        std::fclose(F);
        vg_active = false;
        return;
    }
    if (header.version != xa::vg_version_paged)
    {
        Msg("! [VG] %s: version %u is old (streaming needs version %u) - rebuild it (xrAssetsBuild -vg_edge <cm>)", name,
            header.version, xa::vg_version_paged);
        std::fclose(F);
        vg_active = false;
        return;
    }
    const auto count_of = [](const xr_vector<u8>& raw, size_t element, const u8*& data) -> u32 {
        u32 n = 0;
        data = nullptr;
        if (raw.size() < 4)
            return 0;
        std::memcpy(&n, raw.data(), 4);
        if (4 + u64(n) * element != raw.size())
            return 0;
        data = raw.data() + 4;
        return n;
    };
    const u8 *p_rec = nullptr, *p_cl = nullptr, *p_grp = nullptr, *p_pg = nullptr;
    const u32 n_rec = count_of(rec_raw, sizeof(xa::VgVisual), p_rec);
    const u32 n_cl = count_of(cl_raw, sizeof(xa::VgPageCluster), p_cl);
    const u32 n_grp = count_of(grp_raw, 4, p_grp);
    const u32 n_pg = count_of(pg_raw, sizeof(xa::VgPage), p_pg);
    if (!has_info || !data_abs || !p_rec || !p_cl || !p_pg || !n_cl || !n_pg || info.clusters != n_cl || info.pages != n_pg ||
        info.groups != n_grp || info.page_data_bytes != data_size)
    {
        Msg("! [VG] %s: chunks missing or sizes do not match - rebuild it", name);
        std::fclose(F);
        vg_active = false;
        return;
    }
    // записи -> видимые; группы вершин по (объявление, шаг)
    vg_records.assign(reinterpret_cast<const xa::VgVisual*>(p_rec), reinterpret_cast<const xa::VgVisual*>(p_rec) + n_rec);
    vg_record_group.assign(n_rec, u32(-1));
    xr_vector<std::string> group_key;
    xr_vector<xr_vector<u32>> group_records;
    u32 matched = 0, no_visual = 0, differs = 0, bad_range = 0;
    for (u32 r = 0; r < n_rec; ++r)
    {
        const xa::VgVisual& rec = vg_records[r];
        if (rec.visual >= Visuals.size() || !Visuals[rec.visual] || rec.vb >= nVBref.size())
        {
            ++no_visual;
            continue;
        }
        dxRender_Visual* v = Visuals[rec.visual];
        if (v->Type != MT_NORMAL && v->Type != MT_PROGRESSIVE)
        {
            ++differs;
            continue;
        }
        const Fvisual* fv = static_cast<Fvisual*>(v);
        const VertexElement* decl = getVB_Format(rec.vb);
        if (!decl || GetDeclVertexSize(decl, 0) != rec.stride || (rec.stride & 3u) || (v->Type == MT_NORMAL && fv->dwPrimitives != rec.src_triangles) ||
            u64(rec.first_cluster) + rec.cluster_count > n_cl)
        {
            ++differs;
            continue;
        }
        std::string key(reinterpret_cast<const char*>(&rec.stride), 4);
        for (const VertexElement* e = decl; e->Stream != 0xFF; ++e)
            key.append(reinterpret_cast<const char*>(e), sizeof(VertexElement));
        u32 g = 0;
        for (; g < group_key.size(); ++g)
            if (group_key[g] == key)
                break;
        if (g == group_key.size())
        {
            group_key.push_back(key);
            group_records.emplace_back();
        }
        vg_record_group[r] = g;
        group_records[g].push_back(r);
        vg_of[v] = r;
        ++matched;
    }
    const u32 groups = u32(group_key.size());
    vg_b3.assign(reinterpret_cast<const xa::VgPageCluster*>(p_cl), reinterpret_cast<const xa::VgPageCluster*>(p_cl) + n_cl);

    vg_stream = xr_new<VgStream>();
    VgStream& S = *vg_stream;
    S.header = header;
    S.info = info;
    S.pages.assign(reinterpret_cast<const xa::VgPage*>(p_pg), reinterpret_cast<const xa::VgPage*>(p_pg) + n_pg);
    S.group_page.assign(reinterpret_cast<const u32*>(p_grp), reinterpret_cast<const u32*>(p_grp) + n_grp);
    S.data_abs = data_abs;
    xr_strcpy(S.file, fn);
    // страницы -> группы вершин; потребность пулов
    S.page_pool.assign(n_pg, u32(-1));
    S.rt.assign(n_pg, VgStream::Rt{});
    xr_vector<u64> vtx_all(groups, 0), vtx_root(groups, 0), idx_all(groups, 0);
    u64 idx_total = 0, idx_root = 0, roots_bytes = 0, all_bytes = 0;
    u32 root_pages = 0, used_pages = 0;
    bool pages_ok = true;
    for (u32 P = 0; P < n_pg && pages_ok; ++P)
    {
        const xa::VgPage& pg = S.pages[P];
        if (pg.record >= n_rec || u64(pg.first_cluster) + pg.cluster_count > n_cl || u64(pg.offset) + pg.bytes > data_size)
        {
            pages_ok = false;
            break;
        }
        const u32 g = vg_record_group[pg.record];
        if (g == u32(-1))
            continue;
        const u32 stride = vg_records[pg.record].stride;
        S.page_pool[P] = g;
        ++used_pages;
        const u64 il = (pg.index_count + 1u) & ~1u;
        vtx_all[g] += pg.vertex_count;
        idx_all[g] += il;
        idx_total += il;
        all_bytes += u64(pg.vertex_count) * stride + il * 2;
        if (pg.flags & xa::vg_page_root)
        {
            ++root_pages;
            vtx_root[g] += pg.vertex_count;
            idx_root += il;
            roots_bytes += u64(pg.vertex_count) * stride + il * 2;
        }
    }
    if (!pages_ok || !used_pages)
    {
        Msg("! [VG] %s: %s", name, pages_ok ? "no usable pages" : "page table out of range - rebuild it");
        std::fclose(F);
        UnloadVg();
        vg_active = false;
        return;
    }
    // кластеры -> таблица loc; parents страницы: кластеры, чьи дети лежат на странице
    S.loc.assign(size_t(n_cl) * 4, 0u);
    vg_clusters.assign(n_cl, VgCluster{0, 0, 0, u32(-1)});
    S.par_first.assign(size_t(n_pg) + 1, 0u);
    for (u32 c = 0; c < n_cl; ++c)
    {
        const xa::VgPageCluster& cl = vg_b3[c];
        if (cl.page >= n_pg || S.page_pool[cl.page] == u32(-1))
            continue;
        vg_clusters[c].index_count = cl.index_count;
        vg_clusters[c].record = cl.record;
        S.loc[size_t(c) * 4 + 2] = cl.page << 2;
        S.loc[size_t(c) * 4 + 3] = cl.group_in;
        if (cl.group_in != xa::vg_no_group && cl.group_in < n_grp && S.group_page[cl.group_in] < n_pg)
            ++S.par_first[S.group_page[cl.group_in] + 1];
        else if (cl.group_in != xa::vg_no_group)
            ++bad_range;
    }
    for (u32 P = 0; P < n_pg; ++P)
        S.par_first[P + 1] += S.par_first[P];
    if (bad_range)
    {
        Msg("! [VG] %s: %u cluster links point outside the group / page tables - rebuild it", name, bad_range);
        std::fclose(F);
        UnloadVg();
        vg_active = false;
        return;
    }
    S.par_list.assign(S.par_first[n_pg], 0u);
    {
        xr_vector<u32> fill(S.par_first.begin(), S.par_first.end() - 1);
        for (u32 c = 0; c < n_cl; ++c)
        {
            const xa::VgPageCluster& cl = vg_b3[c];
            if (cl.page >= n_pg || S.page_pool[cl.page] == u32(-1) || cl.group_in == xa::vg_no_group || cl.group_in >= n_grp ||
                S.group_page[cl.group_in] >= n_pg)
                continue;
            S.par_list[fill[S.group_page[cl.group_in]]++] = c;
        }
    }
    // размеры пулов: без бюджета - все страницы; с бюджетом - корни и доля остального, плюс запас на несколько страниц
    const u64 budget = u64(std::max(ps_dg_vg_mem, 0)) << 20;
    double share = 1.0;
    if (budget && budget < all_bytes)
        share = budget > roots_bytes ? double(budget - roots_bytes) / double(all_bytes - roots_bytes) : 0.0;
    const u64 slack_v = u64(info.max_page_vertices) * 4, slack_i = u64(info.max_page_indices) * 4;
    S.vfree.resize(groups);
    S.vstride.assign(groups, 0u);
    vgVB.resize(groups);
    vg_geom.resize(groups);
    u64 vertex_bytes = 0;
    for (u32 g = 0; g < groups; ++g)
    {
        S.vstride[g] = vg_records[group_records[g][0]].stride;
        u64 cap = share >= 1.0 ? vtx_all[g] : vtx_root[g] + u64(double(vtx_all[g] - vtx_root[g]) * share) + slack_v;
        cap = std::min(std::max<u64>(cap, 1), vtx_all[g] ? vtx_all[g] : 1);
        if (cap > 0xFFFFFFFFull / S.vstride[g])
            cap = 0xFFFFFFFFull / S.vstride[g];
        S.vfree[g].init(u32(cap));
        vgVB[g].Create(size_t(cap) * S.vstride[g]);
        vgVB[g].Map();
        vgVB[g].Unmap(true);
        vertex_bytes += cap * S.vstride[g];
    }
    u64 icap = share >= 1.0 ? idx_total : idx_root + u64(double(idx_total - idx_root) * share) + slack_i;
    icap = std::min(std::max<u64>(icap, 2), std::max<u64>(idx_total, 2));
    S.ifree.init(u32(icap));
    vgIB.resize(1);
    vgIB[0].Create(size_t(icap) * 2);
    vgIB[0].Map();
    vgIB[0].Unmap(true);
    for (u32 g = 0; g < groups; ++g)
        vg_geom[g].create(getVB_Format(vg_records[group_records[g][0]].vb), vgVB[g], vgIB[0]);
    // страницы, нужные сразу: корни; без бюджета - все
    u32 preloaded = 0, preload_failed = 0;
    {
        xr_vector<u8> blob;
        for (u32 P = 0; P < n_pg; ++P)
        {
            const xa::VgPage& pg = S.pages[P];
            if (S.page_pool[P] == u32(-1) || (!(pg.flags & xa::vg_page_root) && share < 1.0))
                continue;
            blob.resize(pg.bytes);
            if (vg_seek(F, data_abs + pg.offset) != 0 || std::fread(blob.data(), 1, pg.bytes, F) != pg.bytes || !VgPageIn(P, blob.data()))
            {
                ++preload_failed;
                continue;
            }
            ++preloaded;
        }
    }
    std::fclose(F);
    S.dirty.clear(); // loc уходит в GPU целиком при создании
    if (!preloaded || !dg::vg_stream_init(n_cl, n_grp, n_pg, S.loc.data()))
    {
        Msg("! [VG] %s: no resident pages or GPU stream not created", name);
        UnloadVg();
        vg_active = false;
        return;
    }
    S.th = std::thread([&S] { S.run(); });
    u32 clusters_used = 0;
    for (u32 c = 0; c < n_cl; ++c)
        clusters_used += vg_clusters[c].index_count != 0;
    Msg("* [VG] %s: edge %.1f cm, relief >= %.1f cm, formula %u; %u records (%u matched to visuals, %u without visual, %u differ), "
        "%u vertex groups, %u clusters (%u usable, %u bad links), %u pages (%u root = %.1f MB), %u groups; "
        "pools: vertices %.1f MB, indices %.1f MB of %.1f MB total (%s), %u pages preloaded%s, %.0f ms",
        name, header.edge_cm, header.relief_min_cm, header.formula_version, n_rec, matched, no_visual, differs, groups, n_cl,
        clusters_used, bad_range, n_pg, root_pages, double(roots_bytes) / (1024.0 * 1024.0), n_grp,
        double(vertex_bytes) / (1024.0 * 1024.0), double(icap * 2) / (1024.0 * 1024.0), double(all_bytes) / (1024.0 * 1024.0),
        share >= 1.0 ? "all resident" : "streaming", preloaded, preload_failed ? " (some failed)" : "", timer.GetElapsed_sec() * 1000.f);
    GiBuild(); // net1098
#endif
}

// net1098 (GI G1): сведения о статике из запечённых кластеров (level.vg) и ресурсы SDF-каскадов; построение SDF - G2
void CRender::GiBuild()
{
#ifdef XR_RENDER_DG
    if (ps_dg_gi <= 0 || vg_b3.empty())
        return;
    dg::GiGeometryStats st;
    st.instances = u32(vg_records.size());
    st.clusters = u32(vg_b3.size());
    for (int k = 0; k < 3; ++k)
    {
        st.aabb_min[k] = flt_max;
        st.aabb_max[k] = -flt_max;
    }
    for (const xray::assets::VgPageCluster& c : vg_b3)
    {
        const u64 tris = c.index_count / 3u;
        if (c.group_in == xray::assets::vg_no_group)
            st.leaf_triangles += tris;
        if (c.parent_error >= flt_max)
            st.root_triangles += tris;
        for (int k = 0; k < 3; ++k)
        {
            st.aabb_min[k] = std::min(st.aabb_min[k], c.sphere[k] - c.sphere[3]);
            st.aabb_max[k] = std::max(st.aabb_max[k], c.sphere[k] + c.sphere[3]);
        }
    }
    dg::GiConfig cfg;
    cfg.cascades = u32(ps_dg_gi_cascades);
    cfg.voxel = ps_dg_gi_voxel;
    cfg.scratch_mb = u32(ps_dg_gi_scratch);
    cfg.debug = ps_dg_gi_debug; // net1099
    dg::gi_init(cfg, st);
#endif
}

// net1099 (GI G2a): треугольники статики для построения SDF. Для каждого каскада - куб вокруг камеры (по шагу кирпича),
// срез DAG: кластер берётся, если его ошибка не больше половины вокселя, а у родителя - больше (мельче воксель - глубже срез).
// Страницы читаются из файла напрямую (листья не в памяти - стриминг VG5). Позиции вершин - float3 в начале вершины
void CRender::GiFrame()
{
#ifdef XR_RENDER_DG
    if (!dg::gi_active() || !vg_stream)
        return;
    const Fvector& cam = RHost().View().vCameraPosition;
    if (!gi_gathered)
    {
        gi_gathered = true;
        GiGather(cam, u32(-1));
        return;
    }
    // net1102: камера ушла от центра куба больше чем на четверть ребра - каскад собирается заново вокруг неё (по одному за кадр)
    for (u32 k = 0; k < dg::gi_cascade_count(); ++k)
    {
        float c[3];
        if (!dg::gi_cascade_center(k, c))
            continue;
        const float lim = dg::gi_cascade_extent(k) * 0.25f;
        if (fabsf(cam.x - c[0]) > lim || fabsf(cam.y - c[1]) > lim || fabsf(cam.z - c[2]) > lim)
        {
            GiGather(cam, k);
            return;
        }
    }
#endif
}

void CRender::GiGather(const Fvector& cam, u32 only)
{
#ifdef XR_RENDER_DG
    namespace xa = xray::assets;
    VgStream& S = *vg_stream;
    FILE* f = std::fopen(S.file, "rb");
    if (!f)
    {
        Msg("! [GI] cannot open %s", S.file);
        return;
    }
    xr_vector<u8> blob;
    xr_vector<float> tri;
    for (u32 k = 0; k < dg::gi_cascade_count(); ++k)
    {
        if (only != u32(-1) && k != only)
            continue;
        CTimer t;
        t.Start();
        const float voxel = dg::gi_cascade_voxel(k);
        const float half = dg::gi_cascade_extent(k) * 0.5f;
        const float step = voxel * float(dg::kGiBrickVoxels);
        const float c[3] = {floorf(cam.x / step) * step, floorf(cam.y / step) * step, floorf(cam.z / step) * step};
        const float cut = voxel * 0.5f;
        xr_vector<u32> sel;
        for (u32 i = 0; i < u32(vg_b3.size()); ++i)
        {
            const xa::VgPageCluster& cl = vg_b3[i];
            if (cl.error > cut || cl.parent_error <= cut)
                continue;
            const float r = half + cl.sphere[3];
            if (fabsf(cl.sphere[0] - c[0]) > r || fabsf(cl.sphere[1] - c[1]) > r || fabsf(cl.sphere[2] - c[2]) > r)
                continue;
            sel.push_back(i);
        }
        std::sort(sel.begin(), sel.end(), [&](u32 a, u32 b) { return vg_b3[a].page != vg_b3[b].page ? vg_b3[a].page < vg_b3[b].page : a < b; });
        tri.clear();
        u32 pages = 0, bad_pos = 0, bad_idx = 0;
        u64 tri_all = 0, bytes = 0;
        u32 cur = u32(-1);
        for (u32 ci : sel)
        {
            const xa::VgPageCluster& cl = vg_b3[ci];
            const xa::VgPage& pg = S.pages[cl.page];
            if (cl.page != cur)
            {
                cur = cl.page;
                blob.resize(pg.bytes);
                if (vg_seek(f, S.data_abs + pg.offset) != 0 || std::fread(blob.data(), 1, pg.bytes, f) != pg.bytes)
                {
                    blob.clear();
                    ++bad_idx;
                    continue;
                }
                ++pages;
                bytes += pg.bytes;
            }
            if (blob.empty())
                continue;
            const u32 stride = vg_records[pg.record].stride;
            const u32 vbytes = (pg.vertex_count * stride + 3u) & ~3u;
            const u16* idx = reinterpret_cast<const u16*>(blob.data() + vbytes);
            for (u32 t3 = 0; t3 + 2 < cl.index_count; t3 += 3)
            {
                const u16* ii = idx + cl.first_index + t3;
                if (ii[0] >= pg.vertex_count || ii[1] >= pg.vertex_count || ii[2] >= pg.vertex_count)
                {
                    ++bad_idx;
                    continue;
                }
                float v[9];
                for (int q = 0; q < 3; ++q)
                    std::memcpy(v + q * 3, blob.data() + size_t(ii[q]) * stride, 12);
                ++tri_all;
                if (t3 == 0)
                {
                    const float dx = v[0] - cl.sphere[0], dy = v[1] - cl.sphere[1], dz = v[2] - cl.sphere[2];
                    if (dx * dx + dy * dy + dz * dz > (cl.sphere[3] * 1.05f + 0.05f) * (cl.sphere[3] * 1.05f + 0.05f))
                        ++bad_pos;
                }
                bool out = false;
                for (int a = 0; a < 3 && !out; ++a)
                {
                    const float lo = std::min({v[a], v[3 + a], v[6 + a]}), hi = std::max({v[a], v[3 + a], v[6 + a]});
                    out = hi < c[a] - half || lo > c[a] + half;
                }
                if (!out)
                    tri.insert(tri.end(), v, v + 9);
            }
        }
        const u32 n = u32(tri.size() / 9);
        const bool ok = dg::gi_upload_triangles(k, tri.data(), n, c);
        Msg("* [GI] cascade %u (camera %.0f %.0f %.0f): voxel %.2f m, cube %.0f m at (%.0f %.0f %.0f), DAG cut error <= %.3f m: %zu clusters, %u pages read (%.1f MB), "
            "%llu triangles read, %u inside the cube (%.1f MB)%s; bad vertex %u, bad index %u; %.0f ms",
            k, cam.x, cam.y, cam.z, voxel, half * 2.f, c[0], c[1], c[2], cut, sel.size(), pages, double(bytes) / (1024.0 * 1024.0), (unsigned long long)tri_all, n,
            double(n) * 36.0 / (1024.0 * 1024.0), ok ? "" : " (NOT uploaded)", bad_pos, bad_idx, t.GetElapsed_sec() * 1000.0);
    }
    std::fclose(f);
    dg::gi_build(only); // net1099 (G2b/G2c): вокселизация и расстояния в атлас
#endif
}

// net379 (B3.2, doc/assets_plan.md): прокси статики из level.b3 (xrAssetsBuild) - свои индексы поверх
// вершин быстрого пути (level.geomx); тени солнца рисуют их на каскадах r2_sun_proxy. Нет файла, другая
// версия или окно видимого не сходится с записью (уровень пересобран, правка) - видимый как раньше.
void CRender::LoadProxies()
{
    namespace xa = xray::assets;
    string_path fn;
    if (!m_fast_geom_loaded || !FS.exist(fn, "$level$", "level.b3"))
    {
        Msg("~ [B3] no level.b3 - shadows draw full geometry (build it: xrAssetsBuild -all <gamedata>)"); // net393: -all
        return;
    }
    IReader* F = FS.r_open(fn);
    if (!F)
        return;
    xa::B3Header header{};
    xr_vector<xa::B3ProxyVisual> records;
    xr_vector<u16> indices;
    bool ok = F->find_chunk(xa::B3_HEADER) >= sizeof(header);
    if (ok)
    {
        F->r(&header, sizeof(header));
        ok = header.version == xa::b3_version;
        if (!ok)
            Msg("! [B3] level.b3 version %u, expected %u - rebuild it (xrAssetsBuild -all <gamedata>)", header.version, xa::b3_version);
    }
    if (ok && F->find_chunk(xa::B3_PROXY_VISUALS))
    {
        records.resize(F->r_u32());
        F->r(records.data(), u32(records.size() * sizeof(xa::B3ProxyVisual)));
    }
    if (ok && F->find_chunk(xa::B3_PROXY_INDICES))
    {
        indices.resize(F->r_u32());
        F->r(indices.data(), u32(indices.size() * sizeof(u16)));
    }
    FS.r_close(F);
    if (!ok || records.empty() || indices.empty())
        return;

    // один буфер индексов на все прокси уровня
    pIB.resize(1);
    pIB[0].Create(indices.size() * sizeof(u16));
    std::memcpy(pIB[0].Map(), indices.data(), indices.size() * sizeof(u16));
    pIB[0].Unmap(true);

    u32 attached = 0, differs = 0, other = 0;
    u64 tris_full = 0, tris_proxy = 0;
    for (const xa::B3ProxyVisual& r : records)
    {
        // пока - только быстрый путь (непрозрачная статика; альфа-тест - в B3.3 вместе с деревьями)
        if (r.source != xa::B3_SOURCE_GEOMX || r.visual >= Visuals.size() ||
            u64(r.proxy_offset) + r.proxy_count > indices.size())
        {
            ++other;
            continue;
        }
        dxRender_Visual* v = Visuals[r.visual];
        if (v->Type != MT_NORMAL && v->Type != MT_PROGRESSIVE)
        {
            ++differs;
            continue;
        }
        Fvisual* fv = static_cast<Fvisual*>(v);
        u32 w_ibase, w_icount, w_vcount;
        const bool same = fv->ProxyWindow(w_ibase, w_icount, w_vcount) &&
            r.vb < xVBref.size() && r.ib < xIBref.size() && // net883: страницы - база со смещением буфера
            fv->m_fast->p_rm_Vertices == getVB(r.vb, true) && fv->m_fast->p_rm_Indices == getIB(r.ib, true) &&
            fv->m_fast->vBase == r.vbase + getVB_Offset(r.vb, true) && w_ibase == r.ibase + getIB_Offset(r.ib, true) &&
            w_icount == r.icount && w_vcount == r.vcount;
        u16 max_index = 0;
        for (u32 k = 0; k < r.proxy_count; ++k)
            max_index = std::max(max_index, indices[r.proxy_offset + k]);
        if (!same || (r.proxy_count && max_index >= r.vcount))
        {
            ++differs;
            continue;
        }
        IRender_Mesh* m = xr_new<IRender_Mesh>();
        m->p_rm_Vertices = fv->m_fast->p_rm_Vertices;
        m->p_rm_Vertices->AddRef();
        m->p_rm_Indices = &pIB[0];
        m->p_rm_Indices->AddRef();
        m->vBase = r.vbase + getVB_Offset(r.vb, true); // net883
        m->vCount = r.vcount;
        m->iBase = r.proxy_offset;
        m->iCount = r.proxy_count;
        m->dwPrimitives = r.proxy_count / 3;
        m->rm_geom.create(getVB_Format(r.vb, true), *m->p_rm_Vertices, *m->p_rm_Indices);
        xr_delete(fv->m_proxy);
        fv->m_proxy = m;
        ++attached;
        tris_full += r.icount / 3;
        tris_proxy += r.proxy_count / 3;
    }
    Msg("* [B3] level.b3: proxy for %u visuals, shadow tris %llu -> %llu (%.0f%%); skipped %u (level differs), %u "
        "(not fast path); error %.3f m",
        attached, (unsigned long long)tris_full, (unsigned long long)tris_proxy, tris_full ? 100.0 * double(tris_proxy) / double(tris_full) : 0.0, differs,
        other, header.error);
    if (differs)
        Msg("! [B3] level.b3 is out of date for %u visuals - rebuild it (xrAssetsBuild -all <gamedata>; what else is stale: -check)", differs);
}

void CRender::LoadVisuals(IReader* fs)
{
    u32 index = 0;
    IReader* chunk = nullptr;

    ZoneScoped;

    while ((chunk = fs->open_chunk(index)) != 0)
    {
        ogf_header H;
        chunk->r_chunk_safe(OGF_HEADER, &H, sizeof(H));

        dxRender_Visual* visual = Models->Instance_Create(H.type);
        visual->Load(nullptr, chunk, 0);
        Visuals.push_back(visual);

        chunk->close();
        index++;
    }
}

void CRender::LoadLights(IReader* fs)
{
    ZoneScoped;
    // lights
    Lights.Load(fs);
    Lights.LoadHemi();
}

void CRender::LoadSectors(IReader* fs)
{
    ZoneScoped;

    // allocate memory for portals
    const u32 size = fs->find_chunk(fsL_PORTALS);
    R_ASSERT(0 == size % sizeof(CPortal::level_portal_data_t));

    const u32 portals_count = size / sizeof(CPortal::level_portal_data_t);
    xr_vector<CPortal::level_portal_data_t> portals_data{portals_count};

    // load sectors
    xr_vector<CSector::level_sector_data_t> sectors_data;

    float largest_sector_vol = 0.0f;
    IReader* S = fs->open_chunk(fsL_SECTORS);
    for (u32 i = 0;; i++)
    {
        IReader* P = S->open_chunk(i);
        if (!P)
            break;

        ZoneScopedN("Load sector");
        auto& sector_data = sectors_data.emplace_back();
        {
            u32 size = P->find_chunk(fsP_Portals);
            R_ASSERT(0 == (size & 1));
            u32 portals_in_sector = size / sizeof(u16);

            sector_data.portals_id.reserve(portals_in_sector);
            while (portals_in_sector)
            {
                const u16 ID = P->r_u16();
                sector_data.portals_id.emplace_back(ID);
                --portals_in_sector;
            }

            size = P->find_chunk(fsP_Root);
            R_ASSERT(size == 4);
            sector_data.root_id = P->r_u32();

            // Search for default sector - assume "default" or "outdoor" sector is the largest one
            // XXX: hack: need to know real outdoor sector
            auto* V = static_cast<dxRender_Visual*>(RImplementation.getVisual(sector_data.root_id));
            float vol = V->vis.box.getvolume();
            if (vol > largest_sector_vol)
            {
                largest_sector_vol = vol;
                largest_sector_id = static_cast<IRender_Sector::sector_id_t>(i);
            }
        }
        P->close();
    }
    S->close();

    // load portals
    if (portals_count)
    {
        static const bool use_cache = !strstr(Core.Params, "-no_cdb_cache");
        static const bool skip_crc32_check = strstr(Core.Params, "-skip_cdb_cache_crc32_check");

        ZoneScopedN("Load portals");

        // build portal model
        bool do_rebuild = true;
        const auto chunk_size = fs->find_chunk(fsL_PORTALS);

        rmPortals = xr_new<CDB::MODEL>();
        if (use_cache)
            rmPortals->set_model_crc32(crc32(fs->pointer(), chunk_size));

        string_path file_name;
        strconcat(file_name, "cdb_cache" DELIMITER, FS.get_path("$level$")->m_Add, "portals.bin");
        FS.update_path(file_name, "$app_data_root$", file_name);

        if (use_cache && FS.exist(file_name) && rmPortals->deserialize(file_name, skip_crc32_check))
        {
#ifndef MASTER_GOLD
            Msg("* Loaded portals cache (%s)...", file_name);
#endif
            do_rebuild = false;
        }
        else
        {
#ifndef MASTER_GOLD
            Msg("* Portals cache for '%s' was not loaded. "
                "Building the model from scratch..", file_name);
#endif
        }

        CDB::Collector CL;
        for (u32 i = 0; i < portals_count; i++)
        {
            ZoneScopedN("Build portal from chunk");
            auto &P = portals_data[i];
            fs->r(&P, sizeof(P));

            if (do_rebuild)
            {
                for (u32 j = 2; j < P.vertices.size(); j++)
                    CL.add_face_packed_D(P.vertices[0], P.vertices[j - 1], P.vertices[j], u32(i));
            }
        }

        if (do_rebuild)
        {
            if (CL.getTS() < 2)
            {
                Fvector v1, v2, v3;
                v1.set(-20000.f, -20000.f, -20000.f);
                v2.set(-20001.f, -20001.f, -20001.f);
                v3.set(-20002.f, -20002.f, -20002.f);
                CL.add_face_packed_D(v1, v2, v3, 0);
            }
            rmPortals->build(CL.getV(), CL.getVS(), CL.getT(), CL.getTS());
            if (use_cache)
                rmPortals->serialize(file_name);
        }
    }
    else
    {
        rmPortals = nullptr;
    }

    for (u32 id = 0; id < R__NUM_PARALLEL_CONTEXTS; ++id)
    {
        auto& dsgraph = contexts_pool[id];
        dsgraph.reset();
        dsgraph.load(sectors_data, portals_data);
        contexts_used.set(id, false);
    }

    auto& dsgraph = get_imm_context();
    dsgraph.reset();
    dsgraph.load(sectors_data, portals_data);

    last_sector_id = IRender_Sector::INVALID_SECTOR_ID;
}

void CRender::LoadSWIs(CStreamReader* base_fs)
{
    ZoneScoped;

    // allocate memory for portals
    if (base_fs->find_chunk(fsL_SWIS))
    {
        CStreamReader* fs = base_fs->open_chunk(fsL_SWIS);
        u32 item_count = fs->r_u32();

        for (auto& SWI : SWIs)
            xr_free(SWI.sw);

        SWIs.clear();

        SWIs.resize(item_count);
        for (u32 c = 0; c < item_count; c++)
        {
            FSlideWindowItem& swi = SWIs[c];
            swi.reserved[0] = fs->r_u32();
            swi.reserved[1] = fs->r_u32();
            swi.reserved[2] = fs->r_u32();
            swi.reserved[3] = fs->r_u32();
            swi.count = fs->r_u32();
            VERIFY(nullptr == swi.sw);
            swi.sw = xr_alloc<FSlideWindow>(swi.count);
            fs->r(swi.sw, sizeof(FSlideWindow) * swi.count);
        }
        fs->close();
    }
}

#if defined(USE_DX11)
void CRender::Load3DFluid()
{
    ZoneScoped;

    // if (strstr(Core.Params,"-no_volumetric_fog"))
    if (!o.volumetricfog)
        return;

    string_path fn_game;
    if (FS.exist(fn_game, "$level$", "level.fog_vol"))
    {
        IReader* F = FS.r_open(fn_game);
        u16 version = F->r_u16();

        if (version == 3)
        {
            u32 cnt = F->r_u32();
            for (u32 i = 0; i < cnt; ++i)
            {
                dx113DFluidVolume* pVolume = xr_new<dx113DFluidVolume>();
                pVolume->Load("", F, 0);

                auto& dsgraph = get_imm_context();

                //	Attach to sector's static geometry
                const auto sector_id = dsgraph.detect_sector(pVolume->getVisData().sphere.P);
                auto* pSector = static_cast<CSector*>(dsgraph.get_sector(sector_id));
                //	3DFluid volume must be in render sector
                VERIFY(pSector);

                dxRender_Visual* pRoot = pSector->root();
                //	Sector must have root
                VERIFY(pRoot);
                VERIFY(pRoot->getType() == MT_HIERRARHY);

                ((FHierrarhyVisual*)pRoot)->children.push_back(pVolume);
            }
        }

        FS.r_close(F);
    }
}
#endif
} // namespace xray::render::RENDER_NAMESPACE
