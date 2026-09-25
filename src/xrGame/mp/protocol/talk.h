#pragma once
// net186 (R1): разговор через сервер (net162, mp/server/talk.h, mp/client/talk.h).
//   GE_PLAYER_DIALOG_SELECT  клиент -> сервер: выбор темы или фразы (id);
//   GE_PLAYER_DIALOG_CLOSE   клиент -> сервер: игрок закрыл окно;
//   GE_PLAYER_DIALOG_VIEW    сервер -> владелец актёра: вид окна разговора.
#include "../core/ids.h"
#include "codec.h"

namespace mp::protocol
{
struct DialogSelect
{
    shared_str value; // id темы (режим тем) или id фразы

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(value);
    }

    bool operator==(const DialogSelect&) const = default;
};

struct DialogClose
{
    template <class Ar>
    void serialize(Ar&)
    {}

    bool operator==(const DialogClose&) const = default;
};

struct TalkLine
{
    bool is_me{ false };
    shared_str speaker;
    shared_str text; // ключ строковой таблицы или готовая строка

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(is_me, speaker, text);
    }

    bool operator==(const TalkLine&) const = default;
};

struct TalkOption
{
    shared_str text;
    shared_str value; // что вернуть в DialogSelect
    bool finalizer{ false };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(text, value, finalizer);
    }

    bool operator==(const TalkOption&) const = default;
};

struct DialogView
{
    // Больше строк сервер не шлёт (лишние отбрасывает при сборке вида).
    static constexpr u32 max_lines = 48;

    bool open{ false }; // false - закрыть окно, остальные поля не передаются
    ObjectId partner{ ObjectId::none };
    bool no_break{ false }; // разговор нельзя прервать
    bool trade{ false };    // торговля разрешена (скрипты хоста: xr_meet -> enable_trade)
    bool mechanic{ false }; // собеседник - механик
    bool topic{ false };    // режим тем
    xr_vector<TalkLine> answers;
    xr_vector<TalkOption> options;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(open);
        if (!open)
            return;
        // Флаги окна - одним байтом: 1 - нельзя прервать, 2 - торговля, 4 - механик.
        u8 flags = static_cast<u8>((no_break ? 1 : 0) | (trade ? 2 : 0) | (mechanic ? 4 : 0));
        ar(partner, flags);
        if constexpr (Ar::reading)
        {
            if (flags & ~7)
                ar.fail();
            no_break = (flags & 1) != 0;
            trade = (flags & 2) != 0;
            mechanic = (flags & 4) != 0;
        }
        ar(topic, list<u8>(answers, max_lines), list<u8>(options, max_lines));
    }

    bool operator==(const DialogView&) const = default;
};
} // namespace mp::protocol
