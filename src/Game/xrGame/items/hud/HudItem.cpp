#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "HudItem.h"
#include "objects/base/component.h" // net1227
#include "objects/base/component_adapters.h" // net1235
#include "inventory/physic_item.h"
#include "objects/base/player.h" // net1211: игрок без CActor
#include "objects/base/entity.h"
#include "effects/ActorEffector.h"
#include "xrMessages.h"
#include "level/Level.h"
#include "inventory/Inventory.h"
#include "Engine/xrEngine/CameraBase.h"
#include "player_hud.h"
#include "inventory/InventoryOwner.h" // net929
#include "Core/xrCore/Animation/SkeletonMotions.hpp"
#include "Core/xrCore/net/NET_Messages.h"

#include "Engine/UI/xrUI/ui_base.h"

CHudItem::CHudItem()
{
    m_hud_data->animation_slot = u32(-1);
    RenderHud(TRUE);
    EnableHudInertion(TRUE);
    AllowHudInertion(TRUE);
    m_bStopAtEndAnimIsRunning = false;
    m_current_motion_def = NULL;
    m_started_rnd_anim_idx = u8(-1);
}

IFactoryObject* CHudItem::_construct()
{
    m_object = smart_cast<CPhysicItem*>(this);
    VERIFY(m_object);

    m_item = smart_cast<CInventoryItem*>(this);
    VERIFY(m_item);

    return (m_object);
}

CHudItem::~CHudItem() {}

void CHudItem::bind_hud_component(gameplay::hud_item_component* c) // net1235
{
    c->data() = *m_hud_data;
    m_hud_data = &c->data();
}
void CHudItem::Load(cpcstr section)
{
    //загрузить hud, если он нужен
    gameplay::hud_item_data& d = *m_hud_data;
    d.hud_sect = pSettings->read_if_exists<pcstr>(section, "hud", nullptr);

    if (d.animation_slot != u32(-1)) // if it has default hardcoded slot, then don't crash
        pSettings->read_if_exists(d.animation_slot, section, "animation_slot");
    else // if it doesn't, then crash if line is missing from config
        d.animation_slot = pSettings->r_u32(section, "animation_slot");

    // net1235 (G2.12): блюпринт меняет HUD данными - hud_item.hud, hud_item.animation_slot
    if (const gameplay::component_list* list = m_object ? m_object->components() : nullptr; list && list->blueprint().size())
    {
        const shared_str& bp = list->blueprint();
        if (pcstr h = pSettings->read_if_exists<pcstr>(bp, "hud_item.hud", nullptr))
            d.hud_sect = h;
        d.animation_slot = pSettings->read_if_exists<u32>(bp, "hud_item.animation_slot", d.animation_slot);
    }

    m_sounds.LoadSound(section, "snd_bore", "sndBore", true);
}

void CHudItem::PlaySound(LPCSTR alias, const Fvector& position)
{
    m_sounds.PlaySound(alias, position, object().H_Root(), !!GetHUDmode());
}

//Alundaio: Play at index
void CHudItem::PlaySound(pcstr alias, const Fvector& position, u8 index)
{
    m_sounds.PlaySound(alias, position, object().H_Root(), !!GetHUDmode(), false, index);
}
//-Alundaio

void CHudItem::renderable_Render(u32 context_id, IRenderable* root)
{
    UpdateXForm();
    const bool _hud_render = root && root->renderable_HUD() && GetHUDmode();

    if (_hud_render && !IsHidden())
    {
    }
    else
    {
        if (!object().H_Parent() || (!_hud_render && !IsHidden()))
        {
            on_renderable_Render(context_id, root);
        }
        else if (object().H_Parent())
        {
            CInventoryOwner* owner = smart_cast<CInventoryOwner*>(object().H_Parent());
            VERIFY(owner);
            CInventoryItem* self = smart_cast<CInventoryItem*>(this);
            if (owner->attached(self))
                on_renderable_Render(context_id, root);
        }
    }
}

