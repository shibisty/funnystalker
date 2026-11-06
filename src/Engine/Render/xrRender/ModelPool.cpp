#include "stdafx.h"

#include "ModelPool.h"

#include "Engine/xrEngine/materials/GameMtlLib.h"
#include "Core/xrCore/resources/Resources.h" // net911 (RS1): открытие и учёт загрузки модели
#include "ModelLoadStats.h" // net932
#include <atomic>

#ifndef _EDITOR
#include "Core/xrCore/FMesh.hpp"
#include "FHierrarhyVisual.h"
#include "SkeletonAnimated.h"
#include "FVisual.h"
#include "FProgressive.h"
#include "FSkinned.h"
#include "FLOD.h"
#include "FTreeVisual.h"
#include "ParticleGroup.h"
#include "ParticleEffect.h"
#else
#include "FMesh.h"
#include "FVisual.h"
#include "FProgressive.h"
#include "ParticleEffect.h"
#include "ParticleGroup.h"
#include "FSkinned.h"
#include "FHierrarhyVisual.h"
#include "SkeletonAnimated.h"
#endif


namespace xray::render::RENDER_NAMESPACE
{
dxRender_Visual* CModelPool::Instance_Create(u32 type)
{
    dxRender_Visual* V = nullptr;

    // Check types
    switch (type)
    {
    case MT_NORMAL: // our base visual
        V = xr_new<Fvisual>();
        break;
    case MT_HIERRARHY: V = xr_new<FHierrarhyVisual>(); break;
    case MT_PROGRESSIVE: // dynamic-resolution visual
        V = xr_new<FProgressive>();
        break;
    case MT_SKELETON_ANIM: V = xr_new<CKinematicsAnimated>(); break;
    case MT_SKELETON_RIGID: V = xr_new<CKinematics>(); break;
    case MT_SKELETON_GEOMDEF_PM: V = xr_new<CSkeletonX_PM>(); break;
    case MT_SKELETON_GEOMDEF_ST: V = xr_new<CSkeletonX_ST>(); break;
    case MT_PARTICLE_EFFECT: V = xr_new<PS::CParticleEffect>(); break;
    case MT_PARTICLE_GROUP: V = xr_new<PS::CParticleGroup>(); break;
#ifndef _EDITOR
    case MT_LOD: V = xr_new<FLOD>(); break;
    case MT_TREE_ST: V = xr_new<FTreeVisual_ST>(); break;
    case MT_TREE_PM: V = xr_new<FTreeVisual_PM>(); break;
#endif
    default: FATAL("Unknown visual type"); break;
    }
    R_ASSERT(V);
    V->Type = type;
    return V;
}

dxRender_Visual* CModelPool::Instance_Duplicate(dxRender_Visual* V)
{
    R_ASSERT(V);
    dxRender_Visual* N = Instance_Create(V->Type);
    N->Copy(V);
    N->Spawn();
    // inc ref counter
    for (xr_vector<ModelDef>::iterator I = Models.begin(); I != Models.end(); ++I)
        if (I->model == V)
        {
            I->refs++;
            break;
        }
    return N;
}

dxRender_Visual* CModelPool::Instance_Load(const char* N, BOOL allow_register)
{
    string_path fn;
    string_path name;

    // Add default ext if no ext at all
    if (nullptr == strext(N))
        strconcat(sizeof(name), name, N, ".ogf");
    else
        xr_strcpy(name, sizeof(name), N);

    // Load data from MESHES or LEVEL
    if (!FS.exist(N))
    {
        if (!FS.exist(fn, "$level$", name))
            if (!FS.exist(fn, "$game_meshes$", name))
            {
#ifdef _EDITOR
                Msg("! Can't find model file '%s'.", name);
                return 0;
#else
                xrDebug::Fatal(DEBUG_INFO, "Can't find model file '%s'.", name);
#endif
            }
    }
    else
    {
        xr_strcpy(fn, N);
    }

// Actual loading
#ifdef DEBUG
    if (bLogging)
        Msg("- Uncached model loading: %s", fn);
#endif // DEBUG

    namespace res = xray::resources;
    res::LoadScope res_scope(res::Kind::model, N); // net911 (RS1)
    namespace ms = xray::render::model_stats; // net932 (RS4.0): разбор времени
    const ms::Acc ms0 = ms::acc();
    const unsigned long long t0 = ms::now_ns();
    IReader* data = res::open(res::Kind::model, N, fn);
    R_ASSERT2(data, fn);
    const unsigned long long t_io = ms::now_ns() - t0;
    res_scope.bytes(data->length());
    ogf_header H;
    data->r_chunk_safe(OGF_HEADER, &H, sizeof(H));
    dxRender_Visual* V = Instance_Create(H.type);
    V->Load(N, data, 0);
    res::close(data);
    register_materials(V, H.type); // net934
    {
        const unsigned long long total = ms::now_ns() - t0;
        // в кадре - от 5 мс, под загрузкой - от 30 мс (иначе сотни строк на уровень)
        if (res::on_main_thread() && total > (res::loading() ? 30'000'000ull : 5'000'000ull))
        {
            const ms::Acc& a = ms::acc();
            const double buf = double(a.buffers_ns - ms0.buffers_ns) / 1e6;
            const double shd = double(a.shaders_ns - ms0.shaders_ns) / 1e6;
            const double mot = double(a.motions_ns - ms0.motions_ns) / 1e6;
            const double io = double(t_io) / 1e6;
            const double tot = double(total) / 1e6;
            Msg("~ model load '%s' %.2f ms%s: io %.2f, buffers %.2f (%u), shaders %.2f (%u), motions %.2f, other %.2f", N,
                tot, res::loading() ? " (loading)" : "", io, buf, a.buffers - ms0.buffers, shd, a.shaders - ms0.shaders,
                mot, tot - io - buf - shd - mot);
            // net933: из «other» у скелета - разбор детей (вершины, без буферов и шейдеров), кости, AfterLoad, грани
            const double ch = double(a.children_ns - ms0.children_ns) / 1e6;
            if (ch > 0.0)
                Msg("~   skeleton: children net %.2f, bones %.2f, after_load %.2f, bone_faces %.2f", ch - buf - shd,
                    double(a.skeleton_ns - ms0.skeleton_ns) / 1e6, double(a.afterload_ns - ms0.afterload_ns) / 1e6,
                    double(a.faces_ns - ms0.faces_ns) / 1e6);
        }
    }

    // Registration
    if (allow_register)
        Instance_Register(N, V);

    return V;
}

// net934: материалы костей (было в Instance_Load) - и для собранных на фоне
void CModelPool::register_materials(dxRender_Visual* V, u16 type)
{
    switch (type)
    {
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    {
        const u16 def_idx = GMLib.GetMaterialIdx("default_object");
        R_ASSERT2(GMLib.GetMaterialByIdx(def_idx)->Flags.is(SGameMtl::flDynamic), "'default_object' - must be dynamic");
        auto* K = static_cast<CKinematics*>(V);
        VERIFY(K);
        const u16 cnt = K->LL_BoneCount();
        for (u16 k = 0; k < cnt; k++)
        {
            CBoneData& bd = K->LL_GetData(k);
            if (bd.game_mtl_name.c_str())
            {
                bd.game_mtl_idx = GMLib.GetMaterialIdx(bd.game_mtl_name.c_str());
                R_ASSERT2(GMLib.GetMaterialByIdx(bd.game_mtl_idx)->Flags.is(SGameMtl::flDynamic),
                    "Required dynamic game material");
            }
            else
            {
                bd.game_mtl_idx = def_idx;
            }
        }
    }
    break;
    } // switch (V->getType())
}

dxRender_Visual* CModelPool::Instance_Load(LPCSTR name, IReader* data, BOOL allow_register)
{
    dxRender_Visual* V;

    ogf_header H;
    data->r_chunk_safe(OGF_HEADER, &H, sizeof(H));
    V = Instance_Create(H.type);
    V->Load(name, data, 0);

    // Registration
    if (allow_register)
        Instance_Register(name, V);
    return V;
}

// net934 (RS4.1): базовая модель на фоне ------------------------------------------------------------------------
struct CModelPool::AsyncModel
{
    shared_str name;
    string_path fn{};
    dxRender_Visual* V = nullptr;
    u16 type = 0;
    xray::render::model_async::Deferred deferred;
    double build_ms = 0;
    std::atomic<int> state{0}; // 0 - собирается, 1 - готова к доводке
};

bool CModelPool::AsyncRequest(LPCSTR name)
{
    if (!name || !name[0])
        return true;
    string_path low_name;
    xr_strcpy(low_name, name);
    xr_strlwr(low_name);
    if (strext(low_name))
        *strext(low_name) = 0;
    if (Instance_Find(low_name))
        return true;
    for (const auto& j : m_async)
        if (j->name == low_name)
            return false;
    auto job = std::make_shared<AsyncModel>();
    job->name = low_name;
    string_path file;
    strconcat(sizeof(file), file, low_name, ".ogf");
    if (!FS.exist(job->fn, "$level$", file) && !FS.exist(job->fn, "$game_meshes$", file))
        return true; // нет файла - синхронный Create скажет (Fatal), как было
    m_async.push_back(job);
    xray::resources::run_background([this, job] {
        namespace res = xray::resources;
        namespace ms = xray::render::model_stats;
        const unsigned long long t0 = ms::now_ns();
        xray::render::model_async::ctx() = &job->deferred;
        {
            res::LoadScope res_scope(res::Kind::model, job->name.c_str());
            IReader* data = res::open(res::Kind::model, job->name.c_str(), job->fn);
            R_ASSERT2(data, job->fn);
            res_scope.bytes(data->length());
            ogf_header H;
            data->r_chunk_safe(OGF_HEADER, &H, sizeof(H));
            job->type = H.type;
            job->V = Instance_Create(H.type);
            job->V->Load(job->name.c_str(), data, 0);
            res::close(data);
        }
        xray::render::model_async::ctx() = nullptr;
        job->build_ms = double(ms::now_ns() - t0) / 1e6;
        job->state.store(1, std::memory_order_release);
    });
    return false;
}

void CModelPool::AsyncPoll()
{
    for (size_t i = 0; i < m_async.size();)
    {
        const std::shared_ptr<AsyncModel> job = m_async[i];
        if (job->state.load(std::memory_order_acquire) != 1)
        {
            ++i;
            continue;
        }
        m_async.erase(m_async.begin() + i);
        namespace ms = xray::render::model_stats;
        const unsigned long long t0 = ms::now_ns();
        auto& d = job->deferred;
        const unsigned long long shd0 = ms::acc().shaders_ns; // net936
        for (auto& f : d.gpu)
            f();
        const unsigned long long t1 = ms::now_ns();
        for (auto& f : d.later)
            f();
        const unsigned long long t2 = ms::now_ns();
        for (auto& f : d.motions)
            f();
        const unsigned long long t3 = ms::now_ns();
        register_materials(job->V, job->type);
        const double fin_ms = double(ms::now_ns() - t0) / 1e6;
        if (Instance_Find(job->name.c_str()))
        {
            // пока собиралась, синхронный Create уже загрузил - наша лишняя
            job->V->Release();
            xr_delete(job->V);
        }
        else
            Instance_Register(job->name.c_str(), job->V);
        Msg("~ model async '%s': build %.2f ms in background, finalize %.2f ms (gpu %u: %.2f, later %u: %.2f - shaders "
            "%.2f, motions %u: %.2f)", job->name.c_str(), job->build_ms, fin_ms, u32(d.gpu.size()), double(t1 - t0) / 1e6,
            u32(d.later.size()), double(t2 - t1) / 1e6, double(ms::acc().shaders_ns - shd0) / 1e6, u32(d.motions.size()),
            double(t3 - t2) / 1e6);
    }
}

void CModelPool::AsyncDrain()
{
    while (!m_async.empty())
    {
        bool pending = false;
        for (const auto& j : m_async)
            pending |= j->state.load(std::memory_order_acquire) != 1;
        if (pending)
        {
            Sleep(1);
            continue;
        }
        AsyncPoll();
    }
}

void CModelPool::Instance_Register(LPCSTR N, dxRender_Visual* V)
{
    // Registration
    ModelDef M;
    M.name = N;
    M.model = V;
    Models.push_back(M);
}

void CModelPool::Destroy()
{
    AsyncDrain(); // net934
    // Pool
    Pool.clear();

    // Registry
    while (!Registry.empty())
    {
        REGISTRY_IT it = Registry.begin();
        dxRender_Visual* V = (dxRender_Visual*)it->first;
#ifdef _DEBUG
        Msg("ModelPool: Destroy object: '%s'", V->dbg_name.c_str());
#endif
        DeleteInternal(V, TRUE);
    }

    // Base/Reference
    for (auto& md : Models)
    {
        md.model->Release();
        xr_delete(md.model);
    }

    Models.clear();

    // cleanup motions container
    g_pMotionsContainer->clean(false);
}

CModelPool::CModelPool()
{
    bLogging = TRUE;
    bForceDiscard = FALSE;
    bAllowChildrenDuplicate = TRUE;
    g_pMotionsContainer = xr_new<motions_container>();
}

CModelPool::~CModelPool()
{
    Destroy();
    xr_delete(g_pMotionsContainer);
}

dxRender_Visual* CModelPool::Instance_Find(LPCSTR N)
{
    dxRender_Visual* Model = nullptr;
    xr_vector<ModelDef>::iterator I;
    for (I = Models.begin(); I != Models.end(); ++I)
    {
        if (I->name[0] && 0 == xr_strcmp(I->name.c_str(), N))
        {
            Model = I->model;
            break;
        }
    }
    return Model;
}

dxRender_Visual* CModelPool::Create(const char* name, IReader* data)
{
#ifdef _EDITOR
    if (!name || !name[0])
        return 0;
#endif
    string_path low_name;
    VERIFY(xr_strlen(name) < sizeof(low_name));
    xr_strcpy(low_name, name);
    xr_strlwr(low_name);
    if (strext(low_name))
        *strext(low_name) = 0;
    //	Msg						("-CREATE %s",low_name);

    // 0. Search POOL
    POOL_IT it = Pool.find(low_name);
    if (it != Pool.end())
    {
        // 1. Instance found
        dxRender_Visual* Model = it->second;
        Model->Spawn();
        Pool.erase(it);
        return Model;
    }
    else
    {
        // 1. Search for already loaded model (reference, base model)
        dxRender_Visual* Base = Instance_Find(low_name);

        if (nullptr == Base)
        {
            // 2. If not found
            bAllowChildrenDuplicate = FALSE;
            if (data)
                Base = Instance_Load(low_name, data, TRUE);
            else
                Base = Instance_Load(low_name, TRUE);
            bAllowChildrenDuplicate = TRUE;
#ifdef _EDITOR
            if (!Base)
                return 0;
#endif
        }
        // 3. If found - return (cloned) reference
        dxRender_Visual* Model = Instance_Duplicate(Base);
        Registry.emplace(Model, low_name);
        return Model;
    }
}

dxRender_Visual* CModelPool::CreateChild(LPCSTR name, IReader* data)
{
    string256 low_name;
    VERIFY(xr_strlen(name) < 256);
    xr_strcpy(low_name, name);
    xr_strlwr(low_name);
    if (strext(low_name))
        *strext(low_name) = 0;

    // net934: сборка на фоне - дети из потока модели, без поиска в пуле (Models трогает только главный поток) и
    // без копий (как у базовой при синхронной загрузке: bAllowChildrenDuplicate = FALSE)
    if (xray::render::model_async::ctx() && data)
        return Instance_Load(low_name, data, FALSE);

    // 1. Search for already loaded model
    dxRender_Visual* Base = Instance_Find(low_name);
    //.	if (0==Base) Base	 	= Instance_Load(name,data,FALSE);
    if (nullptr == Base)
    {
        if (data)
            Base = Instance_Load(low_name, data, FALSE);
        else
            Base = Instance_Load(low_name, FALSE);
    }

    dxRender_Visual* Model = bAllowChildrenDuplicate ? Instance_Duplicate(Base) : Base;
    return Model;
}

void CModelPool::DeleteInternal(dxRender_Visual*& V, BOOL bDiscard)
{
    VERIFY(!RHost().IsRendering());
    if (!V)
        return;
    V->Depart();
    if (bDiscard || bForceDiscard)
    {
        Discard(V, TRUE);
    }
    else
    {
        //
        REGISTRY_IT it = Registry.find(V);
        if (it != Registry.end())
        {
            // Registry entry found - move it to pool
            Pool.emplace(it->second, V);
        }
        else
        {
            // Registry entry not-found - just special type of visual / particles / etc.
            xr_delete(V);
        }
    }
    V = nullptr;
}

void CModelPool::Delete(dxRender_Visual*& V, BOOL bDiscard)
{
    if (nullptr == V)
        return;
    if (RHost().IsRendering())
    {
        VERIFY(!bDiscard);
        ModelsToDelete.push_back(V);
    }
    else
    {
        DeleteInternal(V, bDiscard);
    }
    V = nullptr;
}

void CModelPool::DeleteQueue()
{
    for (u32 it = 0; it < ModelsToDelete.size(); it++)
        DeleteInternal(ModelsToDelete[it]);
    ModelsToDelete.clear();
}

void CModelPool::Discard(dxRender_Visual*& V, BOOL b_complete)
{
    //
    REGISTRY_IT it = Registry.find(V);
    if (it != Registry.end())
    {
        // Pool - OK

        // Base
        const shared_str& name = it->second;
        xr_vector<ModelDef>::iterator I = Models.begin();
        xr_vector<ModelDef>::iterator I_e = Models.end();

        for (; I != I_e; ++I)
        {
            if (I->name == name)
            {
                if (b_complete || strchr(name.c_str(), '#'))
                {
                    VERIFY(I->refs > 0);
                    I->refs--;
                    if (0 == I->refs)
                    {
                        bForceDiscard = TRUE;
                        I->model->Release();
                        xr_delete(I->model);
                        Models.erase(I);
                        bForceDiscard = FALSE;
                    }
                    break;
                }
                else
                {
                    if (I->refs > 0)
                        I->refs--;
                    break;
                }
            }
        }
        // Registry
        xr_delete(V);
        //.		xr_free			(name);
        Registry.erase(it);
    }
    else
    {
        // Registry entry not-found - just special type of visual / particles / etc.
        xr_delete(V);
    }
    V = nullptr;
}

void CModelPool::Prefetch()
{
    Logging(FALSE);
    // prefetch visuals
    string256 section;
    strconcat(sizeof(section), section, "prefetch_visuals_", RHost().GameType());
    const CInifile::Sect& sect = pSettings->r_section(section);
    for (auto I = sect.Data.cbegin(); I != sect.Data.cend(); ++I)
    {
        const CInifile::Item& item = *I;
        dxRender_Visual* V = Create(item.first.c_str());
        Delete(V, FALSE);
    }
    Logging(TRUE);
}

void CModelPool::ClearPool(BOOL b_complete)
{
    for (auto& v : Pool)
        Discard(v.second, b_complete);
    Pool.clear();
}

dxRender_Visual* CModelPool::CreatePE(PS::CPEDef* source)
{
    PS::CParticleEffect* V = (PS::CParticleEffect*)Instance_Create(MT_PARTICLE_EFFECT);
    V->Compile(source);
    return V;
}

dxRender_Visual* CModelPool::CreatePG(PS::CPGDef* source)
{
    PS::CParticleGroup* V = (PS::CParticleGroup*)Instance_Create(MT_PARTICLE_GROUP);
    V->Compile(source);
    return V;
}

void CModelPool::dump()
{
    Log("--- model pool --- begin:");
    u32 sz = 0;
    u32 k = 0;
    for (xr_vector<ModelDef>::iterator I = Models.begin(); I != Models.end(); ++I)
    {
        CKinematics* K = PCKinematics(I->model);
        if (K)
        {
            u32 cur = K->mem_usage(false);
            sz += cur;
            Msg("#%3d: [%3d/%5d Kb] - %s", k++, I->refs, cur / 1024, I->name.c_str());
        }
    }
    Msg("--- models: %d, mem usage: %d Kb ", k, sz / 1024);
    sz = 0;
    k = 0;
    int free_cnt = 0;
    for (REGISTRY_IT it = Registry.begin(); it != Registry.end(); ++it)
    {
        CKinematics* K = PCKinematics((dxRender_Visual*)it->first);
        VERIFY(K);
        if (K)
        {
            u32 cur = K->mem_usage(true);
            sz += cur;
            bool b_free = (Pool.find(it->second) != Pool.end());
            if (b_free)
                ++free_cnt;
            Msg("#%3d: [%s] [%5d Kb] - %s", k++, (b_free) ? "free" : "used", cur / 1024, it->second.c_str());
        }
    }
    Msg("--- instances: %d, free %d, mem usage: %d Kb ", k, free_cnt, sz / 1024);
    Log("--- model pool --- end.");
}

void CModelPool::memory_stats(u32& vb_mem_video, u32& vb_mem_system, u32& ib_mem_video, u32& ib_mem_system)
{
    vb_mem_video = 0;
    vb_mem_system = 0;
    ib_mem_video = 0;
    ib_mem_system = 0;

    for (auto& md : Models)
    {
        dxRender_Visual* ptr = md.model;
        Fvisual* vis_ptr = dynamic_cast<Fvisual*>(ptr);

        if (vis_ptr == nullptr)
            continue;

        ib_mem_video += vis_ptr->m_fast->p_rm_Indices->GetVideoMemoryUsage();
        ib_mem_system += vis_ptr->m_fast->p_rm_Indices->GetSystemMemoryUsage();
        vb_mem_video += vis_ptr->m_fast->p_rm_Vertices->GetVideoMemoryUsage();
        vb_mem_system += vis_ptr->m_fast->p_rm_Vertices->GetSystemMemoryUsage();
    }
}

#ifdef _EDITOR
IC bool _IsBoxVisible(dxRender_Visual* visual, const Fmatrix& transform)
{
    Fbox bb;
    bb.xform(visual->vis.box, transform);
    return RImplementation.occ_visible(bb);
}
IC bool _IsValidShader(dxRender_Visual* visual, u32 priority, bool strictB2F)
{
    if (visual->shader)
        return (priority == visual->shader->E[0]->flags.iPriority) &&
            (strictB2F == visual->shader->E[0]->flags.bStrictB2F);
    return false;
}

void CModelPool::Render(
    dxRender_Visual* m_pVisual, const Fmatrix& mTransform, int priority, bool strictB2F, float m_fLOD)
{
    // render visual
    xr_vector<dxRender_Visual *>::iterator I, E;
    switch (m_pVisual->Type)
    {
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    {
        if (_IsBoxVisible(m_pVisual, mTransform))
        {
            CKinematics* pV = dynamic_cast<CKinematics*>(m_pVisual);
            VERIFY(pV);
            if (fis_zero(m_fLOD, EPS) && pV->m_lod)
            {
                if (_IsValidShader(pV->m_lod, priority, strictB2F))
                {
                    RCache.set_Shader(pV->m_lod->shader ? pV->m_lod->shader : EDevice.m_WireShader);
                    RCache.set_xform_world(mTransform);
                    pV->m_lod->Render(1.f);
                }
            }
            else
            {
                I = pV->children.begin();
                E = pV->children.end();
                for (; I != E; I++)
                {
                    if (_IsValidShader(*I, priority, strictB2F))
                    {
                        RCache.set_Shader((*I)->shader ? (*I)->shader : EDevice.m_WireShader);
                        RCache.set_xform_world(mTransform);
                        (*I)->Render(m_fLOD);
                    }
                }
            }
        }
    }
    break;
    case MT_HIERRARHY:
    {
        if (_IsBoxVisible(m_pVisual, mTransform))
        {
            FHierrarhyVisual* pV = dynamic_cast<FHierrarhyVisual*>(m_pVisual);
            VERIFY(pV);
            I = pV->children.begin();
            E = pV->children.end();
            for (; I != E; I++)
            {
                if (_IsValidShader(*I, priority, strictB2F))
                {
                    RCache.set_Shader((*I)->shader ? (*I)->shader : EDevice.m_WireShader);
                    RCache.set_xform_world(mTransform);
                    (*I)->Render(m_fLOD);
                }
            }
        }
    }
    break;
    case MT_PARTICLE_GROUP:
    {
        PS::CParticleGroup* pG = dynamic_cast<PS::CParticleGroup*>(m_pVisual);
        VERIFY(pG);
        //		if (_IsBoxVisible(m_pVisual,mTransform))
        {
            RCache.set_xform_world(mTransform);
            for (PS::CParticleGroup::SItemVecIt i_it = pG->items.begin(); i_it != pG->items.end(); i_it++)
            {
                xr_vector<dxRender_Visual*> visuals;
                i_it->GetVisuals(visuals);
                for (xr_vector<dxRender_Visual*>::iterator it = visuals.begin(); it != visuals.end(); it++)
                    Render(*it, Fidentity, priority, strictB2F, m_fLOD);
            }
        }
    }
    break;
    case MT_PARTICLE_EFFECT:
    {
        //		if (_IsBoxVisible(m_pVisual,mTransform))
        {
            if (_IsValidShader(m_pVisual, priority, strictB2F))
            {
                RCache.set_Shader(m_pVisual->shader ? m_pVisual->shader : EDevice.m_WireShader);
                RCache.set_xform_world(mTransform);
                m_pVisual->Render(m_fLOD);
            }
        }
    }
    break;
    default:
        if (_IsBoxVisible(m_pVisual, mTransform))
        {
            if (_IsValidShader(m_pVisual, priority, strictB2F))
            {
                RCache.set_Shader(m_pVisual->shader ? m_pVisual->shader : EDevice.m_WireShader);
                RCache.set_xform_world(mTransform);
                m_pVisual->Render(m_fLOD);
            }
        }
        break;
    }
}

void CModelPool::RenderSingle(dxRender_Visual* m_pVisual, const Fmatrix& mTransform, float m_fLOD)
{
    for (int p = 0; p < 4; p++)
    {
        Render(m_pVisual, mTransform, p, false, m_fLOD);
        Render(m_pVisual, mTransform, p, true, m_fLOD);
    }
}
void CModelPool::OnDeviceDestroy() { Destroy(); }
#endif
} // namespace xray::render::RENDER_NAMESPACE
