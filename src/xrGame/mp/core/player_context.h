#pragma once

class CActor;

// net187 (R2): перенесён в mp/core как есть.
//
// net158 (шаг 17.1): контекст игрока - «от чьего имени идёт этот вызов».
//
// Модель 17a (doc/roadmap.md): скрипты обслуживают N игроков, и db.actor
// перестаёт быть одной глобальной величиной. В коде игрока (диалоги, задания,
// ПДА, намерения вроде use) актёр - тот, чья сессия сейчас действует; его и
// держит этот контекст. В коде мира (схемы НПС, смарты) контекста нет, и
// вопрос «какой актёр» задаётся явно (ближайший, любой в зоне, тот, кто попал).
//
// Открывается на время обработки намерения игрока (CActor::OnEvent,
// GE_PLAYER_USE_OBJECT), вкладывается (предыдущий восстанавливается).
// thread_local - под будущие состояния Lua на игрока на воркерах (17.7):
// у каждого потока свой «действующий игрок».
class player_context
{
public:
    explicit player_context(CActor* actor) : m_prev(s_acting)
    {
        s_acting = actor;
    }

    ~player_context()
    {
        s_acting = m_prev;
    }

    player_context(const player_context&) = delete;
    player_context& operator=(const player_context&) = delete;

    // Актёр, от имени которого идёт текущий вызов; nullptr - код мира.
    static CActor* acting()
    {
        return s_acting;
    }

private:
    CActor* m_prev;
    static inline thread_local CActor* s_acting = nullptr;
};
