#pragma once
// net190 (R3): «вид игрока» от скрипта сервера (net169) - из level_script.cpp.
//
// Скрипты хоста управляют видом игрока функциями level.* (эффекторы камеры и
// постпроцесса, блокировка ввода, индикаторы, оружие в руках, громкость) и
// методами актёра (телепорт, поворот). На сервере каждая такая функция
// исполняется, как раньше (обратные вызовы эффекторов - на сервере: сцена
// ждёт их там), и дополнительно уходит командой (PresentCmd) владельцу
// актёра; клиент исполняет её у себя той же функцией (mp/client/present.h).
#include "../core/role.h"
#include "../protocol/present.h"
#include "../protocol/tutorial.h" // net319

class CActor;

namespace mp::server::present
{
// Команда владельцу актёра, если это удалённый игрок.
void to_owner(const ServerAuthority& server, CActor& actor, const protocol::PresentCmd& cmd);
// Команда актёру контекста игрока (player_context::acting), без контекста -
// A-Life-актёру: скрипты ЧН пишут вызовы level.* под один db.actor.
void to_acting(const ServerAuthority& server, const protocol::PresentCmd& cmd);
// Телепорт и поворот актёра удалённого игрока - позицией владеет его клиент.
void actor_position(const ServerAuthority& server, CActor& actor, const Fvector& pos);
void actor_direction(const ServerAuthority& server, CActor& actor, float dir);

// net319: подсказки (game_tutorials.xml) удалённого игрока. Адресат - актёр контекста игрока, без
// контекста - A-Life-актёр (логика зоны сна зовёт run_tutorial из кода мира с db.actor). Удалённый
// игрок - окно у его клиента, у хоста подсказки нет; сервер помнит, что она у игрока открыта.
// start/stop: true - ушло удалённому игроку (у хоста не показывать); active: пусто - адресат не
// удалённый игрок (решает окно хоста, как было)
bool start_tutorial(const ServerAuthority& server, pcstr name);
bool stop_tutorial(const ServerAuthority& server);
[[nodiscard]] std::optional<bool> tutorial_active(const ServerAuthority& server);
// Намерение клиента: функция подсказки (только описанная в этой подсказке) или «закрыта»
void tutorial_intent(const ServerAuthority& server, CActor& actor, const protocol::TutorialIntent& msg);
} // namespace mp::server::present
