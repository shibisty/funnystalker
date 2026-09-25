#pragma once
// net197: звук мира с сервера (mp/protocol/world_sound.h).
//
// Голоса НПС и монстров (CSoundPlayer) и звуки скриптов (sound_object) на
// сервере играет null-бэкенд xrSound: слышит только ИИ. Клиент этих звуков
// сам не создаёт - ИИ и скрипты у него не работают. Здесь сервер сообщает
// клиентам о каждом таком звуке: запуск (файл, объект, кость или точка,
// флаги, громкость), остановка и изменения. Клиент играет его у себя
// (mp/client/world_sound.h).
//
// Кому: 2D-звук актёра (сообщение ПДА, звук «в голове») - только владельцу
// этого актёра; остальное - всем удалённым клиентам (громкость по расстоянию
// решает звук клиента). Без удалённых клиентов (одиночная игра) ничего не
// отправляется и номер не выдаётся.
#include "../core/role.h"
#include "../protocol/world_sound.h"

class IGameObject;
struct resptrcode_sound;

namespace mp::server::world_sound
{
// Звук запущен. Возвращает номер для stop/set_* (0 - не отправлен: нет
// удалённых клиентов, нет звука или звук без обратной связи - feedback).
// Громкость и дальность берутся у эмиттера сервера; у звука без обратной
// связи эмиттера нет - громкость передаётся явно (volume >= 0).
[[nodiscard]] u32 play(const ServerAuthority& server, protocol::WorldSoundSource source, const resptrcode_sound& sound, const IGameObject* object,
    const Fvector& position, pcstr bone, u32 flags, float delay, bool feedback = true, float volume = -1.f);

void stop(const ServerAuthority& server, u32 id, bool deferred);
void set_position(const ServerAuthority& server, u32 id, const Fvector& position);
void set_volume(const ServerAuthority& server, u32 id, float volume);
void set_frequency(const ServerAuthority& server, u32 id, float frequency);
} // namespace mp::server::world_sound
