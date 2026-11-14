#include "StdAfx.h"
#include "WeaponShotgun.h"
#include "entities/clsid_game.h" // net1312
#include "objects/base/Entity.h"
#include "effects/ParticlesObject.h"
#include "Engine/xrEngine/xr_level_controller.h"
#include "inventory/Inventory.h"
#include "level/Level.h"
#include "actor/Actor.h"
#include "ExplosiveRocket.h" // net1341 (было WeaponRG6.cpp)
#include "Engine/Physics/xrPhysics/MathUtils.h"
#include "inventory/InventoryOwner.h"

CWeaponShotgun::CWeaponShotgun()
{
    m_eSoundClose = ESoundTypes(SOUND_TYPE_WEAPON_SHOOTING);
    m_eSoundAddCartridge = ESoundTypes(SOUND_TYPE_WEAPON_SHOOTING);
}

CWeaponShotgun::~CWeaponShotgun() {}
void CWeaponShotgun::net_Destroy() { inherited::net_Destroy(); }
void CWeaponShotgun::Load(LPCSTR section)
{
    inherited::Load(section);
    // net1312: двустволка (было CWeaponBM16::Load)
    m_anim_by_rounds = pSettings->read_if_exists<bool>(section, "anim_by_rounds",
        CLS_ID == CLSID_OBJECT_W_BM16 || CLS_ID == xray::make_clsid("WP_BM16 "));
    if (pSettings->line_exist(section, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(section, "blueprint");
        if (pSettings->section_exist(bp))
            m_anim_by_rounds = pSettings->read_if_exists<bool>(bp, "weapon.anim_by_rounds", m_anim_by_rounds);
    }
    if (m_anim_by_rounds)
        m_sounds.LoadSound(section, "snd_reload_1", "sndReload1", true, m_eSoundShot);

    if (pSettings->line_exist(section, "tri_state_reload"))
    {
        m_bTriStateReload = !!pSettings->r_bool(section, "tri_state_reload");
    };
    if (m_bTriStateReload)
    {
        m_sounds.LoadSound(section, "snd_open_weapon", "sndOpen", false, m_eSoundOpen);

        m_sounds.LoadSound(section, "snd_add_cartridge", "sndAddCartridge", false, m_eSoundAddCartridge);

        m_sounds.LoadSound(section, "snd_close_weapon", "sndClose", false, m_eSoundClose);
    };
}

void CWeaponShotgun::switch2_Fire()
{
    inherited::switch2_Fire();
    bWorking = false;
}

bool CWeaponShotgun::Action(u16 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;

    if (m_bTriStateReload && GetState() == eReload && cmd == kWPN_FIRE && flags & CMD_START &&
        m_sub_state == eSubstateReloadInProcess) //остановить перезагрузку
    {
        AddCartridge(1);
        m_sub_state = eSubstateReloadEnd;
        return true;
    }
    return false;
}

void CWeaponShotgun::OnAnimationEnd(u32 state)
{
    if (!m_bTriStateReload || state != eReload)
        return inherited::OnAnimationEnd(state);

    switch (m_sub_state)
    {
    case eSubstateReloadBegin:
    {
        m_sub_state = eSubstateReloadInProcess;
        SwitchState(eReload);
    }
    break;

    case eSubstateReloadInProcess:
    {
        if (0 != AddCartridge(1))
        {
            m_sub_state = eSubstateReloadEnd;
        }
        SwitchState(eReload);
    }
    break;

    case eSubstateReloadEnd:
    {
        m_sub_state = eSubstateReloadBegin;
        SwitchState(eIdle);
    }
    break;
    };
}

void CWeaponShotgun::Reload()
{
    if (m_bTriStateReload)
    {
        TriStateReload();
    }
    else
        inherited::Reload();
}

void CWeaponShotgun::TriStateReload()
{
    if (m_magazine.size() == (u32)m_mag->size || !HaveCartridgeInInventory(1))
        return;
    CWeapon::Reload();
    m_sub_state = eSubstateReloadBegin;
    SwitchState(eReload);
}

void CWeaponShotgun::OnStateSwitch(u32 S, u32 oldState)
{
    if (!m_bTriStateReload || S != eReload)
    {
        inherited::OnStateSwitch(S, oldState);
        return;
    }

    CWeapon::OnStateSwitch(S, oldState);

    if (m_magazine.size() == (u32)m_mag->size || !HaveCartridgeInInventory(1))
    {
        switch2_EndReload();
        m_sub_state = eSubstateReloadEnd;
        return;
    };

    switch (m_sub_state)
    {
    case eSubstateReloadBegin:
        if (HaveCartridgeInInventory(1))
            switch2_StartReload();
        break;
    case eSubstateReloadInProcess:
        if (HaveCartridgeInInventory(1))
            switch2_AddCartgidge();
        break;
    case eSubstateReloadEnd: switch2_EndReload(); break;
    };
}

void CWeaponShotgun::switch2_StartReload()
{
    PlaySound("sndOpen", get_LastFP());
    PlayAnimOpenWeapon();
    SetPending(TRUE);
}

void CWeaponShotgun::switch2_AddCartgidge()
{
    PlaySound("sndAddCartridge", get_LastFP());
    PlayAnimAddOneCartridgeWeapon();
    SetPending(TRUE);
}

void CWeaponShotgun::switch2_EndReload()
{
    SetPending(FALSE);
    PlaySound("sndClose", get_LastFP());
    PlayAnimCloseWeapon();
}

void CWeaponShotgun::PlayAnimOpenWeapon()
{
    VERIFY(GetState() == eReload);
    PlayHUDMotion("anm_open", "anim_open_weapon", FALSE, this, GetState());
}
void CWeaponShotgun::PlayAnimAddOneCartridgeWeapon()
{
    VERIFY(GetState() == eReload);
    PlayHUDMotion("anm_add_cartridge", "anim_add_cartridge", FALSE, this, GetState());
}
void CWeaponShotgun::PlayAnimCloseWeapon()
{
    VERIFY(GetState() == eReload);

    PlayHUDMotion("anm_close", "anim_close_weapon", FALSE, this, GetState());
}

bool CWeaponShotgun::HaveCartridgeInInventory(u8 cnt)
{
    if (unlimited_ammo())
        return true;
    if (!m_pInventory)
        return false;

    u32 ac = GetAmmoCount(m_ammoType);
    if (ac < cnt)
    {
        for (u8 i = 0; i < u8(m_mag->ammo_types.size()); ++i)
        {
            if (m_ammoType == i)
                continue;
            ac += GetAmmoCount(i);
            if (ac >= cnt)
            {
                m_ammoType = i;
                break;
            }
        }
    }
    return ac >= cnt;
}

// net1341: было CWeaponRG6::AddCartridge - на каждый заряженный патрон своя ракета
u8 CWeaponShotgun::AddCartridge(u8 cnt)
{
    const u8 t = add_cartridge_base(cnt);
    if (m_rocket != rocket_mode::drum)
        return t;
    u8 k = cnt - t;
    shared_str fake_grenade_name = pSettings->r_string(m_mag->ammo_types[m_ammoType].c_str(), "fake_grenade_name");
    while (k)
    {
        --k;
        CRocketLauncher::SpawnRocket(fake_grenade_name.c_str(), this);
    }
    return k;
}

u8 CWeaponShotgun::add_cartridge_base(u8 cnt)
{
    if (IsMisfire())
        bMisfire = false;

    if (m_set_next_ammoType_on_reload != undefined_ammo_type)
    {
        m_ammoType = m_set_next_ammoType_on_reload;
        m_set_next_ammoType_on_reload = undefined_ammo_type;
    }

    if (!HaveCartridgeInInventory(1))
        return 0;

    m_pCurrentAmmo = smart_cast<CWeaponAmmo*>(m_pInventory->GetAny(m_mag->ammo_types[m_ammoType].c_str()));
    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    if (m_DefaultCartridge.m_LocalAmmoType != m_ammoType)
        m_DefaultCartridge.Load(m_mag->ammo_types[m_ammoType].c_str(), m_ammoType);

    CCartridge l_cartridge = m_DefaultCartridge;
    while (cnt)
    {
        if (!unlimited_ammo())
        {
            if (!m_pCurrentAmmo->Get(l_cartridge))
                break;
        }
        --cnt;
        ++iAmmoElapsed;
        l_cartridge.m_LocalAmmoType = m_ammoType;
        m_magazine.push_back(l_cartridge);
        //		m_fCurrentCartirdgeDisp = l_cartridge.m_kDisp;
    }

    VERIFY((u32)iAmmoElapsed == m_magazine.size());

    //выкинуть коробку патронов, если она пустая
    if (m_pCurrentAmmo && !m_pCurrentAmmo->m_boxCurr && OnServer())
        m_pCurrentAmmo->SetDropManual(TRUE);

    return cnt;
}

void CWeaponShotgun::net_Export(NET_Packet& P)
{
    inherited::net_Export(P);
    P.w_u8(u8(m_magazine.size()));
    for (u32 i = 0; i < m_magazine.size(); i++)
    {
        CCartridge& l_cartridge = *(m_magazine.begin() + i);
        P.w_u8(l_cartridge.m_LocalAmmoType);
    }
}

void CWeaponShotgun::net_Import(NET_Packet& P)
{
    inherited::net_Import(P);
    u8 AmmoCount = P.r_u8();
    for (u32 i = 0; i < AmmoCount; i++)
    {
        u8 LocalAmmoType = P.r_u8();
        if (i >= m_magazine.size())
            continue;
        CCartridge& l_cartridge = *(m_magazine.begin() + i);
        if (LocalAmmoType == l_cartridge.m_LocalAmmoType)
            continue;
#ifdef DEBUG
        Msg("! %s reload to %s", l_cartridge.m_ammoSect.c_str(), m_mag->ammo_types[LocalAmmoType].c_str());
#endif
        l_cartridge.Load(m_mag->ammo_types[LocalAmmoType].c_str(), LocalAmmoType);
    }
}

// net1312 (G4.29): бывший CWeaponBM16 - у обычного дробовика поведение базы
void CWeaponShotgun::PlayAnimShoot()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayAnimShoot();
        return;
    }

    switch (m_magazine.size())
    {
    case 1: PlayHUDMotion("anm_shot_1", "anim_shoot_1", FALSE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_shot_2", "anim_shoot", FALSE, this, GetState()); break;
    }
}

