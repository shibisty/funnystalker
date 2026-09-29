#pragma once
// net313: GE_PLAYER_ITEM_EFFECT - действие съеденного предмета владельцу актёра.
//
// Предмет ест сервер: клиент шлёт GEG_PLAYER_ITEM_EAT, у хоста его исполняет копия актёра игрока
// (CInventory::Eat -> CEatableItem::UseBy) - предмет тратится там, где живёт инвентарь. А состояние
// актёра (здоровье, кровотечение, сытость, радиация, бустеры) считает его клиент: UpdateCondition
// идёт только у Local-актёра, клиент шлёт здоровье серверу (CActor::net_Export). Поэтому влияния,
// применённые к копии на хосте, никуда не доходили - аптечка тратилась и не лечила. Сервер шлёт
// секцию предмета, клиент применяет её влияния и бустеры к своему актёру (CEatableItem::ApplyEffects).
// Сервер -> владелец актёра, dest = актёр игрока.
#include "codec.h"

namespace mp::protocol
{
struct ItemEffect
{
    shared_str section; // секция предмета: SMedicineInfluenceValues и бустеры

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(section);
    }

    bool operator==(const ItemEffect&) const = default;
};
} // namespace mp::protocol
