#include "stdafx.h"
#include "xrCore/Threading/TaskManager.hpp"

#include "Layers/xrRender/ResourceManager.h"
#include "Layers/xrRender/FBasicVisual.h"
#include "xrCore/FMesh.hpp"
#include "Common/LevelStructure.hpp"
#include "xrCore/stream_reader.h"
#include "Layers/xrRender/FVisual.h"
#include "Common/B3Format.hpp" // net379, net380: level.b3 (конвейер ресурсов B3)

#if defined(USE_DX11)
#include "Layers/xrRender/FHierrarhyVisual.h"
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

    nDC.clear();
    xDC.clear();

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

void CRender::LoadBuffers(CStreamReader* base_fs, bool alternative)
{
    ZoneScoped;

    R_ASSERT2(base_fs, "Could not load geometry. File not found.");
    Resources->Evict();
    // Vertex buffers
    {
        ZoneScopedN("Load VBs");
        xr_vector<VertexDeclarator>& decls = alternative ? xDC : nDC;
        xr_vector<VertexStagingBuffer>& vbuffers = alternative ? xVB : nVB;

        // Use DX9-style declarators
        CStreamReader* fs = base_fs->open_chunk(fsL_VB);
        R_ASSERT2(fs, "Could not load geometry. File 'level.geom?' corrupted.");

        const u32 count = fs->r_u32();
        decls.resize(count);
        vbuffers.resize(count);

        constexpr size_t buffer_size = (MAXD3DDECLLENGTH + 1) * sizeof(VertexElement);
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

            // Create and fill
            //  TODO: DX11: Check fragmentation.
            //  Check if buffer is less then 2048 kb
            vbuffers[i].Create(vCount * vSize);
            u8* pData = static_cast<u8*>(vbuffers[i].Map());
            fs->r(pData, vCount * vSize);
            vbuffers[i].Unmap(true); // upload vertex data

            //			fs->advance			(vCount*vSize);
        }
        fs->close();
    }

    // Index buffers
    {
        ZoneScopedN("Load IBs");
        xr_vector<IndexStagingBuffer>& ibuffers = alternative ? xIB : nIB;

        CStreamReader* fs = base_fs->open_chunk(fsL_IB);
        const u32 count = fs->r_u32();
        ibuffers.resize(count);
        for (u32 i = 0; i < count; i++)
        {
            const u32 iCount = fs->r_u32();
#ifndef MASTER_GOLD
            Msg("* [Loading IB] %d indices, %d Kb", iCount, (iCount * 2) / 1024);
#endif

            // Create and fill
            //  TODO: DX11: Check fragmentation.
            //  Check if buffer is less then 2048 kb
            ibuffers[i].Create(iCount * 2);
            u8* pData = static_cast<u8*>(ibuffers[i].Map());
            fs->r(pData, iCount * 2);
            ibuffers[i].Unmap(true); // upload index data

            //			fs().advance		(iCount*2);
        }
        fs->close();
    }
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
            fv->m_fast->p_rm_Vertices == getVB(r.vb, true) && fv->m_fast->p_rm_Indices == getIB(r.ib, true) &&
            fv->m_fast->vBase == r.vbase && w_ibase == r.ibase && w_icount == r.icount && w_vcount == r.vcount;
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
        m->vBase = r.vbase;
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
