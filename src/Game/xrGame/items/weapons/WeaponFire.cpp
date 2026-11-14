// WeaponFire.cpp: implementation of the CWeapon class.
// function responsible for firing with CWeapon
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Weapon.h"
#include "effects/ParticlesObject.h"
#include "objects/base/Entity.h"
#include "actor/Actor.h"

#include "effects/ActorEffector.h"
#include "effects/EffectorShot.h"

#include "items/weapons/ballistics/Level_Bullet_Manager.h"


#define FLAME_TIME 0.05f

// _nrand, random_dir - // net1246 (G1b.11): items/weapons/ballistics/Level_bullet_manager_firetrace.cpp (механизм)

float CWeapon::GetWeaponDeterioration() { return conditionDecreasePerShot; };
void CWeapon::FireTrace(const Fvector& P, const Fvector& D)
{
    VERIFY(m_magazine.size());

    CCartridge& l_cartridge = m_magazine.back();
    //	Msg("ammo - %s", l_cartridge.m_ammoSect.c_str());
    VERIFY(u16(-1) != l_cartridge.bullet_material_idx);
    //-------------------------------------------------------------
    bool is_tracer = m_bHasTracers && !!l_cartridge.m_flags.test(CCartridge::cfTracer);
    if (is_tracer && !IsGameTypeSingle())
        is_tracer = is_tracer /*&& (m_magazine.size() % 3 == 0)*/ && !IsSilencerAttached();

    l_cartridge.m_flags.set(CCartridge::cfTracer, is_tracer);
    if (m_u8TracerColorID != u8(-1))
        l_cartridge.param_s.u8ColorID = m_u8TracerColorID;
    //-------------------------------------------------------------
    //повысить изношенность оружия с учетом влияния конкретного патрона
    //	float Deterioration = GetWeaponDeterioration();
    //	Msg("Deterioration = %f", Deterioration);
    ChangeCondition(-GetWeaponDeterioration() * l_cartridge.param_s.impair);

    float fire_disp = 0.f;
    CActor* tmp_actor = NULL;
    if (!IsGameTypeSingle())
    {
        tmp_actor = smart_cast<CActor*>(Level().CurrentControlEntity());
        if (tmp_actor)
        {
            CEntity::SEntityState state;
            tmp_actor->g_State(state);
            if (m_first_bullet_controller.is_bullet_first(state.fVelocity))
            {
                fire_disp = m_first_bullet_controller.get_fire_dispertion();
                m_first_bullet_controller.make_shot();
            }
        }
    }
    if (fsimilar(fire_disp, 0.f))
    {
        // CActor* tmp_actor = smart_cast<CActor*>(Level().CurrentControlEntity());
        if (H_Parent() && (H_Parent() == tmp_actor))
        {
            fire_disp = tmp_actor->GetFireDispertion();
        }
        else
        {
            fire_disp = GetFireDispersion(true);
        }
    }

    // net700: первая пуля очереди актёра (автомат, пистолет; не дробь) - в центр экрана, дальше разброс как есть
    extern int g_wpn_first_shot_center;
    if (m_center_shot && g_wpn_first_shot_center && l_cartridge.param_s.buckShot <= 1 && H_Parent() &&
        smart_cast<CActor*>(H_Parent()))
        fire_disp = 0.f;

    bool SendHit = SendHitAllowed(H_Parent());
    //выстерлить пулю (с учетом возможной стрельбы дробью)
    for (int i = 0; i < l_cartridge.param_s.buckShot; ++i)
    {
        FireBullet(P, D, fire_disp, l_cartridge, H_Parent()->ID(), ID(), SendHit, iAmmoElapsed);
    }

    StartShotParticles();

    if (m_bLightShotEnabled)
        Light_Start();

    // Ammo
    m_magazine.pop_back();
    --iAmmoElapsed;

    VERIFY((u32)iAmmoElapsed == m_magazine.size());
}

void CWeapon::StopShooting()
{
    //	SetPending			(TRUE);

    //принудительно останавливать зацикленные партиклы
    if (m_pFlameParticles && m_pFlameParticles->IsLooped())
        StopFlameParticles();

    bWorking = false;
}

void CWeapon::FireEnd()
{
    CShootingObject::FireEnd();
    StopShotEffector();
}

void CWeapon::StartFlameParticles2()
{
    CShootingObject::StartParticles(m_pFlameParticles2, m_sFlameParticles2.c_str(), get_LastFP2());
}
void CWeapon::StopFlameParticles2() { CShootingObject::StopParticles(m_pFlameParticles2); }
void CWeapon::UpdateFlameParticles2()
{
    if (m_pFlameParticles2)
        CShootingObject::UpdateParticles(m_pFlameParticles2, get_LastFP2());
}
