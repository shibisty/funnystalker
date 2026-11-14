#include "StdAfx.h"
#include "WeaponCustomPistol.h"
#include "entities/clsid_game.h" // net1310
#include "xrServer_Objects_ALife_Items.h" // net1341 (было WeaponRPG7.cpp)
#include "ExplosiveRocket.h"
#include "objects/base/Entity.h"
#include "level/Level.h"
#include "items/hud/player_hud.h"
#include "ui/hud/HUDManager.h"

CWeaponCustomPistol::CWeaponCustomPistol() : CWeaponMagazined(SOUND_TYPE_WEAPON_PISTOL) {}
CWeaponCustomPistol::~CWeaponCustomPistol() {}

void CWeaponCustomPistol::Load(LPCSTR section) // net1310
{
    inherited::Load(section);
    m_fire_anim_lock = pSettings->read_if_exists<bool>(section, "fire_anim_lock",
        CLS_ID == CLSID_OBJECT_W_SVD || CLS_ID == xray::make_clsid("WP_SVD  "));
    if (pSettings->line_exist(section, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(section, "blueprint");
        if (pSettings->section_exist(bp))
            m_fire_anim_lock = pSettings->read_if_exists<bool>(bp, "weapon.fire_anim_lock", m_fire_anim_lock);
    }
    // net1320: пистолет - классы конфига, которые фабрика отдавала CWeaponPistol
    static constexpr CLASS_ID pistols[] = {CLSID_OBJECT_W_HPSA, CLSID_OBJECT_W_PM, CLSID_OBJECT_W_FORT,
        CLSID_OBJECT_W_WALTHER, CLSID_OBJECT_W_USP45, xray::make_clsid("WP_HPSA "), xray::make_clsid("WP_PM   "),
        xray::make_clsid("WP_USP45"), xray::make_clsid("WP_WALTH")};
    const bool is_pistol_class = std::find(std::begin(pistols), std::end(pistols), CLS_ID) != std::end(pistols);
    m_pistol_anims = pSettings->read_if_exists<bool>(section, "pistol_anims", is_pistol_class);
    if (pSettings->line_exist(section, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(section, "blueprint");
        if (pSettings->section_exist(bp))
            m_pistol_anims = pSettings->read_if_exists<bool>(bp, "weapon.pistol_anims", m_pistol_anims);
    }
    if (m_pistol_anims)
        m_sounds.LoadSound(section, "snd_close", "sndClose", false, ESoundTypes(SOUND_TYPE_WEAPON_RECHARGING));

    // net1341 (G4.43): гранатомёт - классы конфига, которые фабрика отдавала CWeaponRPG7 / CWeaponRG6
    m_rocket = CLS_ID == CLSID_OBJECT_W_RPG7 || CLS_ID == xray::make_clsid("WP_RPG7 ") ? rocket_mode::single :
        CLS_ID == CLSID_OBJECT_W_RG6 || CLS_ID == xray::make_clsid("WP_RG6  ")         ? rocket_mode::drum :
                                                                                           rocket_mode::none;
    const auto parse = [this](pcstr v)
    {
        m_rocket = !xr_strcmp(v, "single") ? rocket_mode::single : !xr_strcmp(v, "drum") ? rocket_mode::drum :
                                                                                           rocket_mode::none;
    };
    if (pSettings->line_exist(section, "rocket_mode"))
        parse(pSettings->r_string(section, "rocket_mode"));
    if (pSettings->line_exist(section, "blueprint"))
    {
        const shared_str bp = pSettings->r_string(section, "blueprint");
        if (pSettings->section_exist(bp) && pSettings->line_exist(bp, "weapon.rocket_mode"))
            parse(pSettings->r_string(bp, "weapon.rocket_mode"));
    }
    if (m_rocket != rocket_mode::none)
        CRocketLauncher::Load(section);
    if (m_rocket == rocket_mode::single) // было CWeaponRPG7::Load
    {
        m_zoom_params.m_fScopeZoomFactor = pSettings->r_float(section, "max_zoom_factor");
        m_sRocketSection = pSettings->r_string(section, "rocket_class");
    }
}

// net1341 (G4.43): тела бывшего CWeaponRPG7 - только при rocket_mode single
bool CWeaponCustomPistol::AllowBore()
{
    return inherited::AllowBore() && (m_rocket != rocket_mode::single || 0 != iAmmoElapsed);
}

void CWeaponCustomPistol::FireTrace(const Fvector& P, const Fvector& D)
{
    inherited::FireTrace(P, D);
    if (m_rocket == rocket_mode::single)
        UpdateMissileVisibility();
}

void CWeaponCustomPistol::on_a_hud_attach()
{
    inherited::on_a_hud_attach();
    if (m_rocket == rocket_mode::single)
        UpdateMissileVisibility();
}

void CWeaponCustomPistol::UpdateMissileVisibility()
{
    const bool vis_hud = (!!iAmmoElapsed || GetState() == eReload);
    const bool vis_weap = !!iAmmoElapsed;

    if (GetHUDmode())
        HudItemData()->set_bone_visible("grenade", vis_hud, TRUE);

    IKinematics* pWeaponVisual = smart_cast<IKinematics*>(Visual());
    VERIFY(pWeaponVisual);
    pWeaponVisual->LL_SetBoneVisible(pWeaponVisual->LL_BoneID("grenade"), vis_weap, TRUE);
}

bool CWeaponCustomPistol::net_Spawn(CSE_Abstract* DC)
{
    const bool l_res = inherited::net_Spawn(DC);
    if (m_rocket == rocket_mode::single)
    {
        UpdateMissileVisibility();
        if (iAmmoElapsed && !getCurrentRocket())
            CRocketLauncher::SpawnRocket(m_sRocketSection, this);
    }
    return l_res;
}

void CWeaponCustomPistol::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);
    if (m_rocket == rocket_mode::single)
        UpdateMissileVisibility();
}

