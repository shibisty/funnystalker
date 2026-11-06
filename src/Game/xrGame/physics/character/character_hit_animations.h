#pragma once
class CEntityAlive;
class IKinematics;

#include "Engine/xrEngine/api/render/KinematicsAnimated.h"
class character_hit_animation_controller
{
public:
    void SetupHitMotions(IKinematicsAnimated& ca);
    void PlayHitMotion(const Fvector& dir, const Fvector& bone_pos, u16 bi, CEntityAlive& ea) const;
    void GetBaseMatrix(Fmatrix& m, CEntityAlive& ea) const;

private:
    bool IsEffected(u16 bi, IKinematics& ca) const;

protected:
private:
    //
    u16 base_bone;
    // net1200: у каждой реакции - пул: родное движение (`hitback17`) и варианты данных `<имя>_v1.._vN` из
    // подключённых наборов (animation_packs.ltx; FC2 - `ext-mv/tools/retarget-fc2.ts`), выбор случайный на попадание
    using motion_pool = xr_vector<MotionID>;
    motion_pool bkhit_motion;
    motion_pool fvhit_motion;
    motion_pool rthit_motion;
    motion_pool lthit_motion;
    motion_pool turn_right;
    motion_pool turn_left;
    motion_pool all_shift_down;
    motion_pool hit_downl;
    motion_pool hit_downr;
    static const u16 num_anims = 9;
    // mutable u32							block_times[num_anims];
    mutable CBlend* block_blends[num_anims];
    //
};
