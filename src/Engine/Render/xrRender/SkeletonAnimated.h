#pragma once

#include "SkeletonCustom.h"
#include "Engine/xrEngine/animation/SkeletonAnimated.h" // net232: анимированная поза - в xrAnimation
#include "Core/xrCore/Animation/SkeletonMotions.hpp"

#include "Engine/xrEngine/api/render/KinematicsAnimated.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace animation = ::xray::anim; // net231: прежнее имя каналов смешивания
using CBlendInstance = ::xray::anim::CBlendInstance; // net232

//*** The visual itself ***************************************************************************
// net232 (M1b.3): фасад. Бленды, слоты движений, части, выборка - в
// xray::anim::SkeletonAnimated; визуал отдаёт игре IKinematicsAnimated и переадресует.
class ECORE_API CKinematicsAnimated : public CKinematics, public IKinematicsAnimated
{
    typedef CKinematics inherited;
    friend class CBoneData;
    friend class CMotionDef;
    friend class CSkeletonX;

public:
    ::xray::anim::SkeletonAnimated& anim() { return static_cast<::xray::anim::SkeletonAnimated&>(*m_pose); }
    const ::xray::anim::SkeletonAnimated& anim() const
    {
        return static_cast<const ::xray::anim::SkeletonAnimated&>(*m_pose);
    }

    // ISkeletonHost
    IKinematicsAnimated* HostAnimated() override { return this; }

    // Calculation
    void LL_BuldBoneMatrixDequatize(const CBoneData* bd, u8 channel_mask, SKeyTable& keys) override
    {
        anim().LL_BuldBoneMatrixDequatize(bd, channel_mask, keys);
    }
    void LL_BoneMatrixBuild(CBoneInstance& bi, const Fmatrix* parent, const SKeyTable& keys) override
    {
        anim().LL_BoneMatrixBuild(bi, parent, keys);
    }

    void LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset) override
    {
        inherited::LL_AddTransformToBone(offset);
    } //--#SM+#--
    void LL_ClearAdditionalTransform(u16 bone_id = BI_NONE) override
    {
        inherited::LL_ClearAdditionalTransform(bone_id);
    } //--#SM+#--

    void OnCalculateBones() override { anim().OnCalculateBones(); }

#if (defined DEBUG || defined _EDITOR)
    std::pair<LPCSTR, LPCSTR> LL_MotionDefName_dbg(MotionID ID) override { return anim().LL_MotionDefName_dbg(ID); }
    void LL_DumpBlends_dbg() override { anim().LL_DumpBlends_dbg(); }
