#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA

#include "character_hit_animations.h"

#include "character_hit_animations_params.h"
#include "objects/base/entity_alive.h"

#include "Engine/xrEngine/api/render/Kinematics.h"
#include "animation_utils.h"
#ifdef DEBUG
#include "debug/PHDebug.h"
#endif

XRGAMEPLAY_DATA hit_animation_global_params ghit_anims_params;

XRGAMEPLAY_DATA int tune_hit_anims = 0;
static hit_animation_global_params g_params;

hit_animation_global_params::hit_animation_global_params()
{
    power_factor = 2.000000f;
    rotational_power_factor = 3.000000f;
    side_sensitivity_threshold = 0.200000f;
    anim_channel_factor = 3.000000f;

    block_blend = 0.500000f;
    reduce_blend = 0.800000f;
    reduce_power_factor = 0.500000f;
}

void character_hit_animation_controller::SetupHitMotions(IKinematicsAnimated& ca)
{
    // IKinematicsAnimated* ca = smart_cast<IKinematicsAnimated*>(m_EntityAlife.Visual());
    /*
    bkhit_motion= ca.LL_MotionID("hitback");	//hitback2.skl
    fvhit_motion= ca.LL_MotionID("hitfront");
    rthit_motion= ca.LL_MotionID("hitright");
    lthit_motion= ca.LL_MotionID("hitleft");
*/
    if (tune_hit_anims)
        g_params = ghit_anims_params;

    // net1200: родное движение + варианты `<имя>_v1.._v63`; net1205: с пропусками (наборы нумеруют своими
    // диапазонами: FC2 1..40, Metro 41..)
    const auto pool = [&ca](motion_pool& out, pcstr name) {
        out.clear();
        const MotionID base = ca.LL_MotionID(name);
        if (base.valid())
            out.push_back(base);
        string128 variant;
        for (int i = 1; i < 64; ++i)
        {
            xr_sprintf(variant, "%s_v%d", name, i);
            const MotionID m = ca.ID_Cycle_Safe(variant);
            if (m.valid())
                out.push_back(m);
        }
    };
    pool(bkhit_motion, "hitback17"); // hitback2.skl
    pool(fvhit_motion, "hitfront17");
    pool(rthit_motion, "hitf_right17"); // hitright
    pool(lthit_motion, "hitf_left17"); // hitleft

    pool(turn_right, "hit_right_shoulder17");
    pool(turn_left, "hit_left_shoulder17");

    pool(all_shift_down, "hitf_down17");
    pool(hit_downl, "hit_downl");
    pool(hit_downr, "hit_downr");

    base_bone = smart_cast<IKinematics*>(&ca)->LL_BoneID("bip01_spine1"); // bip01_spine1
    for (u16 i = 0; num_anims > i; ++i)
        block_blends[i] = 0;
}

IC void set_blend_params(CBlend* B)
{
    if (!B)
        return;
    B->blendAmount = 1.0;
}

IC void play_cycle(IKinematicsAnimated* CA, const xr_vector<MotionID>& pool, u8 channel, CBlend*& blend_block, float base_power)
{
    if (pool.empty())
        return;
    const MotionID& m = pool.size() == 1 ? pool.front() : pool[::Random.randI(int(pool.size()))]; // net1200
    if (!m.valid())
        return;

    const BOOL mixin = TRUE;
    float power = base_power;
    if (blend_block && blend_block->blend_state() != CBlend::eFREE_SLOT)
    {
        float blend_pecent = blend_block->timeCurrent / blend_block->timeTotal;
        if (blend_pecent < g_params.block_blend)
            return;
        if (blend_pecent < g_params.reduce_blend)
            power *= g_params.reduce_power_factor;
    }
    CBlend* B = (CA->PlayCycle(m, mixin, 0, 0, channel));
    if (B)
    {
        B->blendAmount = power;
        B->blendPower = power;
    }
    blend_block = B;
}

void character_hit_animation_controller::PlayHitMotion(
    const Fvector& dir, const Fvector& bone_pos, u16 bi, CEntityAlive& ea) const
{
    IRenderVisual* pV = ea.Visual();
    IKinematicsAnimated* CA = smart_cast<IKinematicsAnimated*>(pV);
    IKinematics* K = smart_cast<IKinematics*>(pV);

    // play_cycle(CA,all_shift_down,1,block_times[6],1) ;
    if (!(K->LL_BoneCount() > bi))
        return;

    Fvector dr = dir;
    Fmatrix m;
    GetBaseMatrix(m, ea);

#ifdef DEBUG
    if (ph_dbg_draw_mask1.test(phDbgHitAnims))
    {
        DBG_OpenCashedDraw();
        DBG_DrawLine(m.c, Fvector().sub(m.c, Fvector().mul(dir, 1.5)), color_xrgb(255, 0, 255));
        DBG_ClosedCashedDraw(1000);
    }
#endif

    m.invert();
    m.transform_dir(dr);
    //
    Fvector hit_point;
    K->LL_GetTransform(bi).transform_tiny(hit_point, bone_pos);
    ea.XFORM().transform_tiny(hit_point);
    m.transform_tiny(hit_point);
    Fvector torqu;
    torqu.crossproduct(dr, hit_point);
    hit_point.x = 0;

    float rotational_ammount =
        hit_point.magnitude() * g_params.power_factor * g_params.rotational_power_factor; //_abs(torqu.x)

    if (torqu.x < 0)
        play_cycle(CA, hit_downr, 3, block_blends[7], 1);
    else
        play_cycle(CA, hit_downl, 3, block_blends[6], 1);

    if (!IsEffected(bi, *K))
        return;
    if (torqu.x < 0)
        play_cycle(CA, turn_right, 2, block_blends[4], rotational_ammount);
    else
        play_cycle(CA, turn_left, 2, block_blends[5], rotational_ammount);

    // CA->LL_SetChannelFactor(3,rotational_ammount);

    dr.x = 0;
    dr.normalize_safe();

    dr.mul(g_params.power_factor);
    if (dr.y > g_params.side_sensitivity_threshold)
        play_cycle(CA, rthit_motion, 2, block_blends[0], _abs(dr.y));
    else if (dr.y < -g_params.side_sensitivity_threshold)
        play_cycle(CA, lthit_motion, 2, block_blends[1], _abs(dr.y));

    if (dr.z < 0.f)
        play_cycle(CA, fvhit_motion, 2, block_blends[2], _abs(dr.z));
    else
        play_cycle(CA, bkhit_motion, 2, block_blends[3], _abs(dr.z));

    CA->LL_SetChannelFactor(2, g_params.anim_channel_factor);
}

bool character_hit_animation_controller::IsEffected(u16 bi, IKinematics& ca) const
{
    return find_in_parents(base_bone, bi, ca);
    /*
    u16 root = ca.LL_GetBoneRoot();
    for( ; bi != root && bi != BI_NONE ; )
    {
        CBoneData &bd	= ca.LL_GetData(bi);
        if(bi == base_bone)
            return true;
        bi = bd.GetParentID();
    }
    return false;
    */
}

void character_hit_animation_controller::GetBaseMatrix(Fmatrix& m, CEntityAlive& ea) const
{
    IKinematics* CA = smart_cast<IKinematics*>(ea.Visual());
    m.mul_43(ea.XFORM(), CA->LL_GetTransform(base_bone));
}
