#pragma once

class CActor;
class NET_Packet;

// net171 (шаг 17.4c): апгрейд и ремонт у механика через сервер.
//
// Модель 17a: можно ли ставить апгрейд, сколько он стоит, что мешает (квест,
// деньги) и сама установка с оплатой - мир сервера: inventory_upgrades.script
// спрашивает db.actor, механика (mechanic_name, скидки) и собеседника
// (victim). Клиенту остаётся окно: дерево апгрейдов он строит сам из конфигов
// (inventory::upgrade::manager() без скриптов), а состояние каждой ячейки,
// подсказки и цены берёт из «вида», который шлёт сервер.
//
// Клиент -> сервер (GE_PLAYER_UPGRADE, dest = актёр игрока):
//   [u8 op][u16 предмет][u16 механик] (+ stringZ id апгрейда для install).
//   op: query - показать вид предмета; install - поставить; repair - починить.
// Сервер проверяет: актёр разговаривает именно с этим механиком, предмет - в
// его инвентаре; исполняет от имени актёра (player_context) тем же кодом, что
// окно одиночной игры (Manager::upgrade_install, inventory_upgrades.*), и
// отвечает видом. Установленный апгрейд уходит всем клиентам событием
// GE_INSTALL_UPGRADE, деньги - в виде и проекцией ПДА.
namespace remote_upgrade
{
struct SUpgrade
{
    shared_str id;
    u8 state = 0; // inventory::upgrade::UpgradeStateResult
    bool known = false;
    shared_str prereq; // Upgrade::get_prerequisites на сервере
    shared_str cost; // inventory_upgrades.get_upgrade_cost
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

// Клиент: окно апгрейда работает через сервер (марионетка без A-Life).
bool remote();
// Клиент: вход в режим апгрейда у механика - сброс кэша видов.
void begin(u16 mechanic);
// Клиент: намерения.
void request(u16 item);
void install(u16 item, pcstr upgrade);
void repair(u16 item);
// Клиент: последний вид предмета (nullptr - ещё не пришёл).
const SView* view(u16 item);
const SUpgrade* find(u16 item, const shared_str& upgrade);
// Клиент: вид после установки - снять флаг «разделить стопку» (один раз).
bool take_installed(u16 item);
// Клиент: вид с сервера (CActor::OnEvent).
void client_apply(CActor& actor, NET_Packet& P);
// Сервер: намерение клиента (CActor::OnEvent).
void server_handle(CActor& actor, NET_Packet& P);
// Снос уровня.
void reset();
} // namespace remote_upgrade
