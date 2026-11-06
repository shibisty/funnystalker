#include "StdAfx.h"
#include "PHCollisionDamageReceiver.h"
#include "Engine/Physics/xrPhysics/IPhysicsShellHolder.h"
#include "Core/xrCore/xr_ini.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Engine/Physics/xrPhysics/PhysicsGeomOps.h" // net240: было Geometry.h (ODE)
#include "Engine/Physics/xrPhysics/PhysicsShell.h"

#include "xrMessages.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "level/Level.h" // net103: урон от столкновения шлёт только сервер
void CPHCollisionDamageReceiver::BoneInsert(u16 id, float k)
{
    R_ASSERT2(FindBone(id) == m_controled_bones.end(), "duplicate bone!");
    m_controled_bones.push_back(SControledBone(id, k));
}
void CPHCollisionDamageReceiver::Init()
{
    CPhysicsShellHolder* sh = PPhysicsShellHolder();
    IKinematics* K = smart_cast<IKinematics*>(sh->Visual());
    CInifile* ini = K->LL_UserData();
    if (ini->section_exist("collision_damage"))
    {
        CInifile::Sect& data = ini->r_section("collision_damage");
        for (const auto& item : data.Data)
        {
            u16 index = K->LL_BoneID(item.first.c_str());
            R_ASSERT3(index != BI_NONE, "Wrong bone name", item.first.c_str());
            const float k = float(atof(item.second.c_str()));
            // net311: кость могла уже попасть сюда псевдонимом элемента Jolt (кость-ребёнок, влитая в её
            // элемент, стояла в секции раньше) - явная строка секции важнее псевдонима
            if (auto it = FindBone(index); it != m_controled_bones.end())
                it->second = k;
            else
                BoneInsert(index, k);
            CODEGeom* og = sh->PPhysicsShell()->get_GeomByID(index);
            // R_ASSERT3(og, "collision damage bone has no physics collision", *item.first);
            if (og)
                PHGeomAddObjectContactCallback(og, DamageReceiverCollisionCallback);
            else if (CPhysicsElement* E = sh->PPhysicsShell()->get_Element(index))
            {
                // net309 (§2.12, шаг 4): оболочка Jolt - геометрий ODE нет, колбэк - на элемент кости
                // (контакт Jolt несёт кость элемента: если кость влита в элемент родителя - урон на него)
                E->add_ObjectContactCallback(DamageReceiverCollisionCallback);
                if (E->m_SelfID != index && FindBone(E->m_SelfID) == m_controled_bones.end())
                    BoneInsert(E->m_SelfID, k);
            }
        }
    }
}

const static float hit_threthhold = 5.f;
void CPHCollisionDamageReceiver::CollisionHit(u16 source_id, u16 bone_id, float power, const Fvector& dir, Fvector& pos)
{
    // net103: столкновение, случившееся ТОЛЬКО в мире клиента, слало отсюда
    // настоящий GE_HIT хосту - единственное место, где клиентская физика
    // меняла авторитетное состояние. А физика у клиента расходится
    // гарантированно: он крутит весь мир ODE каждым кадром и ещё от трёх до
    // семидесяти шагов в коррекции 25 раз в секунду, против состояния,
    // которое сервер присылает 25 раз в секунду. Урон решает сервер.
    if (!OnServer())
        return;

    DAMAGE_BONES_I i = FindBone(bone_id);
    if (i == m_controled_bones.end())
        return;
    power *= i->second;
    if (power < hit_threthhold)
        return;

    NET_Packet P;
    CPhysicsShellHolder* ph = PPhysicsShellHolder();
    SHit HS;

    HS.GenHeader(GE_HIT, ph->ID()); //	ph->u_EventGen(P,GE_HIT,ph->ID());
    HS.whoID = source_id; //	P.w_u16		(ph->ID());
    HS.weaponID = source_id; //	P.w_u16		(source_id);
    HS.dir = dir; //	P.w_dir		(dir);
    HS.power = power; //	P.w_float	(power);
    HS.boneID = s16(bone_id); //	P.w_s16		(s16(bone_id));
    HS.p_in_bone_space = pos; //	P.w_vec3	(pos);
    HS.impulse = 0.f; //	P.w_float	(0.f);
    HS.hit_type = (ALife::eHitTypeStrike); //	P.w_u16		(ALife::eHitTypeStrike);
    HS.Write_Packet(P);

    ph->u_EventSend(P);
}

void CPHCollisionDamageReceiver::Clear()
{
    // IPhysicsShellHolder *sh	=PPhysicsShellHolder	();
    // xr_map<u16,float>::iterator i=m_controled_bones.begin(),e=m_controled_bones.end();
    // for(;e!=i;++i)
    //{
    //	CODEGeom* og= sh->PPhysicsShell()->get_GeomByID(i->first);
    //	if(og)og->set_obj_contact_cb(NULL);
    //}
    m_controled_bones.clear();
}