void CHudItem::SwitchState(u32 S)
{
    if (OnClient())
        return;

    SetNextState(S);

    if (object().Local() && !object().getDestroy())
    {
        // !!! Just single entry for given state !!!
        NET_Packet P;
        object().u_EventGen(P, GE_WPN_STATE_CHANGE, object().ID());
        P.w_u8(u8(S));
        object().u_EventSend(P);
    }
}

void CHudItem::OnEvent(NET_Packet& P, u16 type)
{
    switch (type)
    {
    case GE_WPN_STATE_CHANGE:
    {
        u8 S;
        P.r_u8(S);
        OnStateSwitch(u32(S), GetState());
    }
    break;
    }
}

void CHudItem::OnStateSwitch(u32 S, u32 oldState)
{
    SetState(S);
    if (object().components()) // net1227 (G2.4): смена состояния худа - компонентам
    {
        gameplay::component_event e{gameplay::component_event::hud_state};
        e.state = S;
        e.old_state = oldState;
        object().component_event(e);
    }

    // Состояние ведёт хозяин (сервер). У Remote-копии next-state равен
    // пришедшему всегда. На puppet-клиенте его собственное оружие Local, но
    // SwitchState там пустышка (OnClient), и next-state никто не двигал:
    // после eFire от хоста GetNextState() != GetState(), UpdateCL не входил в
    // state_Fire - клиент не видел ни вспышки, ни анимации своего выстрела.
    if (object().Remote() || OnClient())
        SetNextState(S);

    switch (S)
    {
    case eBore:
        SetPending(FALSE);

        PlayAnimBore();
        if (HudItemData())
        {
            Fvector P = HudItemData()->m_item_transform.c;
            m_sounds.PlaySound("sndBore", P, object().H_Root(), !!GetHUDmode(), false, m_started_rnd_anim_idx);
        }

        break;
    }
}

void CHudItem::OnAnimationEnd(u32 state)
{
    if (const auto actor = IsPlayer(object().H_Parent()) ? smart_cast<CGameObject*>(object().H_Parent()) : nullptr)
    {
        actor->callback(GameObject::eActorHudAnimationEnd)(
            smart_cast<CGameObject*>(this)->lua_game_object(),
            HudSection().c_str(), m_current_motion.c_str(), state, animation_slot());
    }
    switch (state)
    {
    case eBore: { SwitchState(eIdle);
    }
    break;
    }
}

void CHudItem::PlayAnimBore() { PlayHUDMotion("anm_bore", "anim_idle", TRUE, this, GetState()); }
bool CHudItem::ActivateItem()
{
    OnActiveItem();
    return true;
}

void CHudItem::DeactivateItem() { OnHiddenItem(); }
void CHudItem::OnMoveToRuck(const SInvItemPlace& prev) { SwitchState(eHidden); }
void CHudItem::SendDeactivateItem() { SendHiddenItem(); }
void CHudItem::SendHiddenItem()
{
    if (!object().getDestroy())
    {
        NET_Packet P;
        object().u_EventGen(P, GE_WPN_STATE_CHANGE, object().ID());
        P.w_u8(u8(eHiding));
        object().u_EventSend(P, net_flags(TRUE, TRUE, FALSE, TRUE));
    }
}

