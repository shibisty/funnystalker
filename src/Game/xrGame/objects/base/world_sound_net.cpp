// net1222 (G3.1c-14): звук мира по сети (net197) - домен.
#include "pch_script.h"
#include "world_sound_net.h"
#include "mp/client/world_sound.h"
#include "mp/server/world_sound.h"

namespace world_sound_net
{
u32 play(source src, const ref_sound& sound, const IGameObject* object, const Fvector& position, pcstr bone, u32 flags,
    float delay, bool feedback, float volume)
{
    const std::optional<mp::ServerAuthority> server = mp::as_server();
    if (!server)
        return 0;
    return mp::server::world_sound::play(*server,
        src == source::voice ? mp::protocol::WorldSoundSource::voice : mp::protocol::WorldSoundSource::script, sound,
        object, position, bone, flags, delay, feedback, volume);
}

void stop(u32 id, bool deferred)
{
    if (const std::optional<mp::ServerAuthority> server = mp::as_server())
        mp::server::world_sound::stop(*server, id, deferred);
}
void set_position(u32 id, const Fvector& position)
{
    if (const std::optional<mp::ServerAuthority> server = mp::as_server())
        mp::server::world_sound::set_position(*server, id, position);
}
void set_volume(u32 id, float volume)
{
    if (const std::optional<mp::ServerAuthority> server = mp::as_server())
        mp::server::world_sound::set_volume(*server, id, volume);
}
void set_frequency(u32 id, float frequency)
{
    if (const std::optional<mp::ServerAuthority> server = mp::as_server())
        mp::server::world_sound::set_frequency(*server, id, frequency);
}

bool suppress_puppet_voice(const IGameObject& object)
{
    if (const std::optional<mp::ClientView> client = mp::as_client())
        return mp::client::world_sound::suppress_puppet_voice(*client, object);
    return false;
}
} // namespace world_sound_net
