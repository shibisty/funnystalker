// net190 (R3): «вид игрока» от скрипта сервера - см. present.h
#include "StdAfx.h"

#include "mp/core/player_context.h"
#include "mp/core/session.h"
#include "mp/server/present.h"

#include "Engine/xrEngine/script/script_engine.hpp"
#include "actor/Actor.h"
#include "ui/UIXmlInit.h" // net319: функции подсказок из game_tutorials.xml

#include <map>
#include <set>

namespace mp::server::present
{
void to_owner(const ServerAuthority& server, CActor& actor, const protocol::PresentCmd& cmd)
{
    session::send_to_owner(server, actor, cmd);
}

void to_acting(const ServerAuthority& server, const protocol::PresentCmd& cmd)
{
    CActor* target = player_context::acting();
    if (!target)
        target = g_actor; // net1428: не Actor() - игрока может не быть вовсе (такт мира до появления актёра)
    if (target)
        to_owner(server, *target, cmd);
}

void actor_position(const ServerAuthority& server, CActor& actor, const Fvector& pos)
{
    to_owner(server, actor, protocol::PresentCmd{ .op = protocol::PresentOp::set_actor_position, .pos = pos });
}

void actor_direction(const ServerAuthority& server, CActor& actor, float dir)
{
    to_owner(server, actor, protocol::PresentCmd{ .op = protocol::PresentOp::set_actor_direction, .f1 = dir });
}

// ------------------------------------------------------------------ net319: подсказки
namespace
{
// id актёра удалённого игрока -> открытая у него подсказка и номер показа (net321)
struct RemoteTutorial
{
    shared_str name;
    u32 serial{};
};

std::map<u16, RemoteTutorial> s_remote_tutorial;
u32 s_tutorial_serial = 0;

CActor* tutorial_target()
{
    CActor* target = player_context::acting();
    return target ? target : Actor();
}

// Функции, которые подсказка может позвать: действия (<action>) и function_on_start/stop - у окна
// (global_wnd) и у пунктов (item). Кэш по имени подсказки.
const std::set<xr_string>& tutorial_functions(pcstr name)
{
    static std::map<xr_string, std::set<xr_string>> cache;
    const auto found = cache.find(name);
    if (found != cache.end())
        return found->second;
    std::set<xr_string>& out = cache[name];
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "game_tutorials.xml");
    XML_NODE root = xml.NavigateToNode(name, 0);
    if (!root)
        return out;
    const auto collect = [&](XML_NODE node, pcstr tag)
    {
        for (int i = 0, n = xml.GetNodesNum(node, tag); i < n; ++i)
            if (pcstr f = xml.Read(node, tag, i, nullptr); f && f[0])
                out.insert(f);
    };
    xml.SetLocalRoot(root);
    if (XML_NODE wnd = xml.NavigateToNode("global_wnd", 0))
    {
        collect(wnd, "function_on_start");
        collect(wnd, "function_on_stop");
    }
    xml.SetLocalRoot(root);
    for (int i = 0, n = xml.GetNodesNum(root, "item"); i < n; ++i)
    {
        XML_NODE item = xml.NavigateToNode("item", i);
        collect(item, "function_on_start");
        collect(item, "function_on_stop");
        collect(item, "action");
        xml.SetLocalRoot(root);
    }
    return out;
}
} // namespace

bool start_tutorial(const ServerAuthority& server, pcstr name)
{
    CActor* target = tutorial_target();
    if (!target || !name || !session::is_remote_player(server, *target))
        return false;
    const u32 serial = ++s_tutorial_serial;
    s_remote_tutorial[target->ID()] = RemoteTutorial{ name, serial };
    to_owner(server, *target, protocol::PresentCmd{ .op = protocol::PresentOp::start_tutorial, .name = name, .id = s32(serial) });
    DiagMsg("~ net319 tutorial [%s] #%u -> player actor #%u", name, serial, u32(target->ID()));
    return true;
}

bool stop_tutorial(const ServerAuthority& server)
{
    CActor* target = tutorial_target();
    if (!target || !session::is_remote_player(server, *target))
        return false;
    const auto it = s_remote_tutorial.find(target->ID());
    if (it != s_remote_tutorial.end())
    {
        to_owner(server, *target, protocol::PresentCmd{ .op = protocol::PresentOp::stop_tutorial, .name = it->second.name });
        DiagMsg("~ net319 tutorial [%s] #%u stop -> player actor #%u", it->second.name.c_str(), it->second.serial, u32(target->ID()));
        s_remote_tutorial.erase(it);
    }
    return true;
}

std::optional<bool> tutorial_active(const ServerAuthority& server)
{
    CActor* target = tutorial_target();
    if (!target || !session::is_remote_player(server, *target))
        return std::nullopt;
    return s_remote_tutorial.count(target->ID()) != 0;
}

void tutorial_intent(const ServerAuthority& server, CActor& actor, const protocol::TutorialIntent& msg)
{
    const auto it = s_remote_tutorial.find(actor.ID());
    if (it == s_remote_tutorial.end() || it->second.name != msg.tutorial || it->second.serial != msg.serial)
    {
        Msg("! net319 tutorial intent [%s] #%u: actor #%u has no such tutorial open (open: #%u) - ignored", msg.tutorial.c_str(), msg.serial, u32(actor.ID()),
            it == s_remote_tutorial.end() ? 0 : it->second.serial);
        return;
    }
    if (msg.op == protocol::TutorialOp::done)
    {
        s_remote_tutorial.erase(it);
        DiagMsg("~ net319 tutorial [%s] #%u closed by player actor #%u", msg.tutorial.c_str(), msg.serial, u32(actor.ID()));
        return;
    }
    const std::set<xr_string>& allowed = tutorial_functions(msg.tutorial.c_str());
    if (!msg.function.size() || !allowed.count(msg.function.c_str()))
    {
        Msg("! net319 tutorial intent [%s]: function [%s] is not in the tutorial - ignored", msg.tutorial.c_str(),
            msg.function.size() ? msg.function.c_str() : "");
        return;
    }
    luabind::functor<void> fn;
    if (!GEnv.ScriptEngine->functor(msg.function.c_str(), fn) || !fn.is_valid())
    {
        Msg("! net319 tutorial intent [%s]: no script function [%s]", msg.tutorial.c_str(), msg.function.c_str());
        return;
    }
    DiagMsg("~ net319 tutorial [%s]: %s for player actor #%u", msg.tutorial.c_str(), msg.function.c_str(), u32(actor.ID()));
    player_context ctx(&actor);
    fn();
}
} // namespace mp::server::present
