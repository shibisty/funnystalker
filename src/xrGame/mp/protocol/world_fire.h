#pragma once
// net412 (F7, doc/fx_plan.md): GE_WORLD_FIRE - огонь мира (клетки горения, xrEngine/world/FireModel.h) с сервера
// клиентам. Сервер -> удалённые клиенты, dest = 0xffff. Изменения клеток за шаг модели и раз в несколько секунд -
// все горящие клетки (snapshot: клиент забывает горящие, которых в нём нет - подключился позже, потерял пакет).
#include "codec.h"

namespace mp::protocol
{
enum class FireCellState : u8
{
    unburned = 0,
    burning = 1,
    burnt = 2,
    extinguished = 3,
};

[[nodiscard]] constexpr bool wire_valid(FireCellState s) noexcept
{
    return s == FireCellState::unburned || s == FireCellState::burning || s == FireCellState::burnt || s == FireCellState::extinguished;
}

struct FireCell
{
    s32 cx{}, cz{};
    float y{}; // высота земли клетки
    FireCellState state{ FireCellState::unburned };
    u8 intensity{}; // 0..255

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(cx, cz, y, state, intensity);
    }

    bool operator==(const FireCell& o) const
    {
        return cx == o.cx && cz == o.cz && y == o.y && state == o.state && intensity == o.intensity;
    }
};

// net416: горящее тело (живое или труп) - объект и сила огня
struct FireObject
{
    u16 id{};
    u8 intensity{}; // 0..255

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(id, intensity);
    }

    bool operator==(const FireObject& o) const
    {
        return id == o.id && intensity == o.intensity;
    }
};

// net417: костёр (CZoneCampfire) - горит или нет. Костры зажигают и гасят скрипты хоста (смарты), огонь мира;
// у клиента-марионетки скриптов нет - состояние приходит отсюда
struct Campfire
{
    u16 id{};
    u8 on{};

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(id, on);
        if (on > 1)
            ar.fail();
    }

    bool operator==(const Campfire& o) const
    {
        return id == o.id && on == o.on;
    }
};

struct WorldFire
{
    static constexpr u32 max_cells = 900;     // 14 байт на клетку - в пакет 16 КБ
    static constexpr u32 max_objects = 128;   // net416
    static constexpr u32 max_campfires = 256; // net417
    u8 snapshot{};                            // 1 - все горящие клетки (и только они)
    float cell_size{ 1.f };
    xr_vector<FireCell> cells;
    // net416: 1 - objects - полный список горящих тел (заменяет прежний); 0 - тела не менялись
    u8 has_objects{};
    xr_vector<FireObject> objects;
    // net417: 1 - campfires - состояния костров (изменившиеся или все); 0 - нет
    u8 has_campfires{};
    xr_vector<Campfire> campfires;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(snapshot, cell_size, list<u16>(cells, max_cells), has_objects);
        if (snapshot > 1 || !(cell_size > 0.f) || has_objects > 1)
        {
            ar.fail();
            return;
        }
        if (has_objects)
            ar(list<u16>(objects, max_objects));
        ar(has_campfires);
        if (has_campfires > 1)
        {
            ar.fail();
            return;
        }
        if (has_campfires)
            ar(list<u16>(campfires, max_campfires));
    }

    bool operator==(const WorldFire& o) const
    {
        return snapshot == o.snapshot &&
            cell_size == o.cell_size &&
            cells == o.cells &&
            has_objects == o.has_objects &&
            (!has_objects || objects == o.objects) &&
            has_campfires == o.has_campfires &&
            (!has_campfires || campfires == o.campfires);
    }
};

// net415: GE_PLAYER_WORLD_FIRE - огонь для проверок с клиента (консоль fire_ignite, fire_clear). Клиент -> сервер,
// dest = актёр игрока. Сервер проверяет: огонь включён, точка рядом с актёром, радиус в пределах.
enum class FireOp : u8
{
    ignite = 0, // поджечь круг radius у point
    clear = 1,  // погасить всё (модель - заново)
};

[[nodiscard]] constexpr bool wire_valid(FireOp op) noexcept
{
    return op == FireOp::ignite || op == FireOp::clear;
}

struct WorldFireIntent
{
    FireOp op{ FireOp::ignite };
    Fvector point{}; // только ignite
    float radius{ 2.f };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(op);
        if (op == FireOp::ignite)
            ar(point, radius);
    }

    bool operator==(const WorldFireIntent& o) const
    {
        return op == o.op && (op != FireOp::ignite || (point.x == o.point.x && point.y == o.point.y && point.z == o.point.z && radius == o.radius));
    }
};
} // namespace mp::protocol