void CWeaponCustomPistol::UnloadMagazine(bool spawn_ammo)
{
    inherited::UnloadMagazine(spawn_ammo);
    if (m_rocket == rocket_mode::single)
        UpdateMissileVisibility();
}

void CWeaponCustomPistol::ReloadMagazine()
{
    inherited::ReloadMagazine();
    if (m_rocket == rocket_mode::single && iAmmoElapsed && !getRocketCount())
        CRocketLauncher::SpawnRocket(m_sRocketSection.c_str(), this);
}

void CWeaponCustomPistol::PlayAnimReload()
{
    if (m_rocket != rocket_mode::single)
    {
        inherited::PlayAnimReload();
        return;
    }
    VERIFY(GetState() == eReload);
    PlayHUDMotion("anm_reload", "anim_reload", FALSE, this, GetState());
}

// ракеты - общее для single и drum (было CWeaponRPG7::OnEvent / CWeaponRG6::OnEvent)
void CWeaponCustomPistol::OnEvent(NET_Packet& P, u16 type)
{
    inherited::OnEvent(P, type);
    if (m_rocket == rocket_mode::none)
        return;
    u16 id;
    switch (type)
    {
    case GE_OWNERSHIP_TAKE:
    {
        P.r_u16(id);
        CRocketLauncher::AttachRocket(id, this);
    }
    break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
    {
        const bool bLaunch = (type == GE_LAUNCH_ROCKET);
        P.r_u16(id);
        CRocketLauncher::DetachRocket(id, bLaunch);
        if (bLaunch && m_rocket == rocket_mode::single)
            UpdateMissileVisibility();
    }
    break;
    }
}

void CWeaponCustomPistol::net_Import(NET_Packet& P)
{
    inherited::net_Import(P);
    if (m_rocket == rocket_mode::single)
        UpdateMissileVisibility();
}

// было CWeaponRPG7::switch2_Fire
void CWeaponCustomPistol::rocket_fire_single()
{
    m_iShotNum = 0;
    m_bFireSingleShot = true;
    bWorking = false;

    if (GetState() == eFire && getRocketCount())
    {
        Fvector p1, d1, p;
        Fvector p2, d2, d;
        p1.set(get_LastFP());
        d1.set(get_LastFD());
        p = p1;
        d = d1;
        CEntity* E = smart_cast<CEntity*>(H_Parent());
        if (E)
        {
            E->g_fireParams(this, p2, d2);
            p = p2;
            d = d2;

            if (IsHudModeNow())
            {
                Fvector p0;
                float dist = HUD().GetCurrentRayQuery().range;
                p0.mul(d2, dist);
                p0.add(p1);
                p = p1;
                d.sub(p0, p1);
                d.normalize_safe();
            }
        }

        Fmatrix launch_matrix;
        launch_matrix.identity();
        launch_matrix.k.set(d);
        Fvector::generate_orthonormal_basis(launch_matrix.k, launch_matrix.j, launch_matrix.i);
        launch_matrix.c.set(p);

        d.normalize();
        d.mul(m_fLaunchSpeed);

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
    }
}