void CHudItem::UpdateHudAdditonal(Fmatrix& hud_trans) {}
void CHudItem::UpdateCL()
{
    if (m_current_motion_def)
    {
        if (m_bStopAtEndAnimIsRunning)
        {
            const xr_vector<motion_marks>& marks = m_current_motion_def->marks;
            if (!marks.empty())
            {
                float motion_prev_time = ((float)m_dwMotionCurrTm - (float)m_dwMotionStartTm) / 1000.0f;
                float motion_curr_time = ((float)Device.dwTimeGlobal - (float)m_dwMotionStartTm) / 1000.0f;

                xr_vector<motion_marks>::const_iterator it = marks.begin();
                xr_vector<motion_marks>::const_iterator it_e = marks.end();
                for (; it != it_e; ++it)
                {
                    const motion_marks& M = (*it);
                    if (M.is_empty())
                        continue;

                    const motion_marks::interval* Iprev = M.pick_mark(motion_prev_time);
                    const motion_marks::interval* Icurr = M.pick_mark(motion_curr_time);
                    if (Iprev == NULL && Icurr != NULL /* || M.is_mark_between(motion_prev_time, motion_curr_time)*/)
                    {
                        OnMotionMark(m_startedMotionState, M);
                    }
                }
            }

            m_dwMotionCurrTm = Device.dwTimeGlobal;
            if (m_dwMotionCurrTm > m_dwMotionEndTm)
            {
                m_current_motion_def = NULL;
                m_dwMotionStartTm = 0;
                m_dwMotionEndTm = 0;
                m_dwMotionCurrTm = 0;
                m_bStopAtEndAnimIsRunning = false;
                OnAnimationEnd(m_startedMotionState);
            }
        }
    }
}

void CHudItem::OnH_A_Chield()
{
    // net929 (RS2): оружие у НПС считает длительность анимаций по худ-модели (motion_length -> create_hud_item) -
    // заказать её заранее, как только вещь у кого-то, кроме актёра (вещи актёра - precache_tick сам)
    // только у владельцев инвентаря (сталкеры, торговцы), не в ящиках и тайниках
    IGameObject* parent = object().H_Parent();
    if (parent && !parent->cast_actor() && smart_cast<CInventoryOwner*>(parent))
        hud_precache_request(HudSection());
}
void CHudItem::OnH_B_Chield() { StopCurrentAnimWithoutCallback(); }
void CHudItem::OnH_B_Independent(bool just_before_destroy)
{
    m_sounds.StopAllSounds();
    UpdateXForm();

    // next code was commented
    /*
    if(HudItemData() && !just_before_destroy)
    {
        object().XFORM().set( HudItemData()->m_item_transform );
    }

    if (HudItemData())
    {
        g_player_hud->detach_item(this);
        Msg("---Detaching hud item [%s][%d]", this->HudSection().c_str(), this->object().ID());
    }*/
    // SetHudItemData			(NULL);
}

void CHudItem::OnH_A_Independent()
{
    if (HudItemData())
        g_player_hud->detach_item(this);
    StopCurrentAnimWithoutCallback();
}

void CHudItem::on_b_hud_detach() { m_sounds.StopAllSounds(); }
void CHudItem::on_a_hud_attach()
{
    if (m_current_motion_def)
    {
        PlayHUDMotion_noCB(m_current_motion, FALSE);
#ifdef DEBUG
//		Msg("continue playing [%s][%d]",m_current_motion.c_str(), Device.dwFrame);
#endif // #ifdef DEBUG
    }
    else
    {
#ifdef DEBUG
//		Msg("no active motion");
#endif // #ifdef DEBUG
    }
}

extern XRGAMEPLAY_DATA int g_hud_fast_switch; // net258, player_hud.cpp

// net258: актёр переключается на другой слот - убираемое оружие исчезает сразу, как в
// CS2 (конец анимации убирания - на следующем кадре, eHidden идёт обычным путём)
bool CHudItem::FastSwitchHide()
{
    if (!g_hud_fast_switch || !IsPlayer(object().H_Parent()))
        return false;
    const CInventory* inv = item().m_pInventory;
    if (!inv || inv->ActiveItem() != &item())
        return false;
    const u16 next = inv->GetNextActiveSlot();
    return next != NO_ACTIVE_SLOT && next != inv->GetActiveSlot();
}

