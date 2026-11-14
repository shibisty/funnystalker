////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_manager_update.cpp
//	Created 	: 25.02.2003
//  Modified 	: 13.12.2006
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager update cycle
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "stalker_animation_manager.h"
#include "ai/stalker/ai_stalker.h"
#include "objects/base/game_object_space.h"
#include "Engine/xrEngine/script/script_callback_ex.h"
#include "Engine/xrEngine/profiler.h"
#include "stalker_movement_manager_smart_cover.h"
#include <stdexcept> // net1197
#include <typeinfo>

/*IC*/ void CStalkerAnimationManager::play_delayed_callbacks() // XXX: can't compile Release because of "inline"
{
    if (m_call_script_callback)
    {
        m_call_script_callback = false;
        object().callback(GameObject::eScriptAnimation)();
        return;
    }

    if (m_call_global_callback)
    {
        m_call_global_callback = false;
        if (m_global_callback)
            m_global_callback();
        return;
    }
}

IC bool CStalkerAnimationManager::script_callback() const
{
    if (script_animations().empty())
        return (false);

    return (object().callback(GameObject::eScriptAnimation));
}

IC bool CStalkerAnimationManager::need_update() const
{
    if (script_callback())
        return (true);

    return (non_script_need_update());
}

IC void CStalkerAnimationManager::update_tracks()
{
    if (!need_update())
        return;

    m_skeleton_animated->UpdateTracks();
}

#ifdef USE_HEAD_BONE_PART_FAKE
IC void CStalkerAnimationManager::play_script_impl()
{
    clear_unsafe_callbacks();
    global().reset();
    torso().reset();
    legs().reset();

    const CStalkerAnimationScript& selected = assign_script_animation();
    script().animation(selected.animation());
    if (selected.use_movement_controller())
    {
        script().target_matrix(selected.transform(object()));
        if (m_start_new_script_animation)
        {
            m_start_new_script_animation = false;
            if (selected.has_transform() && object().animation_movement())
                object().destroy_anim_mov_ctrl();
        }
    }

    script().play(m_skeleton_animated, script_play_callback, selected.use_movement_controller(),
        selected.local_animation(), false, m_script_bone_part_mask);

    head().animation(assign_head_animation());
    head().play(m_skeleton_animated, head_play_callback, false, false);
}
#else // USE_HEAD_BONE_PART_FAKE
IC void CStalkerAnimationManager::play_script_impl()
{
    clear_unsafe_callbacks();
    global().reset();
    head().reset();
    torso().reset();
    legs().reset();

    const CStalkerAnimationScript& selected = assign_script_animation();
    script().animation(selected.animation());
    script().play(m_skeleton_animated, script_play_callback, selected.use_movement_controller(),
        selected.local_animation(), false, m_script_bone_part_mask);
}
#endif // USE_HEAD_BONE_PART_FAKE

bool CStalkerAnimationManager::play_script()
{
    if (script_animations().empty())
    {
        m_start_new_script_animation = false;
        script().reset();
        return (false);
    }

    play_script_impl();

    return (true);
}

#ifdef USE_HEAD_BONE_PART_FAKE
IC void CStalkerAnimationManager::play_global_impl(const MotionID& animation, bool const& animation_movement_controller)
{
    torso().reset();
    legs().reset();

    global().animation(animation);
    global().play(m_skeleton_animated, global_play_callback, animation_movement_controller, true, false,
        m_script_bone_part_mask, true);

    if (m_global_modifier)
        m_global_modifier(global().blend());

    head().animation(assign_head_animation());
    head().play(m_skeleton_animated, head_play_callback, false, false);
}
#else // USE_HEAD_BONE_PART_FAKE
IC void CStalkerAnimationManager::play_global_impl(const MotionID& animation, bool const& animation_movement_controller)
{
    head().reset();
    torso().reset();
    legs().reset();

    global().animation(animation);
    global().play(m_skeleton_animated, global_play_callback, false, false, false);
}
#endif // USE_HEAD_BONE_PART_FAKE

bool CStalkerAnimationManager::play_global()
{
    bool animation_movement_controller = false;
    const MotionID& global_animation = assign_global_animation(animation_movement_controller);
    if (!global_animation)
    {
        clear_unsafe_callbacks();
        global().reset();
        return (false);
    }

    play_global_impl(global_animation, animation_movement_controller);

    return (true);
}

IC void CStalkerAnimationManager::play_head()
{
    head().animation(assign_head_animation());
    head().play(m_skeleton_animated, head_play_callback, false, false);
}

IC void CStalkerAnimationManager::play_torso()
{
    torso().animation(assign_torso_animation());
    torso().play(m_skeleton_animated, torso_play_callback, false, false);
}

void CStalkerAnimationManager::play_legs()
{
    float speed = 0.f;
    bool first_time = !legs().animation();
    bool result = legs().animation(assign_legs_animation());

    if (!first_time && !result && legs().blend())
    {
        float amount = legs().blend()->blendAmount;
        m_previous_speed = (m_target_speed - m_previous_speed) * amount + m_previous_speed;
    }

    legs().play(m_skeleton_animated, legs_play_callback, false, false, !fis_zero(m_target_speed));

    if (result && legs().blend())
    {
        float amount = legs().blend()->blendAmount;
        speed = (m_target_speed - m_previous_speed) * amount + m_previous_speed;
    }

    if (fis_zero(speed))
        return;

    if (!legs().blend())
        return;

    object().movement().setup_speed_from_animation(speed);
}

