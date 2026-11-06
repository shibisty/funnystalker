#pragma once

#include "Engine/xrEngine/api/render/Render.h"
#include "Core/xrCore/cdb/ISpatial.h"
#include "r__dsgraph_types.h"
#include "r__dsgraph_structure.h"
#include "r__sector.h"
#include "xr_effgamma.h"

namespace xray::render::RENDER_NAMESPACE
{
// Common part of interface implementation for all D3D renderers
class D3DXRenderBase : public IRender, public pureFrame
{
public:
    //friend class CSkeletonX; // Stats.Skinning
    //friend class CKinematics; // Stats.Animation
    RenderStatistics BasicStats;

public:
    //	Gamma correction functions
    virtual void setGamma(float fGamma) override;
    virtual void setBrightness(float fGamma) override;
    virtual void setContrast(float fGamma) override;
    virtual void updateGamma() override;

    //	Destroy
    virtual void OnDeviceDestroy(bool bKeepTextures) override;
    virtual void Destroy() override;
    virtual void Reset(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2) override;

    // Снимок состояния вокруг сброса: живые ссылки на устройство и количество
    // ресурсов. Печатается парой "до/после" с номером сброса - по одиночному
    // снимку про утечку сказать нечего.
    void log_reset_state(pcstr when, u32 index);

    // Число живых ссылок на устройство в конкретной точке сброса. Возвращает
    // его же, чтобы вызывающий мог сравнивать фазы, не разбирая лог.
    u32 log_device_refs(pcstr stage, u32 index);

    // Опись держателей объектов рендера (см. RenderHolderCounters.h): остаток по
    // каждому семейству. Это список работы для смены рендера на загруженном
    // уровне - всё, что здесь ненулевое, после свопа принадлежит мёртвому модулю.
    void log_render_holders(pcstr when);

    u32 log_device_refs_named(pcstr stage) override;
    void MarkerBegin(pcstr name) override; // net333
    void MarkerEnd() override;
    u32 CalculatePoses() override; // net406

    //	Init
    virtual void ObtainRequiredWindowFlags(u32& /*windowFlags*/) override;
    virtual void SetupStates() override;
    virtual void OnDeviceCreate(const char* shName) override;
    virtual void Create(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2) override;

    //	Overdraw
    virtual void overdrawBegin() override;
    virtual void overdrawEnd() override;
    //	Resources control
    virtual void DeferredLoad(bool E) override;
    virtual void ResourcesDeferredUpload() override;
    virtual void ResourcesDeferredUnload() override;
    virtual void ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps) override;
    virtual void ResourcesDestroyNecessaryTextures() override;
    virtual void ResourcesStoreNecessaryTextures() override;
    virtual void ResourcesDumpMemoryUsage() override;
    //	HWSupport
    virtual bool HWSupportsShaderYUV2RGB() override;
    //	Device state
    virtual DeviceState GetDeviceState() override;
    virtual bool GetForceGPU_REF() override;
    virtual u32 GetCacheStatPolys() override;
    virtual void Begin() override;
    virtual void Clear() override;
    virtual void End() override;
    virtual void ClearTarget() override;
    virtual void SetCacheXform(Fmatrix& mView, Fmatrix& mProject) override;
    virtual void OnAssetsChanged() override;
    virtual void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;

    xrImTextureData GetImGuiTextureId(pcstr texture_name) override;

    RenderContext GetCurrentContext() const override { return IRender::PrimaryContext; }
    void MakeContextCurrent(RenderContext /*context*/) override {}

