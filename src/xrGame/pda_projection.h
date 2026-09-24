#pragma once

class CActor;
class NET_Packet;

// net163 (шаг 17.5): ПДА игрока - проекция состояния сервера.
//
// Задания (CGameTaskManager), метки карты (CMapManager, кроме меток
// отношений - те клиент заводит сам по контактам ПДА) и новости актёра живут
// и меняются на сервере: их пишут скрипты хоста для актёра игрока. Сервер раз
// в 0,5 с сериализует каждый раздел тем же кодом, что и сейв (save_data /
// ISerializable), и, если CRC раздела изменился, шлёт его владельцу актёра
// (GE_PLAYER_PDA_STATE, кусками до 12 КБ). Клиент целиком заменяет свой
// раздел - полный снимок, а не дельты: ничего нельзя «пропустить», поздний
// вход и смена владельца лечатся сбросом CRC. Новости - добавкой: номер
// первой новой и сами новые (не больше 32 за раз), клиент показывает их
// обычным AddGameNews.
//
// Пока проецируется состояние A-Life-актёра (#0) его владельцу: задания и
// метки в ЧН - единые на уровень (реестры с holder 0/1). Разделение на
// игроков - вместе с выводом db.actor (17.6).
namespace pda_projection
{
// Сервер, каждый кадр (CLevel::OnFrame): проверить разделы и разослать.
void server_update();
// Клиент: кусок раздела с сервера (CActor::OnEvent, GE_PLAYER_PDA_STATE).
void client_receive(CActor& actor, NET_Packet& P);
// net167, клиент: цена предмета у собеседника (как CTrade::GetItemPrice с
// pThis = trader), посчитанная сервером; false - цены нет.
bool client_trade_price(u16 trader, u16 item, bool buying, u32& price);
// net169, клиент: значения вкладки статистики, посчитанные сервером
// (pda.get_stat(i), именованные pda.* строки, функторы достижений).
bool client_stat(u32 index, shared_str& value);
bool client_named_string(pcstr function, shared_str& value);
bool client_achievement(pcstr functor, bool& value);
} // namespace pda_projection