u32 CHudItem::PlayHUDMotion(const shared_str& M, BOOL bMixIn, CHudItem* W, u32 state)
{
    u32 anim_time = PlayHUDMotion_noCB(M, bMixIn);
    if (anim_time > 0)
    {
        m_bStopAtEndAnimIsRunning = true;
        m_dwMotionStartTm = Device.dwTimeGlobal;
        m_dwMotionCurrTm = m_dwMotionStartTm;
        m_dwMotionEndTm = m_dwMotionStartTm + anim_time;
        m_startedMotionState = state;
        if (state == eHiding && FastSwitchHide()) // net258
            m_dwMotionEndTm = m_dwMotionStartTm;
    }
    else
        m_bStopAtEndAnimIsRunning = false;

    return anim_time;
}

u32 CHudItem::PlayHUDMotion(const shared_str& M, const shared_str& M2, BOOL bMixIn, CHudItem* W, u32 state)
{
    u32 time = 0;

    if (isHUDAnimationExist(M.c_str()))
        time = PlayHUDMotion(M, bMixIn, W, state);
    else if (isHUDAnimationExist(M2.c_str()))
        time = PlayHUDMotion(M2, bMixIn, W, state);

    return time;
}

u32 CHudItem::PlayHUDMotion_noCB(const shared_str& motion_name, BOOL bMixIn)
{
    m_current_motion = motion_name;

    if (bDebug && item().m_pInventory)
    {
        Msg("-[%s] as[%d] [%d]anim_play [%s][%d]", HudItemData() ? "HUD" : "Simulating",
            item().m_pInventory->GetActiveSlot(), item().object_id(), motion_name.c_str(), Device.dwFrame);
    }
    if (HudItemData())
    {
        return HudItemData()->anim_play(motion_name, bMixIn, m_current_motion_def, m_started_rnd_anim_idx);
    }
    else
    {
        m_started_rnd_anim_idx = 0;
        return g_player_hud->motion_length(motion_name, HudSection(), m_current_motion_def);
    }
}

void CHudItem::StopCurrentAnimWithoutCallback()
{
    m_dwMotionStartTm = 0;
    m_dwMotionEndTm = 0;
    m_dwMotionCurrTm = 0;
    m_bStopAtEndAnimIsRunning = false;
    m_current_motion_def = NULL;
}

BOOL CHudItem::GetHUDmode()
{
    if (object().H_Parent())
    {
        IPlayer* A = AsPlayer(object().H_Parent());
        return (A && A->player_hud_view() && HudItemData());
    }
    else
        return FALSE;
}

void CHudItem::PlayAnimIdle()
{
    if (TryPlayAnimIdle())
        return;

    PlayHUDMotion("anm_idle", "anim_idle", TRUE, NULL, GetState());
}

bool CHudItem::TryPlayAnimIdle()
{
    if (MovingAnimAllowedNow())
    {
        IPlayer* player = AsPlayer(object().H_Parent());
        CEntity* pActor = player ? smart_cast<CEntity*>(object().H_Parent()) : nullptr;
        if (pActor)
        {
            CEntity::SEntityState st;
            pActor->g_State(st);
            if (st.bSprint)
            {
                PlayAnimIdleSprint();
                return true;
            }
            if (player->player_any_move())
            {
                if (!st.bCrouch && isHUDAnimationExist("anm_idle_moving"))
                {
                    PlayAnimIdleMoving();
                    return true;
                }
                if (st.bCrouch && isHUDAnimationExist("anm_idle_moving_crouch"))
                {
                    PlayAnimIdleMovingCrouch();
                    return true;
                }
            }
        }
    }
    return false;
}

//AVO: check if animation exists
bool CHudItem::isHUDAnimationExist(pcstr anim_name, bool silent) const
{
    if (const auto* data = HudItemData()) // First person
    {
        string256 anim_name_r;
        const bool is_16x9 = UI().is_widescreen();
        const u16 attach_place_idx = data->m_attach_place_idx;
        xr_sprintf(anim_name_r, "%s%s", anim_name, (attach_place_idx == 1 && is_16x9) ? "_16x9" : "");
        if (data->m_hand_motions.find_motion(anim_name_r))
            return true;
    }
    else if (HudSection().c_str()) // Third person
    {
        const CMotionDef* temp_motion_def;
        if (g_player_hud->motion_length(anim_name, HudSection(), temp_motion_def) > 100)
            return true;
    }
    else
        return false; // No hud section, no warning
#ifdef DEBUG
    if (!silent)
        Msg("~ [WARNING] ------ Animation [%s] does not exist in [%s]", anim_name, HudSection().c_str());
#endif
    return false;
}