#endif
    u32 LL_PartBlendsCount(u32 bone_part_id) override { return anim().LL_PartBlendsCount(bone_part_id); }
    CBlend* LL_PartBlend(u32 bone_part_id, u32 n) override { return anim().LL_PartBlend(bone_part_id, n); }
    void LL_IterateBlends(IterateBlendsCallback& callback) override { anim().LL_IterateBlends(callback); }

    void SetUpdateTracksCalback(IUpdateTracksCallback* callback) override { anim().SetUpdateTracksCalback(callback); }
    IUpdateTracksCallback* GetUpdateTracksCalback() override { return anim().GetUpdateTracksCalback(); }

    u16 LL_MotionsSlotCount() override { return anim().LL_MotionsSlotCount(); }
    const shared_motions& LL_MotionsSlot(u16 idx) override { return anim().LL_MotionsSlot(idx); }
    CMotionDef* LL_GetMotionDef(MotionID id) override { return anim().LL_GetMotionDef(id); }
    CMotion* LL_GetRootMotion(MotionID id) override { return anim().LL_GetRootMotion(id); }
    CMotion* LL_GetMotion(MotionID id, u16 bone_id) override { return anim().LL_GetMotion(id, bone_id); }
    IBlendDestroyCallback* GetBlendDestroyCallback() override { return anim().GetBlendDestroyCallback(); }
    void SetBlendDestroyCallback(IBlendDestroyCallback* cb) override { anim().SetBlendDestroyCallback(cb); }
    // Low level interface
    MotionID LL_MotionID(LPCSTR B) override { return anim().LL_MotionID(B); }
    u16 LL_PartID(LPCSTR B) override { return anim().LL_PartID(B); }

    CBlend* LL_PlayFX(u16 bone, MotionID motion, float blendAccrue, float blendFalloff, float Speed, float Power)
    {
        return anim().LL_PlayFX(bone, motion, blendAccrue, blendFalloff, Speed, Power);
    }
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL bMixing, float blendAccrue, float blendFalloff,
        float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam, u8 channel = 0) override
    {
        return anim().LL_PlayCycle(
            partition, motion, bMixing, blendAccrue, blendFalloff, Speed, noloop, Callback, CallbackParam, channel);
    }
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam,
        u8 channel = 0) override
    {
        return anim().LL_PlayCycle(partition, motion, bMixIn, Callback, CallbackParam, channel);
    }
    void LL_FadeCycle(u16 partition, float falloff, u8 mask_channel = (1 << 0))
    {
        anim().LL_FadeCycle(partition, falloff, mask_channel);
    }
    void LL_CloseCycle(u16 partition, u8 mask_channel = (1 << 0)) override { anim().LL_CloseCycle(partition, mask_channel); }
    void LL_SetChannelFactor(u16 channel, float factor) override { anim().LL_SetChannelFactor(channel, factor); }
    CBlendInstance& LL_GetBlendInstance(u16 bone_id) { return anim().LL_GetBlendInstance(bone_id); }

    // Main functionality
    void UpdateTracks() override { anim().UpdateTracks(); } // Update motions
    void LL_UpdateTracks(float dt, bool b_force, bool leave_blends) override
    {
        anim().LL_UpdateTracks(dt, b_force, leave_blends);
    } // Update motions
    void LL_UpdateFxTracks(float dt) { anim().LL_UpdateFxTracks(dt); }
    void DestroyCycle(CBlend& B) { anim().DestroyCycle(B); }

    // cycles
    MotionID ID_Cycle(LPCSTR N) override { return anim().ID_Cycle(N); }
    MotionID ID_Cycle_Safe(LPCSTR N) override { return anim().ID_Cycle_Safe(N); }
    MotionID ID_Cycle(shared_str N) override { return anim().ID_Cycle(N); }
    MotionID ID_Cycle_Safe(shared_str N) override { return anim().ID_Cycle_Safe(N); }
    CBlend* PlayCycle(LPCSTR N, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr, LPVOID CallbackParam = nullptr,
        u8 channel = 0) override
    {
        return anim().PlayCycle(N, bMixIn, Callback, CallbackParam, channel);
    }
    CBlend* PlayCycle(MotionID M, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr, LPVOID CallbackParam = nullptr,
        u8 channel = 0) override
    {
        return anim().PlayCycle(M, bMixIn, Callback, CallbackParam, channel);
    }
    CBlend* PlayCycle(u16 partition, MotionID M, BOOL bMixIn = TRUE, PlayCallback Callback = nullptr,
        LPVOID CallbackParam = nullptr, u8 channel = 0) override
    {
        return anim().PlayCycle(partition, M, bMixIn, Callback, CallbackParam, channel);
    }
    // fx'es
    MotionID ID_FX(LPCSTR N) override { return anim().ID_FX(N); }
    MotionID ID_FX_Safe(LPCSTR N) override { return anim().ID_FX_Safe(N); }

    CBlend* PlayFX(LPCSTR N, float power_scale) override { return anim().PlayFX(N, power_scale); }
    CBlend* PlayFX(MotionID M, float power_scale) override { return anim().PlayFX(M, power_scale); }

    CBlend* PlayFX_Safe(cpcstr N, float power_scale) override { return anim().PlayFX_Safe(N, power_scale); }

    const CPartition& partitions() const override { return anim().partitions(); };
    // General "Visual" stuff
    void Load(const char* N, IReader* data, u32 dwFlags) override;
    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return this; }
    IRenderVisual* dcast_RenderVisual() override { return this; }
    IKinematics* dcast_PKinematics() override { return this; }
    CKinematicsAnimated();
    ~CKinematicsAnimated() override;

    const BlendSVec& blend_cycle(const u32& bone_part_id) const
    {
        return anim().blend_cycle(bone_part_id);
    }

    float get_animation_length(MotionID motion_ID) override { return anim().get_animation_length(motion_ID); }
};

// IC CKinematicsAnimated* PKinematicsAnimated(IRender_Visual* V) { return V?V->dcast_PKinematicsAnimated():0; }
IC CKinematicsAnimated* PKinematicsAnimated(IRenderVisual* V)
{
    return V ? (CKinematicsAnimated*)V->dcast_PKinematicsAnimated() : 0;
}
} // namespace xray::render::RENDER_NAMESPACE
