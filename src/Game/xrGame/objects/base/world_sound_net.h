#pragma once
// net1222 (G3.1c-14): звук мира по сети (net197) для механизмов (голоса ИИ, звуки скриптов) без mp-типов.
// Тела - world_sound_net.cpp (DOMAIN: роль процесса, mp::server/client::world_sound, протокол).
#include "Engine/xrEngine/api/sound/Sound.h" // ref_sound

class IGameObject;

namespace world_sound_net
{
enum class source { voice, script };
// сервер: сообщить клиентам о запуске; 0 - не отправлен (не сервер, нет клиентов)
u32 play(source src, const ref_sound& sound, const IGameObject* object, const Fvector& position, pcstr bone, u32 flags,
    float delay, bool feedback = true, float volume = -1.f);
void stop(u32 id, bool deferred = false); // сервер: прерван (deferred - доиграть)
void set_position(u32 id, const Fvector& position);
void set_volume(u32 id, float volume);
void set_frequency(u32 id, float frequency);
bool suppress_puppet_voice(const IGameObject& object); // клиент: голос марионетки приходит от сервера
} // namespace world_sound_net