pcstr CHudItem::WhichHUDAnimationExist(pcstr anim_name, pcstr anim_name2, bool silent) const
{
    if (isHUDAnimationExist(anim_name, silent))
        return anim_name;
    if (isHUDAnimationExist(anim_name2, silent))
        return anim_name2;
    return nullptr;
}

void CHudItem::PlayAnimIdleMovingCrouch() { PlayHUDMotion("anm_idle_moving_crouch", "anim_idle", true, nullptr, GetState()); }
void CHudItem::PlayAnimIdleMoving() { PlayHUDMotion("anm_idle_moving", "anim_idle", true, nullptr, GetState()); }

void CHudItem::PlayAnimIdleSprint()
{
    if (cpcstr anim_name = WhichHUDAnimationExist("anm_idle_sprint", "anim_idle_sprint"))
        PlayHUDMotion(anim_name, true, nullptr, GetState());
    else
        PlayHUDMotion("anm_idle", "anim_idle", true, nullptr, GetState());
}

void CHudItem::OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd)
{
    if (GetState() == eIdle && !m_bStopAtEndAnimIsRunning)
    {
        if ((cmd == ACTOR_DEFS::mcSprint) || (cmd == ACTOR_DEFS::mcAnyMove))
        {
            PlayAnimIdle();
            ResetSubStateTime();
        }
    }
}

extern ENGINE_API float psHUD_FOV;
void CHudItem::TransformPosFromWorldToHud(Fvector& worldPos)
{
    IPlayer* actor = AsPlayer(object().H_Parent()); // net1211

    Fmatrix mView;
    mView.set(Device.mView);
    if (GetHUDmode() && actor)
    {
        Fmatrix trans;
        static_cast<CActorCameraManager&>(actor->player_cameras()).hud_camera_Matrix(trans);
        mView.build_camera_dir(trans.c, trans.k, trans.j);
    }

    Fmatrix hud_project;
    hud_project.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR,
        g_pGamePersistent->Environment().CurrentEnv.far_plane);

    mView.transform_tiny(worldPos);
    hud_project.transform_tiny(worldPos);

    Fmatrix().set(Device.mProject).invert().transform_tiny(worldPos);
    Fmatrix().set(mView).invert().transform_tiny(worldPos);
}

void CHudItem::TransformDirFromWorldToHud(Fvector& worldDir)
{
    IPlayer* actor = AsPlayer(object().H_Parent()); // net1211

    Fmatrix mView;
    mView.set(Device.mView);
    if (GetHUDmode() && actor)
    {
        Fmatrix trans;
        static_cast<CActorCameraManager&>(actor->player_cameras()).hud_camera_Matrix(trans);
        mView.build_camera_dir(trans.c, trans.k, trans.j);
    }

    Fmatrix hud_project;
    hud_project.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR,
        g_pGamePersistent->Environment().CurrentEnv.far_plane);

    mView.transform_dir(worldDir);
    hud_project.transform_dir(worldDir);

    Fmatrix().set(Device.mProject).invert().transform_dir(worldDir);
    Fmatrix().set(mView).invert().transform_dir(worldDir);
}

attachable_hud_item* CHudItem::HudItemData() const
{
    attachable_hud_item* hi = NULL;
    if (!g_player_hud)
        return hi;

    hi = g_player_hud->attached_item(0);
    if (hi && hi->m_parent_hud_item == this)
        return hi;

    hi = g_player_hud->attached_item(1);
    if (hi && hi->m_parent_hud_item == this)
        return hi;

    return NULL;
}