    CBackend& get_imm_command_list()
    {
        return get_imm_context().cmd_list;
    }

#if RENDER != R_R1
    ICF u32 alloc_context(bool alloc_cmd_list = true)
    {
        // net453: занятость - только по пулу параллельных. Было contexts_used.all() по всем R__NUM_CONTEXTS битам,
        // а бит немедленного контекста никто не ставит: при занятом пуле all() - ложь, цикл доходил до id ==
        // R__NUM_PARALLEL_CONTEXTS == IMM_CTX_ID и отдавал немедленный контекст с reset() - его списки
        // (основная сцена) чистились и заполнялись с воркера (тени точечных света, build_subspace) параллельно с
        // главным потоком: порча кучи в xr_fixed_map::insert_static (вылеты 03.10 06:13, 13:18). Шестой затенённый
        // свет в пачке при 4 каскадах (было - пятый при 3).
        const auto raw = ~contexts_used.to_ulong();
        int id = 0;
        for (; id < int(R__NUM_PARALLEL_CONTEXTS); ++id) // TODO: ffs intrinsic
        {
            if (raw & (1u << id))
                break;
        }
        if (id == int(R__NUM_PARALLEL_CONTEXTS))
            return R_dsgraph_structure::INVALID_CONTEXT_ID;
        contexts_used.set(id, true);
        contexts_pool[id].reset();
        contexts_pool[id].context_id = id;
        contexts_pool[id].cmd_list.context_id = alloc_cmd_list ? id : CHW::IMM_CTX_ID;
        return id;
    }

    ICF R_dsgraph_structure& get_context(u32 id)
    {
        VERIFY(id < R__NUM_CONTEXTS);
        if (id == R_dsgraph_structure::IMM_CTX_ID)
        {
            return get_imm_context();
        }
        VERIFY(contexts_used.test(id));
        VERIFY(contexts_pool[id].context_id == id);
        return contexts_pool[id];
    }

    ICF void release_context(u32 id)
    {
        VERIFY(id != R_dsgraph_structure::IMM_CTX_ID); // never release immediate context
        VERIFY(id < R__NUM_PARALLEL_CONTEXTS);
        VERIFY(contexts_used.test(id));
        if (id >= R__NUM_PARALLEL_CONTEXTS || !contexts_used.test(id)) // net460: в релизе VERIFY нет
        {
            Msg("! render: release of context %u that is not allocated", id);
            return;
        }
        VERIFY(contexts_pool[id].context_id != R_dsgraph_structure::INVALID_CONTEXT_ID);
        contexts_used.set(id, false);
    }

    ICF R_dsgraph_structure& get_imm_context()
    {
        auto& ctx = contexts_pool[R_dsgraph_structure::IMM_CTX_ID];
        ctx.context_id = R_dsgraph_structure::IMM_CTX_ID;
        contexts_used.set(ctx.context_id, true);
        return ctx;
    }

    ICF void cleanup_contexts()
    {
        for (int id = 0; id < R__NUM_CONTEXTS; ++id)
        {
            contexts_pool[id].reset();
        }
        contexts_used.reset();
    }
#else
    ICF R_dsgraph_structure& get_imm_context()
    {
        context_imm.context_id = R_dsgraph_structure::IMM_CTX_ID;
        return context_imm;
    }

    ICF R_dsgraph_structure& get_context(u32 id)
    {
        VERIFY(id == R_dsgraph_structure::IMM_CTX_ID); // be sure R1 doesn't go crazy
        return get_imm_context();
    }

    ICF void cleanup_contexts()
    {
        context_imm.reset();
    }
#endif

    void CreateQuadIB();

public:
    CResourceManager* Resources{};
    ref_shader m_WireShader;
    ref_shader m_SelectionShader;
    ref_shader m_PortalFadeShader;
    ref_geom   m_PortalFadeGeom;

    // Dynamic geometry streams
    _VertexStream Vertex;
    _IndexStream Index;

    IndexStagingBuffer QuadIB;
    IndexBufferHandle old_QuadIB;

protected:
#if RENDER == R_R1
    R_dsgraph_structure context_imm;
#else
    R_dsgraph_structure contexts_pool[R__NUM_CONTEXTS];
    std::bitset<R__NUM_CONTEXTS> contexts_used{};
#endif
private:
    CGammaControl m_Gamma;

protected:
    bool b_loaded{};
};
} // namespace xray::render::RENDER_NAMESPACE
