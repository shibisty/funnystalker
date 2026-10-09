#pragma once
// net192 (R4): «вид игрока» на клиенте (net169). Сервер исполняет level.*
// скрипта у себя и шлёт команду владельцу актёра (mp/server/present.h);
// клиент исполняет её той же функцией level.* (level_script_view.h).
#include "../core/role.h"
#include "../protocol/present.h"

class CActor;

namespace mp::client::present
{
// Исполнить команду с сервера.
void apply(const ClientView& client, CActor& actor, const protocol::PresentCmd& cmd);
} // namespace mp::client::present
