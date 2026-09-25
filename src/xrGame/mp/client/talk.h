#pragma once
// net192 (R4): окно разговора клиента (net162).
//
// Разговор идёт на сервере (mp/server/talk.h); клиенту приходит вид окна
// (DialogView), выбор и закрытие уходят намерениями. Окно (CUITalkWnd) само
// пакетов не собирает - только эти функции.
#include "../core/role.h"
#include "../protocol/talk.h"

class CActor;

namespace mp::client::talk
{
// Вид с сервера: открыть/обновить окно или закрыть его.
void apply_view(const ClientView& client, CActor& actor, const protocol::DialogView& view);
// Игрок выбрал тему или фразу (id из варианта вида).
void select(const ClientView& client, const CActor& actor, const shared_str& value);
// Игрок закрыл окно.
void close(const ClientView& client, const CActor& actor);
} // namespace mp::client::talk
