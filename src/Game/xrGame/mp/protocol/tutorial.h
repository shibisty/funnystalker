#pragma once
// net319: GE_PLAYER_TUTORIAL - подсказка (game_tutorials.xml) удалённого игрока.
//
// Подсказку ставит скрипт мира (level.start_tutorial: «F - спать», торговля, укрытие от выброса) -
// у хоста. Окно подсказки у удалённого игрока показывает его клиент (команда вида start_tutorial),
// но Lua подсказки (действие по клавише, function_on_start/stop) у клиента нет - клиент шлёт
// намерение, сервер проверяет, что функция описана в этой подсказке, и зовёт её от имени игрока.
// Клиент -> сервер, dest = актёр игрока.
#include "codec.h"

namespace mp::protocol
{
enum class TutorialOp : u8
{
    call = 0, // вызвать функцию подсказки
    done = 1, // подсказка закрыта
};

[[nodiscard]] constexpr bool wire_valid(TutorialOp op) noexcept
{
    switch (op)
    {
    case TutorialOp::call:
    case TutorialOp::done: return true;
    }
    return false;
}

struct TutorialIntent
{
    TutorialOp op{ TutorialOp::call };
    shared_str tutorial;
    // net321: номер показа (PresentCmd::id команды start_tutorial). Запоздалое «закрыта» от
    // прошлого показа не закрывает новый: после сна логика зоны сразу ставит подсказку снова,
    // а done первой приходил следующим кадром и закрывал вторую - подсказка пропадала
    u32 serial{ 0 };
    shared_str function; // только call

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(op, tutorial, serial);
        if (op == TutorialOp::call)
            ar(function);
    }

    bool operator==(const TutorialIntent&) const = default;
};
} // namespace mp::protocol
