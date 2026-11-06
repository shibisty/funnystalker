#pragma once
// net185 (R0, doc/refactor_mp.md §5.4): строгие идентификаторы.
//
// id объекта в движке - голый u16, и перепутать "кто" и "с кем" (this_id и
// partner_id в торговле, id предмета и id владельца) компилятор не мешает.
// В mp/ id - enum class без неявных преобразований: перепутанный порядок
// аргументов становится ошибкой типа. Граница с движком - raw()/object_id().
#include "Core/xrCore/xr_types.h"

namespace mp
{
enum class ObjectId : u16
{
    none = 0xffff, // ALife::_OBJECT_ID(-1)
};

[[nodiscard]] constexpr u16 raw(ObjectId id) noexcept
{
    return static_cast<u16>(id);
}

[[nodiscard]] constexpr ObjectId object_id(u16 id) noexcept
{
    return static_cast<ObjectId>(id);
}

[[nodiscard]] constexpr bool valid(ObjectId id) noexcept
{
    return id != ObjectId::none;
}

// net186: для кодека (mp/protocol/codec.h) любой u16 - допустимый id в пакете
// (none - тоже: «нет объекта»); есть ли такой объект, решает получатель.
[[nodiscard]] constexpr bool wire_valid(ObjectId) noexcept
{
    return true;
}
} // namespace mp
