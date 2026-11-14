// net192 (R4): «вид игрока» на клиенте (net169) - см. present.h. Перенесено из
// level_script.cpp без изменения логики.
#include "StdAfx.h"

#include "level/level_script_view.h"
#include "mp/client/present.h"

#include "Engine/xrEngine/CameraBase.h"
#include "actor/Actor.h"

namespace mp::client::present
{
using Op = protocol::PresentOp;

void apply(const ClientView&, CActor& actor, const protocol::PresentCmd& cmd)
{
    switch (cmd.op)
    {
    case Op::hide_indicators:         hide_indicators(); break;
    case Op::hide_indicators_safe:    hide_indicators_safe(); break;
    case Op::show_indicators:         show_indicators(); break;
    case Op::show_weapon:             show_weapon(cmd.flag); break;
    case Op::disable_input:           disable_input(); break;
    case Op::enable_input:            enable_input(); break;
    case Op::set_snd_volume:          set_snd_volume(cmd.f1); break;
    case Op::add_cam_effector:        add_cam_effector(cmd.name.c_str(), cmd.id, cmd.flag, ""); break;
    case Op::add_cam_effector2:       add_cam_effector2(cmd.name.c_str(), cmd.id, cmd.flag, "", cmd.f1); break;
    case Op::remove_cam_effector:     remove_cam_effector(cmd.id); break;
    case Op::add_pp_effector:         add_pp_effector(cmd.name.c_str(), cmd.id, cmd.flag); break;
    case Op::set_pp_effector_factor:  set_pp_effector_factor(cmd.id, cmd.f1, cmd.f2); break;
    case Op::set_pp_effector_factor2: set_pp_effector_factor2(cmd.id, cmd.f1); break;
    case Op::remove_pp_effector:      remove_pp_effector(cmd.id); break;
    case Op::add_complex_effector:    add_complex_effector(cmd.name.c_str(), cmd.id); break;
    case Op::remove_complex_effector: remove_complex_effector(cmd.id); break;
    case Op::set_actor_position:
    {
        Fmatrix F = actor.XFORM();
        F.c = cmd.pos;
        actor.ForceTransform(F);
        break;
    }
    case Op::set_actor_direction: actor.cam_Active()->Set(cmd.f1, 0, 0); break;
    case Op::start_tutorial:      start_tutorial_local(cmd.name.c_str(), true, u32(cmd.id)); break; // net319, net321
    case Op::stop_tutorial:       stop_tutorial(); break;
    }
    DiagMsg("~ net169 present <- op %u", u32(cmd.op));
}
} // namespace mp::client::present
