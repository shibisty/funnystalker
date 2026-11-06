#pragma once
// net232 (M1b.2): анимированная поза - бленды, слоты движений, части, выборка и
// смешивание. Перенесено из Layers/xrRender/SkeletonAnimated (CKinematicsAnimated) без
// изменения логики; визуальная часть (Load/Copy/Spawn визуала) осталась в рендере.

#include "Engine/xrEngine/animation/SkeletonPose.h"
#include "Engine/xrEngine/animation/AnimationChannels.h"
#include "Engine/xrEngine/api/render/KinematicAnimatedDefs.h"
#include "Engine/xrEngine/animation/OzzMotions.h"
#include "Core/xrCore/Animation/SkeletonMotions.hpp"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"

#include <mutex> // net241: m_ozz_lock
#include <thread> // net330: поток расчёта позы

namespace xray::anim
{
//*** Bone Instance *******************************************************************************
#pragma pack(push, 8)
class XRANIMATION_API CBlendInstance // Bone Instance Blend List (per-bone data)
{
public:
    typedef svector<CBlend*, MAX_BLENDED> BlendSVec;
    typedef BlendSVec::iterator BlendSVecIt;
    typedef BlendSVec::const_iterator BlendSVecCIt;

private:
    BlendSVec Blend;

public:
    // methods
    BlendSVec& blend_vector() { return Blend; }
    void construct();
    void blend_add(CBlend* H);
    void blend_remove(CBlend* H);

    u32 mem_usage()
    {
        u32 sz = sizeof(*this);
        for (auto& it : Blend)
            sz += it->mem_usage();
        return sz;
    }
};
#pragma pack(pop)

class XRANIMATION_API SkeletonAnimated : public SkeletonPose
{
    using inherited = SkeletonPose;

public:
    explicit SkeletonAnimated(ISkeletonHost& host);
    ~SkeletonAnimated() override;

private:
    // Motion control
    void Bone_Motion_Start(CBoneData* bd, CBlend* handle); // with recursion
    void Bone_Motion_Stop(CBoneData* bd, CBlend* handle); // with recursion

    void Bone_Motion_Start_IM(CBoneData* bd, CBlend* handle);
    void Bone_Motion_Stop_IM(CBoneData* bd, CBlend* handle);

public:
    // Calculation (публичны: IKinematicsAnimated отдаёт их игре для процедурной анимации)
    void LL_BuldBoneMatrixDequatize(const CBoneData* bd, u8 channel_mask, SKeyTable& keys);
    void LL_BoneMatrixBuild(CBoneInstance& bi, const Fmatrix* parent, const SKeyTable& keys);
    void BuildBoneMatrix(
        const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel = (1 << 0)) override;

    void OnCalculateBones() override;
    void OnPoseBlendBegin() override; // net330
    void OnPoseBlendEnd() override;

#ifdef _EDITOR
public:
#else
private:
#endif
    u32 Update_LastTime{};

    CBlendInstance* blend_instances{};

    struct SMotionsSlot
    {
        shared_motions motions;
        BoneMotionsVec bone_motions;
        // net235 (M1.2): выборка ozz - набор и дорожка по кости (BI_NONE - ключи X-Ray);
        // готовится при первом бленде слота с включённым anim_ozz
        std::shared_ptr<OzzMotionSet> ozz;
        xr_vector<u16> ozz_track;
        bool ozz_ready{};
    };
    using MotionsSlotVec = xr_vector<SMotionsSlot>;
    MotionsSlotVec m_Motions;

    CPartition* m_Partition{};

    IBlendDestroyCallback* m_blend_destroy_callback{};
    IUpdateTracksCallback* m_update_tracks_callback{};
    // Blending
    svector<CBlend, MAX_BLENDED_POOL> blend_pool;
    BlendSVec blend_cycles[MAX_PARTS];
    BlendSVec blend_fx;
    channels m_channels;

    // net235 (M1.2): выборка ozz - всё движение бленда разом, кости берут ключи отсюда.
    // Запись действительна, пока у бленда те же движение и время.
    struct OzzBlendCache
    {
        const CBlend* blend{};
        u32 motion{u32(-1)}; // MotionID::val
        float time{-1.f};
        u32 frame{}; // HostFrame последнего обращения
        xr_vector<CKey> keys; // по дорожке набора
    };
    xr_vector<OzzBlendCache> m_ozz_cache;
    std::unique_ptr<OzzSampler> m_ozz_sampler;
    // net241: кэш и контекст выборки - общее состояние позы. CalculateBones идёт под
    // глобальным UCalc_Mutex, а Bone_GetAnimPos и LL_BuldBoneMatrixDequatize игры
    // (IK, прицел, двери, движение от анимации) - без него и с других потоков.
    std::mutex m_ozz_lock;

    bool OzzKey(const CBlend& B, u16 bone, CKey& out);
    void OzzPrepareSlot(SMotionsSlot& slot);
    const OzzBlendCache& OzzSampleBlend(const CBlend& B, const SMotionsSlot& slot);

    // net330 (M2.1): поза кадра, смешанная на ozz до обхода костей (anim_ozz_blend). Действует
    // только в Bone_Calculate того же потока; кость без блендов канала 0 или с изменившимся
    // списком блендов считается по-старому.
    struct OzzPose
    {
        bool active{};
        std::thread::id thread;
        xr_vector<CKey> keys; // итог по кости (каналы смешаны)
        xr_vector<u8> valid;
        xr_vector<u8> list_size; // размер списка блендов кости при смешивании
        // рабочие буферы
        xr_vector<CBlend*> blends;
        xr_vector<u8> member; // [бленд * кости + кость]
        xr_vector<u8> mask;
        xr_vector<CKey> layer;
        xr_vector<CKey> channel[MAX_CHANNELS];
        xr_vector<u8> counts; // [кость * MAX_CHANNELS + канал]
    };
    OzzPose m_ozz_pose;
    std::unique_ptr<OzzPoseBlend> m_ozz_blend;
    void OzzBlendPose();

public:
    // --- жизненный цикл (зовёт визуал) ---
    void LoadMotions(pcstr N, IReader* data); // после LoadSkeleton
    void CopyShared(const SkeletonPose& from) override;
    void Spawn() override;

