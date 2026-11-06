////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_data.cpp
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation data
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "stalker_animation_data.h"

CStalkerAnimationData::CStalkerAnimationData(IKinematicsAnimated* skeleton_animated)
{
    m_part_animations.Load(skeleton_animated, "");
    m_head_animations.Load(skeleton_animated, "");
    // net1206: варианты головы (с пропусками, как пулы реакций)
    const auto pool = [skeleton_animated](xr_vector<MotionID>& out, const MotionID& base, pcstr name) {
        out.clear();
        out.push_back(base);
        string128 variant;
        for (int i = 1; i < 64; ++i)
        {
            xr_sprintf(variant, "%s_v%d", name, i);
            const MotionID m = skeleton_animated->ID_Cycle_Safe(variant);
            if (m.valid())
                out.push_back(m);
        }
    };
    if (m_head_animations.A.size() >= 2)
    {
        pool(m_head_idle, m_head_animations.A[0], "head_idle");
        pool(m_head_talk, m_head_animations.A[1], "head_talk");
    }
    m_global_animations.Load(skeleton_animated, "item_");
}
