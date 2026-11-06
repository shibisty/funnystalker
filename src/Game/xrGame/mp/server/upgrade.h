#pragma once
// net190 (R3): апгрейд и ремонт у механика на сервере (net171).
//
// Модель 17a: можно ли ставить апгрейд, сколько он стоит, что мешает (квест,
// деньги) и сама установка с оплатой - мир сервера: inventory_upgrades.script
// спрашивает db.actor, механика (mechanic_name, скидки) и собеседника
// (victim). Клиенту - окно (mp/client/upgrade.h): дерево апгрейдов он строит сам
// из конфигов, а состояние ячеек, подсказки и цены берёт из вида (UpgradeView).
#include "../core/role.h"
#include "../protocol/upgrade.h"

class CActor;

namespace mp::server::upgrade
{
// Намерение клиента: показать вид предмета, поставить апгрейд, починить.
// Исполняется от имени актёра (player_context) тем же кодом, что окно
// одиночной игры (Manager::upgrade_install, inventory_upgrades.*); ответ -
// вид. Установленный апгрейд уходит всем клиентам событием GE_INSTALL_UPGRADE,
// деньги - в виде и проекцией ПДА.
void handle(const ServerAuthority& server, CActor& actor, const protocol::UpgradeIntent& msg);
} // namespace mp::server::upgrade
