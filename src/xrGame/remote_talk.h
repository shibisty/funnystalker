#pragma once

class CActor;
class CInventoryOwner;
class NET_Packet;

// net162 (шаг 17.4): разговор игрока через сервер.
//
// Модель 17a: логика диалога (доступные темы, предусловия и действия фраз,
// ответ НПС) - на сервере, с актёром этого игрока в роли первого
// собеседника; клиент - только окно разговора. Сервер после каждого шага
// шлёт владельцу актёра «вид» (GE_PLAYER_DIALOG_VIEW: реплики этого шага и
// варианты ответа), клиент возвращает выбор (GE_PLAYER_DIALOG_SELECT) или
// закрытие (GE_PLAYER_DIALOG_CLOSE). Тексты уходят ключами строковой таблицы
// (переводит клиент), либо готовой строкой, если фраза - скриптовая.
//
// Сервер повторяет ровно то, что делало окно CUITalkWnd одиночной игры
// (InitOthersStartDialog / UpdateQuestions / AskQuestion / SayPhrase), только
// без окна; ответ НПС (CAI_PhraseDialogManager::AnswerPhrase) на время шага
// перехватывается в список реплик вместо серверного TalkMenu.
namespace remote_talk
{
// Сервер: актёр принадлежит удалённому клиенту (его разговор идёт здесь).
bool is_remote_player(CActor& actor);
// Сервер: начать разговор (партнёр уже согласился - OfferTalk).
void start(CActor& actor, CInventoryOwner* partner, bool disable_break);
// Сервер: выбор клиента - id темы (режим тем) или id фразы.
void select(CActor& actor, pcstr value);
// Сервер: клиент закрыл окно.
void close(CActor& actor);
// Сервер, каждый кадр: партнёр прервал разговор - закрыть окно у клиента.
void update(CActor& actor);
// Сервер: реплика НПС в идущем шаге; true - перехвачена.
bool capture_answer(pcstr text, pcstr speaker);
// Клиент: применить вид, пришедший с сервера.
void apply_view(CActor& actor, NET_Packet& P);
} // namespace remote_talk
