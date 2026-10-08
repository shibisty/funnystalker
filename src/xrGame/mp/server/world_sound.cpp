// net197: звук мира с сервера - см. world_sound.h
#include "StdAfx.h"

#include "mp/core/session.h"
#include "mp/diag/diag.h"
#include "mp/server/world_sound.h"

#include "actor/Actor.h"
#include "level/Level.h"
#include "objects/base/GameObject.h"
#include "server/xrServer.h"

namespace mp::server::world_sound
{
namespace
{
using protocol::WorldSound;
using protocol::WorldSoundOp;

// Куда шли звуки, адресованные одному клиенту (2D-звук актёра): туда же их
// остановка и изменения. Остальное - всем.
struct Route
{
    bool owner_only{ false };
    ClientID client{};
};

u32 s_next_id{ 0 };
xr_map<u32, Route> s_routes; // только адресные; старые вытесняются

struct Census
{
    u32 play_voice{}, play_script{}, play_no_feedback{}, to_owner{}, stop{}, change{}, not_sent{};
    u32 last_report{};
} s_census;

[[nodiscard]] bool has_remote_clients()
{
    return Level().Server && Level().Server->GetClientsCount() > 1;
}

void send(const Route& route, u16 dest, const WorldSound& msg)
{
    NET_Packet P;
    CGameObject::u_EventGen(P, GE_WORLD_SOUND, dest);
    if (!protocol::write(P, msg))
    {
        ++s_census.not_sent;
        return;
    }
    xrServer& server = *Level().Server;
    if (route.owner_only)
        server.SendTo(route.client, P, net_flags(TRUE, TRUE));
    else
    {
        IClient* local = server.GetServerClient();
        server.SendBroadcast(local ? local->ID : ClientID(), P, net_flags(TRUE, TRUE));
    }
}

void report()
{
    if (!diag::enabled(diag::Channel::sound))
        return;
    if (Device.dwTimeGlobal - s_census.last_report < 5000)
        return;
    s_census.last_report = Device.dwTimeGlobal;
    diag::log(diag::Channel::sound, "server: play voice=%u script=%u no_feedback=%u to_owner=%u stop=%u change=%u not_sent=%u routes=%u", s_census.play_voice,
        s_census.play_script, s_census.play_no_feedback, s_census.to_owner, s_census.stop, s_census.change, s_census.not_sent, u32(s_routes.size()));
}

// Адресный маршрут звука: 2D-звук актёра с удалённым владельцем. Иначе -
// всем; пусто - звук не для клиентов (2D-звук актёра хоста).
[[nodiscard]] std::optional<Route> route_of(const ServerAuthority& server, const IGameObject* object, u32 flags)
{
    if (!(flags & sm_2D))
        return Route{};
    const CActor* actor = object ? smart_cast<CActor*>(const_cast<IGameObject*>(object)) : nullptr;
    if (!actor)
        return Route{};
    const std::optional<session::Owner> owner = session::owner_of(server, *actor);
    if (!owner)
        return std::nullopt;
    return Route{ true, owner->client };
}

void control(u32 id, const WorldSound& msg)
{
    if (!id || !has_remote_clients())
        return;
    const auto it = s_routes.find(id);
    send(it != s_routes.end() ? it->second : Route{}, u16(-1), msg);
    report();
}
} // namespace

u32 play(const ServerAuthority& server, protocol::WorldSoundSource source, const resptrcode_sound& sound, const IGameObject* object, const Fvector& position,
    pcstr bone, u32 flags, float delay, bool feedback, float volume)
{
    if (!has_remote_clients() || !sound._handle())
        return 0;
    const std::optional<Route> route = route_of(server, object, flags);
    if (!route)
        return 0;

    WorldSound msg;
    msg.op = WorldSoundOp::play;
    msg.id = feedback ? ++s_next_id : 0;
    if (msg.id == 0 && feedback)
        msg.id = ++s_next_id; // переполнение: 0 занят под «без номера»
    msg.source = source;
    msg.object = object ? object_id(object->ID()) : ObjectId::none;
    msg.file = sound._handle()->file_name();
    msg.bone = bone && bone[0] ? bone : "";
    msg.flags = flags;
    msg.music = sound._sound_type() == st_Music;
    msg.delay = delay;
    msg.pos = position;
    if (const CSound_params* params = sound.get_params())
    {
        msg.min_distance = params->min_distance;
        msg.max_distance = params->max_distance;
        msg.volume = params->volume;
        msg.frequency = params->freq;
    }
    if (volume >= 0.f)
        msg.volume = volume;

    send(*route, object ? object->ID() : u16(-1), msg);
    if (route->owner_only)
    {
        ++s_census.to_owner;
        if (msg.id)
        {
            s_routes[msg.id] = *route;
            while (s_routes.size() > 256)
                s_routes.erase(s_routes.begin()); // давно забытые (звук кончился сам)
        }
    }
    if (!msg.id)
        ++s_census.play_no_feedback;
    else if (source == protocol::WorldSoundSource::voice)
        ++s_census.play_voice;
    else
        ++s_census.play_script;
    report();
    return msg.id;
}

void stop(const ServerAuthority&, u32 id, bool deferred)
{
    WorldSound msg;
    msg.op = deferred ? WorldSoundOp::stop_deferred : WorldSoundOp::stop;
    msg.id = id;
    if (id)
        ++s_census.stop;
    control(id, msg);
    s_routes.erase(id);
}

void set_position(const ServerAuthority&, u32 id, const Fvector& position)
{
    WorldSound msg;
    msg.op = WorldSoundOp::set_position;
    msg.id = id;
    msg.pos = position;
    if (id)
        ++s_census.change;
    control(id, msg);
}

void set_volume(const ServerAuthority&, u32 id, float volume)
{
    WorldSound msg;
    msg.op = WorldSoundOp::set_volume;
    msg.id = id;
    msg.volume = volume;
    if (id)
        ++s_census.change;
    control(id, msg);
}

void set_frequency(const ServerAuthority&, u32 id, float frequency)
{
    WorldSound msg;
    msg.op = WorldSoundOp::set_frequency;
    msg.id = id;
    msg.frequency = frequency;
    if (id)
        ++s_census.change;
    control(id, msg);
}
} // namespace mp::server::world_sound