// net1320 (G4.33): бывшие тела CWeaponPistol - только при m_pistol_anims
void CWeaponCustomPistol::PlayAnimShow()
{
    if (m_pistol_anims && iAmmoElapsed == 0)
        PlayHUDMotion("anm_show_empty", "anim_draw_empty", FALSE, this, GetState());
    else
        inherited::PlayAnimShow();
}

void CWeaponCustomPistol::PlayAnimBore()
{
    if (m_pistol_anims && iAmmoElapsed == 0)
        PlayHUDMotion("anm_bore_empty", "anim_empty", TRUE, this, GetState());
    else
        inherited::PlayAnimBore();
}

void CWeaponCustomPistol::PlayAnimIdleSprint()
{
    if (m_pistol_anims && iAmmoElapsed == 0)
        PlayHUDMotion("anm_idle_sprint_empty", "anim_empty", TRUE, nullptr, GetState());
    else
        inherited::PlayAnimIdleSprint();
}

void CWeaponCustomPistol::PlayAnimIdleMoving()
{
    if (m_pistol_anims && iAmmoElapsed == 0)
        PlayHUDMotion("anm_idle_moving_empty", "anim_empty", TRUE, nullptr, GetState());
    else
        inherited::PlayAnimIdleMoving();
}

void CWeaponCustomPistol::PlayAnimIdle()
{
    if (!m_pistol_anims)
    {
        inherited::PlayAnimIdle();
        return;
    }
    if (TryPlayAnimIdle())
        return;
    if (iAmmoElapsed == 0)
        PlayHUDMotion("anm_idle_empty", "anim_empty", TRUE, nullptr, GetState());
    else
        inherited::PlayAnimIdle();
}

void CWeaponCustomPistol::PlayAnimAim()
{
    if (m_pistol_anims && iAmmoElapsed == 0)
        PlayHUDMotion("anm_idle_aim_empty", "anim_empty", TRUE, nullptr, GetState());
    else
        inherited::PlayAnimAim();
}

void CWeaponCustomPistol::PlayAnimHide()
{
    if (m_pistol_anims && iAmmoElapsed == 0)
    {
        PlaySound("sndClose", get_LastFP());
        PlayHUDMotion("anm_hide_empty", "anim_close", TRUE, this, GetState());
    }
    else
        inherited::PlayAnimHide();
}

void CWeaponCustomPistol::PlayAnimShoot()
{
    if (!m_pistol_anims)
    {
        inherited::PlayAnimShoot();
        return;
    }
    if (iAmmoElapsed > 1)
        PlayHUDMotion("anm_shots", "anim_shoot", FALSE, this, GetState());
    else
        PlayHUDMotion("anm_shot_l", "anim_shot_last", FALSE, this, GetState());
}

void CWeaponCustomPistol::UpdateSounds()
{
    inherited::UpdateSounds();
    if (m_pistol_anims)
        m_sounds.SetPosition("sndClose", get_LastFP());
}

void CWeaponCustomPistol::OnAnimationEnd(u32 state) // net1310: было CWeaponSVD::OnAnimationEnd
{
    if (m_fire_anim_lock && state == eFire)
        SetPending(FALSE);
    inherited::OnAnimationEnd(state);
}

void CWeaponCustomPistol::switch2_Fire()
{
    if (m_rocket == rocket_mode::single) // net1341
    {
        rocket_fire_single();
        return;
    }
    m_bFireSingleShot = true;
    bWorking = false;
    if (m_fire_anim_lock) // net1310: было CWeaponSVD::switch2_Fire
        SetPending(TRUE);
    m_iShotNum = 0;
    m_bStopedAfterQueueFired = false;
}

void CWeaponCustomPistol::FireEnd()
{
    if (fShotTimeCounter <= 0)
    {
        SetPending(false);
        inherited::FireEnd();
    }
}