void CStalkerAnimationManager::set_remote_animations(const u32 (&animations)[5])
{
    for (size_t i = 0; i < 5; ++i)
        m_remote_animation[i] = animations[i];
    m_remote_animations = true;
}

void CStalkerAnimationManager::play_remote(
    CStalkerAnimationPair& pair, u32 animation, PlayCallback callback, bool continue_interrupted)
{
    MotionID id;
    id.val = animation;
    if (!id.valid())
    {
        pair.reset();
        return;
    }
    pair.animation(id);
    pair.play(m_skeleton_animated, callback, false, false, continue_interrupted);
}

// Тот же порядок, что в update_impl(): script перекрывает всё, global -
// торс и ноги, иначе три части по отдельности. Отличие одно: анимации не
// выбираются, а берутся из последнего кадра с хоста. Скриптовые и глобальные
// играют без контроллера движения - положение и так идёт по сети; если у
// анимации есть флаг движения, play_global_animation включит контроллер сам,
// и на её время XFORM ведёт она.
void CStalkerAnimationManager::update_remote()
{
    if (!object().g_Alive())
        return;

    update_tracks();
    play_delayed_callbacks();

    MotionID script_animation;
    script_animation.val = m_remote_animation[4];
    MotionID global_animation;
    global_animation.val = m_remote_animation[0];

    if (script_animation.valid())
    {
        clear_unsafe_callbacks();
        global().reset();
        torso().reset();
        legs().reset();
        script().animation(script_animation);
        script().play(m_skeleton_animated, script_play_callback, false, true, false, m_script_bone_part_mask);
        play_remote(head(), m_remote_animation[1], head_play_callback, false);
        return;
    }

    script().reset();
    if (global_animation.valid())
    {
        torso().reset();
        legs().reset();
        global().animation(global_animation);
        global().play(m_skeleton_animated, global_play_callback, false, true, false, m_script_bone_part_mask, true);
        play_remote(head(), m_remote_animation[1], head_play_callback, false);
        return;
    }

    global().reset();
    play_remote(head(), m_remote_animation[1], head_play_callback, false);
    play_remote(torso(), m_remote_animation[2], torso_play_callback, false);
    play_remote(legs(), m_remote_animation[3], legs_play_callback, !standing());
    torso().synchronize(m_skeleton_animated, m_legs);
}

void CStalkerAnimationManager::update_impl()
{
    if (!object().g_Alive())
        return;

    if (m_remote_animations)
    {
        update_remote();
        return;
    }

    update_tracks();
    play_delayed_callbacks();

    if (play_script())
        return;

    if (play_global())
        return;

    play_head();
    play_torso();
    play_legs();

    torso().synchronize(m_skeleton_animated, m_legs);
}

namespace
{
// net1197: catch (...) при /EHa глотает и access violation - в лог шли только имя визуала и ID. Теперь: код и адрес
// исключения (SEH), имя текущей скриптовой анимации - чтобы видеть, какой клип и где ломает менеджер.
#ifdef _WIN32
int stalker_animation_fault(unsigned code, EXCEPTION_POINTERS* ep, pcstr visual, u32 id, pcstr anim)
{
    Msg("! error in stalker with visual %s and ID %u: exception 0x%08X at %p, script animation '%s'", visual, id, code,
        ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : nullptr, anim ? anim : "-");
    return EXCEPTION_EXECUTE_HANDLER;
}
// C++-исключения - с типом и текстом (std::exception::what, luabind::error, THROW* - текст); дальше - наверх
void stalker_animation_update_cpp(CStalkerAnimationManager& manager, pcstr visual, u32 id, pcstr anim)
{
    try
    {
        manager.update_impl();
    }
    catch (const std::exception& e)
    {
        Msg("! error in stalker with visual %s and ID %u: C++ exception %s: %s (script animation '%s')", visual, id,
            typeid(e).name(), e.what(), anim ? anim : "-");
        throw;
    }
    catch (pcstr text)
    {
        Msg("! error in stalker with visual %s and ID %u: thrown text: %s (script animation '%s')", visual, id, text,
            anim ? anim : "-");
        throw;
    }
}
bool stalker_animation_update_guarded(CStalkerAnimationManager& manager, pcstr visual, u32 id, pcstr anim)
{
    __try
    {
        stalker_animation_update_cpp(manager, visual, id, anim);
        return true;
    }
    __except (stalker_animation_fault(GetExceptionCode(), GetExceptionInformation(), visual, id, anim))
    {
        return false;
    }
}
#endif
} // namespace

void CStalkerAnimationManager::update()
{
    START_PROFILE("stalker/client_update/animations")
    try
    {
#ifdef _WIN32
        pcstr anim = nullptr;
#ifdef DEBUG // net1254: LL_MotionDefName_dbg есть только в DEBUG (IKinematicsAnimated); без него - без имени анимации
        if (!script_animations().empty() && script_animations().front().animation())
            anim = m_skeleton_animated->LL_MotionDefName_dbg(script_animations().front().animation()).first;
#endif
        if (!stalker_animation_update_guarded(*this, object().cNameVisual().c_str(), object().ID(), anim))
            throw std::runtime_error("stalker animation update fault");
#else
        update_impl();
#endif
    }
    catch (...)
    {
        Msg("! error in stalker with visual %s and ID %u", object().cNameVisual().c_str(), object().ID());
        /* avo: prevent game from crashing */
        head().reset();
        torso().reset();
        legs().reset();
        global().reset();
        return;
        // throw;
        /* avo: end */
    }
    STOP_PROFILE
}
