
#include "StdAfx.h"

#include "PHMovementControl.h"

// extern	class CPHWorld	*ph_world;
#include "Engine/Physics/xrPhysics/IPHCharacter.h" // net240: было PHCharacter.h (ODE)
#include "Engine/Physics/xrPhysics/IPhysicsShellHolder.h"
// net375: см. PHMovementControl.h. Присел в воздухе - ноги вверх (капсула внутри прежней, место
// есть всегда); встал - ноги вниз, если под ними свободно (иначе - ActivateBoxDynamic, как на земле).
bool CPHMovementControl::ActivateBoxAir(u32 id)
{
    if (!CharacterExist() || m_character->PhysicsRefObject()->ObjectPPhysicsShell())
        return false;
    if (BoxID() == id)
        return true;
    const Fvector size = {boxes[id].x2 - boxes[id].x1, boxes[id].y2 - boxes[id].y1, boxes[id].z2 - boxes[id].z1};
    if (m_character->TryBoxJolt(size, true) != 1)
        return false;
    ActivateBox(id);
    trying_times[id] = u32(-1);
    return true;
}

bool CPHMovementControl::ActivateBoxDynamic(
    u32 id, int num_it /*=8*/, int num_steps /*5*/, float resolve_depth /*=0.01f*/)
{
    bool character_exist = CharacterExist();
    if (character_exist && trying_times[id] != u32(-1))
    {
        // Fvector dif;dif.sub(trying_poses[id],cast_fv(dBodyGetPosition(m_character->get_body())));
        Fvector character_body_pos;
        m_character->get_body_position(character_body_pos);
        Fvector dif;
        dif.sub(trying_poses[id], character_body_pos);
        if (Device.dwTimeGlobal - trying_times[id] < 500 && dif.magnitude() < 0.05f)
            return false;
    }
    if (!m_character || m_character->PhysicsRefObject()->ObjectPPhysicsShell())
        return false;
    u32 old_id = BoxID();

    bool character_disabled = character_exist && !m_character->IsEnabled();

    if (character_exist && id == old_id)
        return true;

    // net303 (P4.2): актёр на Jolt - место под новый размер проверяет капсула Jolt (TryBoxJolt), без ODE
    if (character_exist)
    {
        const Fvector size = {boxes[id].x2 - boxes[id].x1, boxes[id].y2 - boxes[id].y1, boxes[id].z2 - boxes[id].z1};
        const int fits = m_character->TryBoxJolt(size);
        if (fits >= 0)
        {
            if (fits)
            {
                ActivateBox(id);
                trying_times[id] = u32(-1);
            }
            else
            {
                trying_times[id] = Device.dwTimeGlobal;
                m_character->GetBodyPosition(trying_poses[id]);
            }
            return fits == 1;
        }
    }

    if (!character_exist)
    {
        CreateCharacter();
    }

    Fvector vel;
    Fvector pos;

    GetCharacterVelocity(vel);

    GetCharacterPosition(pos);

    bool ret = ::ActivateBoxDynamic(this, character_exist, id, num_it, num_steps, resolve_depth);

    if (!ret)
    {
        if (!character_exist)
            DestroyCharacter();
        else if (character_disabled)
            m_character->Disable();
        ActivateBox(old_id);
        SetVelocity(vel);
        if (m_character)
            m_character->fix_body_rotation();
        // dBodyID b= !m_character ? 0 : m_character->get_body();//GetBody();
        // if(b)
        //{
        //	dMatrix3 R;
        //	dRSetIdentity (R);
        //	dBodySetAngularVel(b,0.f,0.f,0.f);
        //	dBodySetRotation(b,R);
        //}

        SetPosition(pos);

        // Msg("can not activate!");
    }
    else
    {
        ActivateBox(id);
        // Msg("activate!");
    }

    //	SetOjectContactCallback(saved_callback);
    //	saved_callback=0;
    SetVelocity(vel);

    if (!ret && character_exist)
    {
        trying_times[id] = Device.dwTimeGlobal;

        // trying_poses[id].set(cast_fv(dBodyGetPosition(m_character->get_body())));
        m_character->GetBodyPosition(trying_poses[id]); //.set(cast_fv(dBodyGetPosition(m_character->get_body())));
    }
    else
    {
        trying_times[id] = u32(-1);
    }
    return ret;
}
