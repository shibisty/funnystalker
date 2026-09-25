#pragma once
// net192 (R4): окно апгрейда и ремонта у механика на клиенте (net171).
//
// Решает сервер (mp/server/upgrade.h): можно ли ставить апгрейд, сколько он
// стоит, что мешает; установка и оплата - там же. Клиенту - окно: дерево
// апгрейдов он строит сам из конфигов (inventory::upgrade::manager() без
// скриптов), а состояние каждой ячейки, подсказки и цены берёт из вида
// (UpgradeView), который сервер шлёт в ответ на каждое намерение.
#include "../core/role.h"
#include "../protocol/upgrade.h"

class CActor;

namespace mp::client::upgrade
{
struct SUpgrade
{
    shared_str id;
    u8 state = 0; // inventory::upgrade::UpgradeStateResult
    bool known = false;
    shared_str prereq; // Upgrade::get_prerequisites на сервере
    shared_str cost;   // inventory_upgrades.get_upgrade_cost
};

struct SView
{
    u16 item = u16(-1);
    u16 mechanic = u16(-1);
    bool can_upgrade = false; // inventory_upgrades.can_upgrade_item
    float condition = 1.f;
    u8 repair = 0; // 0 - не нужен/нельзя, 1 - можно, 2 - нельзя (текст в question)
    shared_str repair_question;
    xr_vector<SUpgrade> upgrades;
};

// Окно апгрейда работает через сервер (процесс - клиент модели 17a).
[[nodiscard]] bool active();
// вход в режим апгрейда у механика - сброс кэша видов.
void begin(u16 mechanic);
// намерения.
void request(u16 item);
void install(u16 item, pcstr upgrade);
void repair(u16 item);
// последний вид предмета (nullptr - ещё не пришёл).
const SView* view(u16 item);
const SUpgrade* find(u16 item, const shared_str& upgrade);
// вид после установки - снять флаг «разделить стопку» (один раз).
bool take_installed(u16 item);
// Вид с сервера (CActor::OnEvent -> mp::client::on_view).
void apply(const ClientView& client, CActor& actor, const protocol::UpgradeView& msg);
// Снос уровня.
void reset();
} // namespace mp::client::upgrade
