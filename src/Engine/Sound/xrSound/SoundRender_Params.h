#pragma once
// net199 (S2, doc/sound_plan.md §3.2): параметры звука без обязательной
// привязки к файлу.
//
// Звук играет всегда. Формат, частота, каналы и длина - из самого файла
// (декодер). Параметры геймплея (дальности, громкость, тип звука для ИИ и
// дальность слышимости ИИ) - по порядку:
//   1. вызывающий (set_range, set_volume, game_type при создании звука);
//   2. файл-спутник <имя>.ltx рядом со звуком, секция [sound], если он есть;
//   3. ogg-комментарий SDK, если он есть;
//   4. умолчания по типу звука (медианы 43 тысяч звуков ТЧ/ЧН/ЗП, замер 25.09).
// Каждое поле берётся отдельно: спутник может задать только max_ai_dist, а
// остальное останется из комментария или умолчаний.
//
// Чистый заголовок (без xrSound и xrCore, кроме типов) - его проверяет
// xrTests/test_sound_params.cpp.
#include "Core/xrCore/xr_types.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <string_view>

namespace sound_params
{
// Биты типа звука для ИИ - как ESoundTypes (Include/xrEngine/ai_sounds.h;
// совпадение проверяет static_assert в SoundRender_Source.cpp).
namespace type
{
inline constexpr u32 weapon = 0x80000000u, item = 0x40000000u, monster = 0x20000000u, anomaly = 0x10000000u,
                     world = 0x08000000u;
inline constexpr u32 picking_up = 0x04000000u, dropping = 0x02000000u, hiding = 0x01000000u,
                     taking = 0x00800000u, using_ = 0x00400000u, shooting = 0x00200000u,
                     empty_clicking = 0x00100000u, bullet_hit = 0x00080000u, recharging = 0x00040000u,
                     dying = 0x00020000u, injuring = 0x00010000u, step = 0x00008000u, talking = 0x00004000u,
                     attacking = 0x00002000u, eating = 0x00001000u, idle = 0x00000800u,
                     object_breaking = 0x00000400u, object_colliding = 0x00000200u,
                     object_exploding = 0x00000100u, ambient = 0x00000080u;
} // namespace type

// Параметры из одного источника: заданные поля - есть, остальных нет.
struct Params
{
    std::optional<float> min_dist, max_dist, volume, max_ai_dist;
    std::optional<u32> game_type;

    // Поля other поверх своих (other важнее).
    void overlay(const Params& other)
    {
        if (other.min_dist)
            min_dist = other.min_dist;
        if (other.max_dist)
            max_dist = other.max_dist;
        if (other.volume)
            volume = other.volume;
        if (other.max_ai_dist)
            max_ai_dist = other.max_ai_dist;
        if (other.game_type)
            game_type = other.game_type;
    }