void CWeaponShotgun::PlayAnimReload()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayAnimReload();
        return;
    }

    bool b_both = HaveCartridgeInInventory(2);

    VERIFY(GetState() == eReload);

    if ((m_magazine.size() == 1 || !b_both) &&
        (m_set_next_ammoType_on_reload == undefined_ammo_type || m_ammoType == m_set_next_ammoType_on_reload))
        PlayHUDMotion("anm_reload_1", "anim_reload_1", TRUE, this, GetState());
    else
        PlayHUDMotion("anm_reload_2", "anim_reload", TRUE, this, GetState());
}

void CWeaponShotgun::PlayReloadSound()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayReloadSound();
        return;
    }

    if (m_magazine.size() == 1)
        PlaySound("sndReload1", get_LastFP());
    else
        PlaySound("sndReload", get_LastFP());
}

void CWeaponShotgun::PlayAnimIdle()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayAnimIdle();
        return;
    }

    if (TryPlayAnimIdle())
        return;

    if (IsZoomed())
    {
        switch (m_magazine.size())
        {
        case 0: { PlayHUDMotion("anm_idle_aim_0", "anim_idle", TRUE, NULL, GetState());
        }
        break;
        case 1: { PlayHUDMotion("anm_idle_aim_1", "anim_zoomed_idle_1", TRUE, NULL, GetState());
        }
        break;
        case 2: { PlayHUDMotion("anm_idle_aim_2", "anim_zoomedidle_2", TRUE, NULL, GetState());
        }
        break;
        };
    }
    else
    {
        switch (m_magazine.size())
        {
        case 0: { PlayHUDMotion("anm_idle_0", "anim_idle", TRUE, NULL, GetState());
        }
        break;
        case 1: { PlayHUDMotion("anm_idle_1", "anim_idle_1", TRUE, NULL, GetState());
        }
        break;
        case 2: { PlayHUDMotion("anm_idle_2", "anim_idle_2", TRUE, NULL, GetState());
        }
        break;
        };
    }
}

