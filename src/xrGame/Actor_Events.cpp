#include "StdAfx.h"
#include "Actor.h"
#include "CustomDetector.h"
#include "Weapon.h"
#include "Artefact.h"
#include "Scope.h"
#include "Silencer.h"
#include "GrenadeLauncher.h"
#include "Inventory.h"
#include "Level.h"
#include "xrEngine/xr_level_controller.h"
#include "FoodItem.h"
#include "ActorCondition.h"
#include "Grenade.h"

#include "CameraLook.h"
#include "CameraFirstEye.h"
#include "holder_custom.h"
//.#include "ui/uiinventoryWnd.h"
#include "game_base_space.h"
#include "player_context.h" // net158
#include "remote_talk.h" // net162
#include "pda_projection.h" // net163
#include "trade.h" // net166
#include "player_present.h" // net169
#include "InventoryBox.h" // net173
#include "remote_upgrade.h" // net171
#ifdef DEBUG
#include "PHDebug.h"
#endif

void CActor::OnEvent(NET_Packet& P, u16 type)
{
    // net173: события актёра - его ход. Колбэки скриптов, которые они
    // вызывают (on_item_take, on_item_drop, инфопорции, торговля), идут в
    // контексте этого игрока: db.actor в них - он (player_db_actor.h).
    player_context acting(this);
    inherited::OnEvent(P, type);
    CInventoryOwner::OnEvent(P, type);

    u16 id;
    switch (type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        P.r_u16(id);
        IGameObject* Obj = Level().Objects.net_Find(id);

        //			R_ASSERT2( Obj, make_string("GE_OWNERSHIP_TAKE: Object not found. object_id = [%d]", id).c_str() );
        VERIFY2(Obj, make_string("GE_OWNERSHIP_TAKE: Object not found. object_id = [%d]", id).c_str());
        if (!Obj)
        {
            Msg("! GE_OWNERSHIP_TAKE: Object not found. object_id = [%d]", id);
            break;
        }

        CGameObject* _GO = smart_cast<CGameObject*>(Obj);
        if (!IsGameTypeSingle() && !g_Alive())
        {
            Msg("! WARNING: dead player [%d][%s] can't take items [%d][%s]", ID(), Name(), _GO->ID(),
                _GO->cNameSect().c_str());
            break;
        }

        if (inventory().CanTakeItem(smart_cast<CInventoryItem*>(_GO)))
        {
            Obj->H_SetParent(smart_cast<IGameObject*>(this));

#ifdef MP_LOGGING
            string64 act;
            xr_strcpy(act, (type == GE_TRADE_BUY) ? "buys" : "takes");
            Msg("--- Actor [%d][%s]  %s  [%d][%s]", ID(), Name(), act, _GO->ID(), _GO->cNameSect().c_str());
#endif // MP_LOGGING

            inventory().Take(_GO, false, true);
            if (OnServer())
                CInventoryBox::on_actor_took(*this, *_GO); // net173

            SelectBestWeapon(Obj);
        }
        else
        {
            if (IsGameTypeSingle())
            {
                NET_Packet P2;
                u_EventGen(P2, GE_OWNERSHIP_REJECT, ID());
                P2.w_u16(u16(Obj->ID()));
                u_EventSend(P2);
            }
            else
            {
                Msg("! ERROR: Actor [%d][%s]  tries to drop on take [%d][%s]", ID(), Name(), _GO->ID(),
                    _GO->cNameSect().c_str());
            }
        }
    }
    break;
    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        P.r_u16(id);
        IGameObject* Obj = Level().Objects.net_Find(id);

        //			R_ASSERT2( Obj, make_string("GE_OWNERSHIP_REJECT: Object not found, id = %d", id).c_str() );
        VERIFY2(Obj, make_string("GE_OWNERSHIP_REJECT: Object not found, id = %d", id).c_str());
        if (!Obj)
        {
            Msg("! GE_OWNERSHIP_REJECT: Object not found, id = %d", id);
            break;
        }

        bool just_before_destroy = !P.r_eof() && P.r_u8();
        bool dont_create_shell = (type == GE_TRADE_SELL) || just_before_destroy;
        Obj->SetTmpPreDestroy(just_before_destroy);

        CGameObject* GO = smart_cast<CGameObject*>(Obj);

#ifdef MP_LOGGING
        string64 act;
        xr_strcpy(act, (type == GE_TRADE_SELL) ? "sells" : "rejects");
        Msg("--- Actor [%d][%s]  %s  [%d][%s]", ID(), Name(), act, GO->ID(), GO->cNameSect().c_str());
#endif // MP_LOGGING

        VERIFY(GO->H_Parent());
        if (!GO->H_Parent())
        {
            Msg("! ERROR: Actor [%d][%s] tries to reject item [%d][%s] that has no parent", ID(), Name(), GO->ID(),
                GO->cNameSect().c_str());
            break;
        }

        VERIFY2(GO->H_Parent()->ID() == ID(), make_string("actor [%d][%s] tries to drop not own object [%d][%s]", ID(),
                                                  Name(), GO->ID(), GO->cNameSect().c_str())
                                                  .c_str());

        if (GO->H_Parent()->ID() != ID())
        {
            CActor* real_parent = smart_cast<CActor*>(GO->H_Parent());
            Msg("! ERROR: Actor [%d][%s] tries to drop not own item [%d][%s], his parent is [%d][%s]", ID(), Name(),
                GO->ID(), GO->cNameSect().c_str(), real_parent->ID(), real_parent->Name());
            break;
        }

        if (!Obj->getDestroy() && inventory().DropItem(GO, just_before_destroy, dont_create_shell))
        {
            // O->H_SetParent(0,just_before_destroy);//moved to DropItem
            // feel_touch_deny(O,2000);
            Level().m_feel_deny.feel_touch_deny(Obj, 1000);

            // [12.11.07] Alexander Maniluk: extended GE_OWNERSHIP_REJECT packet for drop item to selected position
            Fvector dropPosition;
            if (!P.r_eof())
            {
                P.r_vec3(dropPosition);
                GO->MoveTo(dropPosition);
                // Other variant :)
                /*NET_Packet MovePacket;
                MovePacket.w_begin(M_MOVE_ARTEFACTS);
                MovePacket.w_u8(1);
                MovePacket.w_u16(id);
                MovePacket.w_vec3(dropPosition);
                u_EventSend(MovePacket);*/
            }
        }

        if (!just_before_destroy)
            SelectBestWeapon(Obj);
    }
    break;
    case GE_INV_ACTION:
    {
        u16 cmd;
        P.r_u16(cmd);
        u32 flags;
        P.r_u32(flags);
        s32 ZoomRndSeed = P.r_s32();
        s32 ShotRndSeed = P.r_s32();
        if (!IsGameTypeSingle() && !g_Alive())
        {
            //				Msg("! WARNING: dead player tries to rize inventory action");
            break;
        }

        if (flags & CMD_START)
        {
            if (cmd == kWPN_ZOOM)
                SetZoomRndSeed(ZoomRndSeed);
            if (cmd == kWPN_FIRE)
                SetShotRndSeed(ShotRndSeed);
            IR_OnKeyboardPress(cmd);
        }
        else
            IR_OnKeyboardRelease(cmd);
    }
    break;
    case GEG_PLAYER_ITEM2SLOT:
    case GEG_PLAYER_ITEM2BELT:
    case GEG_PLAYER_ITEM2RUCK:
    case GEG_PLAYER_ITEM_EAT:
    case GEG_PLAYER_ACTIVATEARTEFACT:
    {
        P.r_u16(id);
        IGameObject* Obj = Level().Objects.net_Find(id);

        //			R_ASSERT2( Obj, make_string("GEG_PLAYER_ITEM_EAT(use): Object not found. object_id = [%d]",
        //id).c_str()
        //);
        VERIFY2(Obj, make_string("GEG_PLAYER_ITEM_EAT(use): Object not found. object_id = [%d]", id).c_str());
        if (!Obj)
        {
            //				Msg                 ( "! GEG_PLAYER_ITEM_EAT(use): Object not found. object_id = [%d]", id
            //);
            break;
        }

        //			R_ASSERT2( !Obj->getDestroy(), make_string("GEG_PLAYER_ITEM_EAT(use): Object is destroying. object_id
        //=
        //[%d]", id).c_str() );
        VERIFY2(!Obj->getDestroy(),
            make_string("GEG_PLAYER_ITEM_EAT(use): Object is destroying. object_id = [%d]", id).c_str());
        if (Obj->getDestroy())
        {
            //				Msg                                ( "! GEG_PLAYER_ITEM_EAT(use): Object is destroying.
            //object_id
            //= [%d]", id );
            break;
        }

        if (!IsGameTypeSingle() && !g_Alive())
        {
            Msg("! WARNING: dead player [%d][%s] can't use items [%d][%s]", ID(), Name(), Obj->ID(),
                Obj->cNameSect().c_str());
            break;
        }

        if (type == GEG_PLAYER_ACTIVATEARTEFACT)
        {
            CArtefact* pArtefact = smart_cast<CArtefact*>(Obj);
            //			R_ASSERT2( pArtefact, make_string("GEG_PLAYER_ACTIVATEARTEFACT: Artefact not found. artefact_id
            //=
            //[%d]", id).c_str() );
            VERIFY2(pArtefact,
                make_string("GEG_PLAYER_ACTIVATEARTEFACT: Artefact not found. artefact_id = [%d]", id).c_str());
            if (!pArtefact)
            {
                Msg("! GEG_PLAYER_ACTIVATEARTEFACT: Artefact not found. artefact_id = [%d]", id);
                break; // 1
            }

            pArtefact->ActivateArtefact();
            break; // 1
        }

        PIItem iitem = smart_cast<CInventoryItem*>(Obj);
        R_ASSERT(iitem);

        switch (type)
        {
        case GEG_PLAYER_ITEM2SLOT:
        {
            u16 slot_id = P.r_u16();
            inventory().Slot(slot_id, iitem);
        }
        break; // 2
        case GEG_PLAYER_ITEM2BELT:
            inventory().Belt(iitem);
            break; // 2
        case GEG_PLAYER_ITEM2RUCK:
            inventory().Ruck(iitem);
            break; // 2
        case GEG_PLAYER_ITEM_EAT:
            inventory().Eat(iitem);
            break; // 2
        } // switch
    }
    break; // 1
    case GEG_PLAYER_ACTIVATE_SLOT:
    {
        u16 slot_id;
        P.r_u16(slot_id);

        inventory().Activate(slot_id);
    }
    break;

    case GEG_PLAYER_DISABLE_SPRINT:
    {
        s8 cmd = P.r_s8();
        m_block_sprint_counter = m_block_sprint_counter + cmd;
        Msg("m_block_sprint_counter=%d", m_block_sprint_counter);
        if (m_block_sprint_counter > 0)
        {
            mstate_wishful &= ~mcSprint;
        }
    }
    break;

    case GEG_PLAYER_WEAPON_HIDE_STATE:
    {
        u16 State = P.r_u16();
        BOOL Set = !!P.r_u8();
        inventory().SetSlotsBlocked(State, !!Set);
    }
    break;
    case GE_MOVE_ACTOR:
    {
        Fvector NewPos, NewRot;
        P.r_vec3(NewPos);
        P.r_vec3(NewRot);

        MoveActor(NewPos, NewRot);
    }
    break;
    case GE_ACTOR_MAX_POWER:
    {
        conditions().MaxPower();
        conditions().ClearWounds();
        ClearBloodWounds();
    }
    break;
    case GE_ACTOR_MAX_HEALTH: { SetfHealth(GetMaxHealth());
    }
    break;
    case GE_PLAYER_USE_OBJECT:
    {
        // net158 (шаг 17.2): «игрок использовал объект» - исполняется на
        // сервере, от имени этого актёра. Контекст игрока (17.1) открыт на
        // время вызова: скрипт, спросивший level.acting_actor(), получит его.
        const u16 id = P.r_u16();
        if (!OnServer())
            break;
        CGameObject* O = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
        if (!O)
        {
            Msg("! net158 use: actor #%u -> #%u: object not found", u32(ID()), u32(id));
            break;
        }
        // Клиент видел объект под прицелом; на сервере проверяем только, что
        // он рядом (рассинхрон позы - доли метра), чтобы намерение нельзя было
        // послать на другой конец уровня.
        const float dist = Position().distance_to(O->Position());
        const float max_dist = 4.f + O->Radius();
        if (dist > max_dist)
        {
            Msg("! net158 use: actor #%u -> [%s] #%u rejected: dist=%.1f > %.1f", u32(ID()), O->cName().c_str(),
                u32(id), dist, max_dist);
            break;
        }
        bool result;
        {
            player_context ctx(this);
            result = O->use(this);
            // net162: движковый путь разговора (CActor::ActorUse): НПС без
            // скриптового use - разговор начинает сам движок.
            CInventoryOwner* person = smart_cast<CInventoryOwner*>(O);
            CEntityAlive* alive = smart_cast<CEntityAlive*>(O);
            if (person && alive && alive->g_Alive() && O->nonscript_usable() && !IsTalking())
                RunTalkDialog(person, false);
        }
        Msg("~ net158 use: actor #%u -> [%s] #%u dist=%.1f result=%d", u32(ID()), O->cName().c_str(), u32(id), dist,
            result ? 1 : 0);
    }
    break;
    case GE_PLAYER_DIALOG_SELECT: // net162: сервер, выбор игрока
    {
        shared_str value;
        P.r_stringZ(value);
        if (OnServer())
        {
            player_context ctx(this);
            remote_talk::select(*this, value.c_str());
        }
    }
    break;
    case GE_PLAYER_DIALOG_CLOSE: // net162: сервер, игрок закрыл окно
    {
        if (OnServer())
        {
            player_context ctx(this);
            remote_talk::close(*this);
        }
    }
    break;
    case GE_PLAYER_DIALOG_VIEW: // net162: клиент, вид разговора с сервера
    {
        if (!OnServer())
            remote_talk::apply_view(*this, P);
    }
    break;
    case GE_PLAYER_TRADE: // net166: сервер, сделка игрока (см. CTrade::TransferItem)
    {
        const u8 op = P.r_u8();
        const u16 this_id = P.r_u16();
        const u16 partner_id = P.r_u16();
        if (!OnServer())
            break;
        // Сделка - только между этим актёром и его собеседником.
        CInventoryOwner* talk_partner = GetTalkPartner();
        const u16 other_id = this_id == ID() ? partner_id : this_id;
        if ((this_id != ID() && partner_id != ID()) || !IsTalking() || !talk_partner ||
            talk_partner->object_id() != other_id)
        {
            Msg("! net166 trade rejected: actor #%u, this #%u partner #%u, talking=%d", u32(ID()), u32(this_id),
                u32(partner_id), IsTalking() ? 1 : 0);
            break;
        }
        CInventoryOwner* this_owner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(this_id));
        CInventoryOwner* partner_owner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(partner_id));
        if (!this_owner || !partner_owner)
            break;
        CTrade* trade = this_owner->GetTrade();
        if (trade->pPartner.inv_owner != partner_owner)
            trade->StartTradeEx(partner_owner);

        player_context ctx(this);
        if (op == 0) // итог сделки
        {
            const u32 money_get = P.r_u32();
            const u32 money_put = P.r_u32();
            trade->OnPerformTrade(money_get, money_put);
            break;
        }
        // op == 1: перевод предмета
        const u16 item_id = P.r_u16();
        const bool buying = P.r_u8() != 0;
        const bool free = P.r_u8() != 0;
        PIItem item = smart_cast<PIItem>(Level().Objects.net_Find(item_id));
        // pThis покупает (buying) - предмет у pPartner, иначе у pThis.
        CInventoryOwner* seller = buying ? partner_owner : this_owner;
        CInventoryOwner* buyer = buying ? this_owner : partner_owner;
        if (!item || !item->object().H_Parent() || item->object().H_Parent()->ID() != seller->object_id())
        {
            Msg("! net166 trade: item #%u is not in the seller's inventory", u32(item_id));
            break;
        }
        const u32 price = trade->GetItemPrice(item, buying, free);
        if (!free && !buyer->InfinitiveMoney() && buyer->get_money() < price)
        {
            Msg("! net166 trade: [%s] can't afford [%s] (%u > %u)", buyer->Name(), item->object().cName().c_str(),
                price, buyer->get_money());
            break;
        }
        trade->TransferItem(item, buying, free);
        this_owner->set_money(this_owner->get_money(), true);
        partner_owner->set_money(partner_owner->get_money(), true);
        Msg("~ net166 trade: [%s] -> [%s] item [%s] price %u, money %u/%u", seller->Name(), buyer->Name(),
            item->object().cName().c_str(), price, this_owner->get_money(), partner_owner->get_money());
    }
    break;
    case GE_PLAYER_PRESENT: // net169: клиент, «вид игрока» от скрипта сервера
    {
        if (!OnServer())
            player_present::client_apply(*this, P);
    }
    break;
    case GE_PLAYER_UPGRADE: // net171: сервер - намерение у механика, клиент - вид окна
    {
        if (OnServer())
            remote_upgrade::server_handle(*this, P);
        else
            remote_upgrade::client_apply(*this, P);
    }
    break;
    case GE_PLAYER_PDA_STATE: // net163: клиент, раздел ПДА с сервера
    {
        if (!OnServer())
            pda_projection::client_receive(*this, P);
    }
    break;
    case GEG_PLAYER_ATTACH_HOLDER:
    {
        u16 id = P.r_u16();
        IGameObject* O = Level().Objects.net_Find(id);
        if (!O)
        {
            Msg("! Error: No object to attach holder [%d]", id);
            break;
        }
        VERIFY(m_holder == NULL);
        CHolderCustom* holder = smart_cast<CHolderCustom*>(O);
        if (!holder->Engaged())
            use_Holder(holder);
    }
    break;
    case GEG_PLAYER_DETACH_HOLDER:
    {
        if (!m_holder)
            break;
        [[maybe_unused]] u16 id = P.r_u16();
        [[maybe_unused]] auto GO = smart_cast<CGameObject*>(m_holder);
        VERIFY(id == GO->ID());
        use_Holder(NULL);
    }
    break;
    case GEG_PLAYER_PLAY_HEADSHOT_PARTICLE: { OnPlayHeadShotParticle(P);
    }
    break;
    case GE_ACTOR_JUMPING:
    {
        /*
        Fvector dir;
        P.r_dir(dir);
        float jump = P.r_float();
        NET_SavedAccel = dir;
        extern float NET_Jump;
        NET_Jump = jump;
        m_bInInterpolation = false;
        mstate_real |= mcJump;
        */
    }
    break;
    }
}

void CActor::MoveActor(Fvector NewPos, Fvector NewDir)
{
    Fmatrix M = XFORM();
    M.translate(NewPos);
    r_model_yaw = NewDir.y;
    r_torso.yaw = NewDir.y;
    r_torso.pitch = -NewDir.x;
    unaffected_r_torso.yaw = r_torso.yaw;
    unaffected_r_torso.pitch = r_torso.pitch;
    unaffected_r_torso.roll = 0; // r_torso.roll;

    r_torso_tgt_roll = 0;
    cam_Active()->Set(-unaffected_r_torso.yaw, unaffected_r_torso.pitch, unaffected_r_torso.roll);
    ForceTransform(M);

    m_bInInterpolation = false;
}
