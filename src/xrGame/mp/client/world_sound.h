#pragma once
// net197: звук мира с сервера на клиенте (сторона сервера -
// mp/server/world_sound.h).
//
// Голоса НПС и звуки скриптов создаёт сервер: у клиента ИИ и скрипты не
// работают. Клиент получает GE_WORLD_SOUND и играет звук у себя - на
// марионетке, за костью (голова говорящего), или в точке; остановки и
// изменения приходят тем же событием. Свои CSoundPlayer у марионеток клиент
// не играет (suppress_puppet_voice): иначе звук, который сервер уже прислал,
// прозвучал бы дважды.
#include "../core/role.h"

class IGameObject;
class NET_Packet;

namespace mp::client::world_sound
{
// Событие GE_WORLD_SOUND (CLevel::cl_Process_Event - до поиска объекта:
// звук в точке объекта не требует).
void on_event(const ClientView& client, u16 dest, NET_Packet& packet);

// Каждый кадр уровня клиента: звуки идут за костью марионетки, отыгравшие
// забываются.
void update(const ClientView& client);

// Уровень сносится: остановить и забыть все звуки сервера.
void reset();

// CSoundPlayer::play на клиенте: true - объект - марионетка сервера, его
// голоса приходят от сервера, свой звук не играть.
[[nodiscard]] bool suppress_puppet_voice(const ClientView& client, const IGameObject& object);
} // namespace mp::client::world_sound