    [[nodiscard]] bool empty() const
    {
        return !min_dist && !max_dist && !volume && !max_ai_dist && !game_type;
    }
};

struct Resolved
{
    float min_dist;
    float max_dist;
    float volume;
    float max_ai_dist;
};

// Умолчания по типу звука: медианы по трём играм (doc/sound_plan.md §1.3).
// Точный тип, иначе класс (оружие, монстр, предмет, мир, аномалия), иначе
// «без типа» - прежние значения движка (1 / 300 / 300).
[[nodiscard]] constexpr Resolved defaults(u32 game_type) noexcept
{
    using namespace type;
    switch (game_type)
    {
    case monster | talking: return { 1.5f, 50.f, 1.f, 30.f };
    case monster | attacking: return { 3.f, 150.f, 1.f, 40.f };
    case monster | injuring: return { 2.f, 40.f, 1.f, 25.f };
    case monster | step: return { 1.5f, 40.f, 0.8f, 15.f };
    case monster | dying: return { 2.f, 100.f, 1.f, 40.f };
    case monster | eating: return { 2.f, 30.f, 1.f, 30.f };
    case weapon | shooting: return { 5.f, 200.f, 1.f, 55.f };
    case weapon | recharging: return { 0.7f, 20.f, 1.f, 5.f };
    case weapon | bullet_hit: return { 0.5f, 20.f, 1.f, 15.f };
    case weapon | empty_clicking: return { 0.7f, 20.f, 1.f, 5.f };
    case item | taking: return { 0.7f, 20.f, 1.f, 5.f };
    case item | using_: return { 1.f, 50.f, 1.f, 5.f };
    case world | ambient: return { 5.f, 150.f, 1.f, 10.f };
    case world | object_colliding: return { 1.f, 50.f, 1.f, 15.f };
    case world | object_breaking: return { 1.f, 40.f, 1.f, 15.f };
    case world | object_exploding: return { 20.f, 500.f, 2.f, 100.f };
    default: break;
    }
    if (game_type & weapon)
        return defaults(weapon | shooting);
    if (game_type & monster)
        return defaults(monster | talking);
    if (game_type & item)
        return defaults(item | taking);
    if (game_type & world)
        return defaults(world | object_colliding);
    if (game_type & anomaly)
        return { 2.f, 50.f, 1.f, 20.f };
    return { 1.f, 300.f, 1.f, 300.f };
}

// Итог: поля звука поверх умолчаний его типа.
[[nodiscard]] inline Resolved resolve(const Params& p, u32 game_type) noexcept
{
    Resolved r = defaults(p.game_type.value_or(game_type));
    if (p.min_dist)
        r.min_dist = *p.min_dist;
    if (p.max_dist)
    {
        r.max_dist = *p.max_dist;
        if (!p.max_ai_dist)
            r.max_ai_dist = std::min(r.max_ai_dist, r.max_dist); // ИИ не слышит дальше слуха
    }
    if (p.volume)
        r.volume = *p.volume;
    if (p.max_ai_dist)
        r.max_ai_dist = *p.max_ai_dist;
    return r;
}

// ogg-комментарий SDK: [u32 версия] + поля. Версии 1 (min, max, game_type),
// 2 (min, max, volume, game_type), 3 (min, max, volume, game_type, max_ai).
// false - не комментарий SDK или битый (дальности меньше 0,1 м) - тогда его
// нет, звук берёт спутник или умолчания.
[[nodiscard]] inline bool parse_ogg_comment(const void* data, size_t size, Params& out) noexcept
{
    const u8* p = static_cast<const u8*>(data);
    auto take = [&](auto& v) {
        if (size < sizeof(v))
            return false;
        std::memcpy(&v, p, sizeof(v));
        p += sizeof(v);
        size -= sizeof(v);
        return true;
    };
    u32 version = 0;
    float min_dist = 0.f, max_dist = 0.f, volume = 1.f, max_ai = 0.f;
    u32 game_type = 0;
    if (!take(version) || !take(min_dist) || !take(max_dist))
        return false;
    switch (version)
    {
    case 1:
        if (!take(game_type))
            return false;
        max_ai = max_dist;
        break;
    case 2:
        if (!take(volume) || !take(game_type))
            return false;
        max_ai = max_dist;
        break;
    case 3:
        if (!take(volume) || !take(game_type) || !take(max_ai))
            return false;
        break;
    default: return false;
    }
    if (!(max_dist >= 0.1f) || !(max_ai >= 0.1f) || !(min_dist >= 0.f) || !(volume >= 0.f))
        return false;
    out.min_dist = min_dist;
    out.max_dist = max_dist;
    out.volume = volume;
    out.game_type = game_type;
    out.max_ai_dist = max_ai;
    return true;
}

// Тип звука по имени (как в ai_sounds.h без SOUND_TYPE_, строчными:
// weapon_shooting, monster_talking...) или числом (0x80200000, 2149580800).
[[nodiscard]] inline std::optional<u32> game_type_from_name(std::string_view name) noexcept
{
    using namespace type;
    struct Entry
    {
        std::string_view name;
        u32 value;
    };
    static constexpr Entry names[] = {
        { "no_sound", 0 },
        { "weapon", weapon },
        { "item", item },
        { "monster", monster },
        { "anomaly", anomaly },
        { "world", world },
        { "item_picking_up", item | picking_up },
        { "item_dropping", item | dropping },
        { "item_hiding", item | hiding },
        { "item_taking", item | taking },
        { "item_using", item | using_ },
        { "weapon_shooting", weapon | shooting },
        { "weapon_empty_clicking", weapon | empty_clicking },
        { "weapon_bullet_hit", weapon | bullet_hit },
        { "weapon_recharging", weapon | recharging },
        { "monster_dying", monster | dying },
        { "monster_injuring", monster | injuring },
        { "monster_step", monster | step },
        { "monster_talking", monster | talking },
        { "monster_attacking", monster | attacking },
        { "monster_eating", monster | eating },
        { "anomaly_idle", anomaly | idle },
        { "world_object_breaking", world | object_breaking },
        { "world_object_colliding", world | object_colliding },
        { "world_object_exploding", world | object_exploding },
        { "world_ambient", world | ambient },
    };
    for (const Entry& e : names)
        if (e.name == name)
            return e.value;

    // Число: 0x... или десятичное.
    if (name.empty())
        return std::nullopt;
    u64 value = 0;
    u32 base = 10;
    size_t i = 0;
    if (name.size() > 2 && name[0] == '0' && (name[1] == 'x' || name[1] == 'X'))
    {
        base = 16;
        i = 2;
    }
    for (; i < name.size(); ++i)
    {
        const char c = name[i];
        u32 digit;
        if (c >= '0' && c <= '9')
            digit = u32(c - '0');
        else if (base == 16 && c >= 'a' && c <= 'f')
            digit = u32(c - 'a' + 10);
        else if (base == 16 && c >= 'A' && c <= 'F')
            digit = u32(c - 'A' + 10);
        else
            return std::nullopt;
        value = value * base + digit;
        if (value > 0xffffffffu)
            return std::nullopt;
    }
    return u32(value);
}
} // namespace sound_params