    void IBoneInstances_Create() override;
    void IBoneInstances_Destroy() override;

protected:
    // internal functions
    void IBlend_Startup();
    void ChannelFactorsStartup();
    CBlend* IBlend_Create();

private:
    void IBlendSetup(CBlend& B, u16 part, u8 channel, MotionID motion_ID, BOOL bMixing, float blendAccrue,
        float blendFalloff, float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam);
    void IFXBlendSetup(
        CBlend& B, MotionID motion_ID, float blendAccrue, float blendFalloff, float Power, float Speed, u16 bone);

public:
#if (defined DEBUG || defined _EDITOR)
    std::pair<LPCSTR, LPCSTR> LL_MotionDefName_dbg(MotionID ID);
    void LL_DumpBlends_dbg();
#endif
    u32 LL_PartBlendsCount(u32 bone_part_id);
    CBlend* LL_PartBlend(u32 bone_part_id, u32 n);
    void LL_IterateBlends(IterateBlendsCallback& callback);

    void SetUpdateTracksCalback(IUpdateTracksCallback* callback);
    IUpdateTracksCallback* GetUpdateTracksCalback() { return m_update_tracks_callback; }

#ifdef _EDITOR
    u32 LL_CycleCount()
    {
        u32 cnt = 0;
        for (u32 k = 0; k < m_Motions.size(); k++)
            cnt += m_Motions[k].motions.cycle()->size();
        return cnt;
    }
    u32 LL_FXCount()
    {
        u32 cnt = 0;
        for (u32 k = 0; k < m_Motions.size(); k++)
            cnt += m_Motions[k].motions.fx()->size();
        return cnt;
    }
    accel_map* LL_Motions(u32 slot) { return m_Motions[slot].motions.motion_map(); }
    MotionID ID_Motion(LPCSTR N, u16 slot);
#endif
    u16 LL_MotionsSlotCount() { return (u16)m_Motions.size(); }
    const shared_motions& LL_MotionsSlot(u16 idx) { return m_Motions[idx].motions; }
    CMotionDef* LL_GetMotionDef(MotionID id) { return m_Motions[id.slot].motions.motion_def(id.idx); }
    CMotion* LL_GetRootMotion(MotionID id) { return &m_Motions[id.slot].bone_motions[iRoot]->at(id.idx); }
    CMotion* LL_GetMotion(MotionID id, u16 bone_id) { return &m_Motions[id.slot].bone_motions[bone_id]->at(id.idx); }
    IBlendDestroyCallback* GetBlendDestroyCallback();
    void SetBlendDestroyCallback(IBlendDestroyCallback* cb);
    // Low level interface
    MotionID LL_MotionID(LPCSTR B);
    u16 LL_PartID(LPCSTR B);

    CBlend* LL_PlayFX(u16 bone, MotionID motion, float blendAccrue, float blendFalloff, float Speed, float Power);
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL bMixing, float blendAccrue, float blendFalloff,
        float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam, u8 channel = 0);
    CBlend* LL_PlayCycle(
        u16 partition, MotionID motion, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel = 0);
    void LL_FadeCycle(u16 partition, float falloff, u8 mask_channel = (1 << 0));
    void LL_CloseCycle(u16 partition, u8 mask_channel = (1 << 0));
    void LL_SetChannelFactor(u16 channel, float factor);
    CBlendInstance& LL_GetBlendInstance(u16 bone_id)
    {
        VERIFY(bone_id < LL_BoneCount());
        return blend_instances[bone_id];
    }

    // Main functionality
    void UpdateTracks(); // Update motions
    void LL_UpdateTracks(float dt, bool b_force, bool leave_blends); // Update motions
    void LL_UpdateFxTracks(float dt);
    void DestroyCycle(CBlend& B);

    // cycles
    MotionID ID_Cycle(LPCSTR N);
    MotionID ID_Cycle_Safe(LPCSTR N);
    MotionID ID_Cycle(shared_str N);
    MotionID ID_Cycle_Safe(shared_str N);
    CBlend* PlayCycle(
        LPCSTR N, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr, LPVOID CallbackParam = nullptr, u8 channel = 0);
    CBlend* PlayCycle(
        MotionID M, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr, LPVOID CallbackParam = nullptr, u8 channel = 0);
    CBlend* PlayCycle(u16 partition, MotionID M, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr,
        LPVOID CallbackParam = nullptr, u8 channel = 0);
    // fx'es
    MotionID ID_FX(LPCSTR N);
    MotionID ID_FX_Safe(LPCSTR N);

    CBlend* PlayFX(LPCSTR N, float power_scale);
    CBlend* PlayFX(MotionID M, float power_scale);

    CBlend* PlayFX_Safe(cpcstr N, float power_scale);

    const CPartition& partitions() const { return *m_Partition; };

    u32 mem_usage(bool bInstance) override
    {
        u32 sz = inherited::mem_usage(bInstance) + sizeof(*this) +
            (bInstance && blend_instances ? blend_instances->mem_usage() : 0);
        return sz;
    }

    const BlendSVec& blend_cycle(const u32& bone_part_id) const
    {
        VERIFY(bone_part_id < MAX_PARTS);
        return (blend_cycles[bone_part_id]);
    }

    float get_animation_length(MotionID motion_ID);
};
} // namespace xray::anim