void CWeaponShotgun::PlayAnimIdleMoving()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayAnimIdleMoving();
        return;
    }

    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_idle_moving_0", "anim_idle", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_idle_moving_1", "anim_idle_1", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_idle_moving_2", "anim_idle_2", TRUE, this, GetState()); break;
    }
}

void CWeaponShotgun::PlayAnimIdleSprint()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayAnimIdleSprint();
        return;
    }

    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_idle_sprint_0", "anim_idle", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_idle_sprint_1", "anim_idle_1", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_idle_sprint_2", "anim_idle_2", TRUE, this, GetState()); break;
    }
}

void CWeaponShotgun::PlayAnimShow()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayAnimShow();
        return;
    }

    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_show_0", "anim_draw", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_show_1", "anim_draw", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_show_2", "anim_draw", TRUE, this, GetState()); break;
    }
}

void CWeaponShotgun::PlayAnimHide()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayAnimHide();
        return;
    }

    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_hide_0", "anim_holster", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_hide_1", "anim_holster", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_hide_2", "anim_holster", TRUE, this, GetState()); break;
    }
}

void CWeaponShotgun::PlayAnimBore()
{
    if (!m_anim_by_rounds)
    {
        inherited::PlayAnimBore();
        return;
    }

    switch (m_magazine.size())
    {
    case 0: PlayHUDMotion("anm_bore_0", "anim_idle", TRUE, this, GetState()); break;
    case 1: PlayHUDMotion("anm_bore_1", "anim_idle_1", TRUE, this, GetState()); break;
    case 2: PlayHUDMotion("anm_bore_2", "anim_idle_2", TRUE, this, GetState()); break;
    }
}


