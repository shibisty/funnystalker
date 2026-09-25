#pragma once
// net193 (R5): ПДА игрока на клиенте - проекция состояния сервера (net163).
//
// Разделы ПДА (mp/protocol/pda.h) собирает сервер (mp/server/pda.h) и шлёт
// кусками, когда они меняются. Клиент заменяет свои задания, метки, деньги
// целиком по разделу; новости - добавкой. Цены у собеседника и значения
// вкладки статистики (Lua сервера) хранятся здесь и отдаются окнам ПДА и
// торговли по запросу.
#include "../core/ids.h"
#include "../core/role.h"
#include "../protocol/pda.h"

class CActor;

namespace mp::client::pda
{
// Кусок раздела с сервера (CActor::OnPlayerMsg, GE_PLAYER_PDA_STATE).
void receive(const ClientView& client, CActor& actor, const protocol::PdaChunk& msg);

// net167: цена предмета у собеседника (как CTrade::GetItemPrice с pThis =
// trader), посчитанная сервером; false - цены нет.
[[nodiscard]] bool trade_price(ObjectId trader, ObjectId item, bool buying, u32& price);

// net169: значения вкладки статистики, посчитанные сервером: pda.get_stat(i),
// именованные pda.* строки (pda.get_monster_back, pda.get_monster_icon,
// pda.get_favorite_weapon), функторы достижений. false - значения ещё нет.
[[nodiscard]] bool stat(u32 index, shared_str& value);
[[nodiscard]] bool named_string(pcstr function, shared_str& value);
[[nodiscard]] bool achievement(pcstr functor, bool& value);
} // namespace mp::client::pda
