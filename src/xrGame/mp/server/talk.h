#pragma once
// net190 (R3): разговор игрока на сервере (net162) - из actor_communication.cpp.
//
// Модель 17a: логика диалога (доступные темы, предусловия и действия фраз,
// ответ НПС) - на сервере, с актёром этого игрока в роли первого
// собеседника; клиент - только окно разговора. Сервер после каждого шага
// шлёт владельцу актёра вид (DialogView: реплики этого шага и варианты
// ответа), клиент возвращает выбор (DialogSelect) или закрытие (DialogClose).
// Тексты уходят ключами строковой таблицы (переводит клиент), либо готовой
// строкой, если фраза скриптовая.
//
// Сервер повторяет ровно то, что делало окно CUITalkWnd одиночной игры
// (InitOthersStartDialog / UpdateQuestions / AskQuestion / SayPhrase), только
// без окна; ответ НПС (CAI_PhraseDialogManager::AnswerPhrase) на время шага
// перехватывается в список реплик вместо серверного TalkMenu. Клиентская
// половина (окно) - mp/client/talk.h.
#include "../core/role.h"

class CActor;
class CInventoryOwner;

namespace mp::server::talk
{
// Начать разговор (партнёр уже согласился - OfferTalk).
void start(const ServerAuthority& server, CActor& actor, CInventoryOwner* partner, bool disable_break);
// Выбор клиента - id темы (режим тем) или id фразы.
void select(const ServerAuthority& server, CActor& actor, pcstr value);
// Клиент закрыл окно.
void close(const ServerAuthority& server, CActor& actor);
// Каждый кадр: партнёр прервал разговор - закрыть окно у клиента.
void update(const ServerAuthority& server, CActor& actor);
// Реплика НПС в идущем шаге; true - перехвачена (в вид клиента).
bool capture_answer(pcstr text, pcstr speaker);
} // namespace mp::server::talk