// net1341 (G4.43): барабанный гранатомёт - тела бывшего CWeaponRG6 (только при rocket_mode drum)
bool CWeaponShotgun::net_Spawn(CSE_Abstract* DC)
{
    const bool l_res = inherited::net_Spawn(DC);
    if (!l_res || m_rocket != rocket_mode::drum)
        return l_res;

    if (iAmmoElapsed && !getCurrentRocket())
    {
        shared_str grenade_name = m_mag->ammo_types[0];
        shared_str fake_grenade_name = pSettings->r_string(grenade_name, "fake_grenade_name");
        if (fake_grenade_name.size())
        {
            int k = iAmmoElapsed;
            while (k)
            {
                k--;
                CRocketLauncher::SpawnRocket(fake_grenade_name.c_str(), this);
            }
        }
    }
    return l_res;
}

void CWeaponShotgun::FireStart()
{
    if (m_rocket != rocket_mode::drum)
    {
        inherited::FireStart();
        return;
    }
    if (GetState() == eIdle && getRocketCount())
    {
        inherited::FireStart();

        Fvector p1, d;
        p1.set(get_LastFP());
        d.set(get_LastFD());

        CEntity* E = smart_cast<CEntity*>(H_Parent());
        if (E)
            E->g_fireParams(this, p1, d);

        Fmatrix launch_matrix;
        launch_matrix.identity();
        launch_matrix.k.set(d);
        Fvector::generate_orthonormal_basis(launch_matrix.k, launch_matrix.j, launch_matrix.i);
        launch_matrix.c.set(p1);

        if (IsGameTypeSingle() && IsZoomed() && smart_cast<CActor*>(H_Parent()))
        {
            H_Parent()->setEnabled(FALSE);
            setEnabled(FALSE);

            collide::rq_result RQ;
            BOOL HasPick = Level().ObjectSpace.RayPick(p1, d, 300.0f, collide::rqtStatic, RQ, this);

            setEnabled(TRUE);
            H_Parent()->setEnabled(TRUE);

            if (HasPick)
            {
                Fvector Transference;
                Transference.mul(d, RQ.range);
                Fvector res[2];
                u8 canfire0 = TransferenceAndThrowVelToThrowDir(
                    Transference, CRocketLauncher::m_fLaunchSpeed, EffectiveGravity(), res);
                if (canfire0 != 0)
                    d = res[0];
            }
        }

        d.normalize();
        d.mul(m_fLaunchSpeed);
        VERIFY2(_valid(launch_matrix), "CWeaponShotgun::FireStart (drum). Invalid launch_matrix");
        CRocketLauncher::LaunchRocket(launch_matrix, d, zero_vel);

        CExplosiveRocket* pGrenade = smart_cast<CExplosiveRocket*>(getCurrentRocket());
        VERIFY(pGrenade);
        pGrenade->SetInitiator(H_Parent()->ID());

        if (OnServer())
        {
            NET_Packet P;
            u_EventGen(P, GE_LAUNCH_ROCKET, ID());
            P.w_u16(u16(getCurrentRocket()->ID()));
            u_EventSend(P);
        }
        dropCurrentRocket();
    }
}
