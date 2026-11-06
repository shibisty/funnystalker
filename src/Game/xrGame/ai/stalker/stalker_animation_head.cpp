////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_head.cpp
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager : head animations
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "stalker_animation_manager.h"
#include "ai/stalker/ai_stalker.h"
#include "ai/stalker/ai_stalker_space.h"
#include "ai/sound/sound_player.h"
#include "stalker_animation_data.h"
#include "level/level_game.h" // net1220: домен уровня за швом

void CStalkerAnimationManager::head_play_callback(CBlend* blend)
{
    CAI_Stalker* object = (CAI_Stalker*)blend->CallbackParam;
    VERIFY(object);

    CStalkerAnimationPair& pair = object->animation().head();
    pair.on_animation_end();
}

namespace
{
// net1206: вариант головы - свой у каждого NPC и меняется раз в 15-25 с (выбор стабилен между кадрами, иначе цикл
// перезапускался бы каждый кадр)
const MotionID& head_variant(const xr_vector<MotionID>& pool, const MotionID& fallback, u16 id)
{
    if (pool.size() < 2)
        return fallback;
    const u32 period = 15000 + (u32(id) * 2654435761u >> 20) % 10000;
    const u32 slot = Device.dwTimeGlobal / period;
    return pool[(u32(id) * 40503u + slot * 2246822519u) % pool.size()];
}
} // namespace

MotionID CStalkerAnimationManager::assign_head_animation()
{
    const ANIM_VECTOR& animations0 = m_data_storage->m_head_animations.A;
    const u16 self = object().ID();
    const MotionID idle = head_variant(m_data_storage->m_head_idle, animations0[0], self);
    const MotionID talk = head_variant(m_data_storage->m_head_talk, animations0[1], self);
    const MotionID animations[2] = {idle, talk};

    if (level_game::talk_sound_playing(m_object)) // net1220: окно разговора с этим НПС, реплика звучит
        return (animations[1]);

    CSoundPlayer& sound = object().sound();
    if (!sound.active_sound_count(true))
        return (animations[0]);

    if (!sound.active_sound_type((u32)StalkerSpace::eStalkerSoundMaskMovingInDanger))
        return (animations[1]);

    return (animations[0]);
}
