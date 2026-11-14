// net190 (R3): диспетчер намерений игрока - см. intents.h
#include "StdAfx.h"

#include "Engine/xrEngine/world/World.h" // net372
#include "actor/Actor.h"                 // net415
#include "effects/world_fire.h"          // net415
#include "mp/core/player_context.h"
#include "mp/server/intent_guard.h" // net415
#include "mp/server/intents.h"
#include "mp/server/present.h" // net319
#include "mp/server/talk.h"
#include "mp/server/upgrade.h"

#include <cmath>

namespace mp::server
{
namespace
{
// Перегрузка на нагрузку каждого намерения реестра: забыли - не соберётся
// (static_assert в protocol::receive).
struct IntentHandlers
{
    const ServerAuthority& server;
    CActor& actor;

    void operator()(const protocol::UseObject& msg) const
    {
        use_object(server, actor, msg);
    }

    void operator()(const protocol::DialogSelect& msg) const // net162
    {
        player_context ctx(&actor);
        talk::select(server, actor, msg.value.c_str());
    }

    void operator()(const protocol::DialogClose&) const // net162
    {
        player_context ctx(&actor);
        talk::close(server, actor);
    }

    void operator()(const protocol::TradeIntent& msg) const
    {
        trade(server, actor, msg);
    }

    void operator()(const protocol::UpgradeIntent& msg) const
    {
        upgrade::handle(server, actor, msg);
    }

    void operator()(const protocol::VehicleInput& msg) const // net255
    {
        vehicle_input(server, actor, msg);
    }

    void operator()(const protocol::TutorialIntent& msg) const // net319
    {
        present::tutorial_intent(server, actor, msg);
    }

    // net372 (W3): ветер вручную - команда отладки, ставит мир сервера; клиентам уходит
    // в пакете времени. Числа с провода - в допустимые пределы.
    void operator()(const protocol::WorldWindIntent& msg) const
    {
        const auto field = [](float v, float hi)
        {
            return std::isfinite(v) && v >= 0.f ? std::fmin(v, hi) : -1.f;
        };
        world::WindOverride ov;
        ov.speed = field(msg.speed, 60.f);
        ov.heading_deg = msg.heading_deg >= 0.f && std::isfinite(msg.heading_deg) ? std::fmod(msg.heading_deg, 360.f) : -1.f;
        ov.gust = field(msg.gust, 1.f);
        world::instance().set_wind_override(ov);
        DiagMsg("~ world_wind from player: speed=%.1f heading=%.0f gust=%.2f (< 0 - auto)", ov.speed, ov.heading_deg, ov.gust);
    }

    // net415 (F7): огонь для проверок - поджечь у точки взгляда игрока (не дальше 60 м от актёра, радиус
    // 0,5..4 м) или погасить всё
    void operator()(const protocol::WorldFireIntent& msg) const
    {
        const IntentGuard guard(server, actor, "world_fire");
        if (!fire_world::fire_world_enable)
        {
            guard.reject("fire_world_enable 0");
            return;
        }
        if (msg.op == protocol::FireOp::clear)
        {
            fire_world::clear();
            DiagMsg("~ world_fire from player #%u: clear", u32(actor.ID()));
            return;
        }
        const Fvector& p = msg.point;
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || !std::isfinite(msg.radius))
        {
            guard.reject("bad point");
            return;
        }
        const float d = p.distance_to(actor.Position());
        if (d > 60.f)
        {
            guard.reject("point %.0f m away (> 60)", d);
            return;
        }
        const float radius = std::fmin(std::fmax(msg.radius, 0.5f), 4.f);
        fire_world::ignite(p, radius);
        DiagMsg("~ world_fire from player #%u: ignite [%.1f,%.1f,%.1f] r=%.1f", u32(actor.ID()), p.x, p.y, p.z, radius);
    }
};
} // namespace

protocol::Received on_intent(const ServerAuthority& server, CActor& actor, protocol::PlayerMsg msg, NET_Packet& packet)
{
    return protocol::receive<protocol::Side::server>(msg, packet, IntentHandlers{ server, actor });
}
} // namespace mp::server
