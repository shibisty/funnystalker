#pragma once
// net186 (R1): GE_PLAYER_PRESENT (net169, mp/server/present.h, mp/client/present.h) - «вид
// игрока» от скрипта сервера: эффекторы, ввод, индикаторы, телепорт.
// Сервер -> владелец актёра. Одна команда - операция и её аргументы.
#include "codec.h"

namespace mp::protocol
{
enum class PresentOp : u8
{
    hide_indicators = 1,
    hide_indicators_safe,
    show_indicators,
    show_weapon,
    disable_input,
    enable_input,
    set_snd_volume,
    add_cam_effector,
    add_cam_effector2,
    remove_cam_effector,
    add_pp_effector,
    set_pp_effector_factor,
    set_pp_effector_factor2,
    remove_pp_effector,
    add_complex_effector,
    remove_complex_effector,
    set_actor_position,
    set_actor_direction,
    start_tutorial, // net319: подсказка game_tutorials.xml у клиента (Lua её - намерениями на сервер)
    stop_tutorial,
};

[[nodiscard]] constexpr bool wire_valid(PresentOp op) noexcept
{
    switch (op)
    {
    case PresentOp::hide_indicators:
    case PresentOp::hide_indicators_safe:
    case PresentOp::show_indicators:
    case PresentOp::show_weapon:
    case PresentOp::disable_input:
    case PresentOp::enable_input:
    case PresentOp::set_snd_volume:
    case PresentOp::add_cam_effector:
    case PresentOp::add_cam_effector2:
    case PresentOp::remove_cam_effector:
    case PresentOp::add_pp_effector:
    case PresentOp::set_pp_effector_factor:
    case PresentOp::set_pp_effector_factor2:
    case PresentOp::remove_pp_effector:
    case PresentOp::add_complex_effector:
    case PresentOp::remove_complex_effector:
    case PresentOp::set_actor_position:
    case PresentOp::set_actor_direction:
    case PresentOp::start_tutorial:
    case PresentOp::stop_tutorial:           return true;
    }
    return false;
}

// Аргументы - общим набором полей; какие из них в пакете, решает op
// (serialize). Собирается обозначенными инициализаторами:
//     PresentCmd{.op = PresentOp::add_pp_effector, .name = fn, .id = id, .flag = cyclic}
struct PresentCmd
{
    PresentOp op{ PresentOp::hide_indicators };
    shared_str name;              // файл/секция эффектора
    s32 id{ 0 };                  // id эффектора
    bool flag{ false };           // cyclic, показать оружие
    float f1{ 0.f };              // громкость, fov, фактор, направление
    float f2{ 0.f };              // скорость фактора
    Fvector pos{ 0.f, 0.f, 0.f }; // телепорт

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(op);
        switch (op)
        {
        case PresentOp::hide_indicators:
        case PresentOp::hide_indicators_safe:
        case PresentOp::show_indicators:
        case PresentOp::disable_input:
        case PresentOp::enable_input:            break;
        case PresentOp::show_weapon:             ar(flag); break;
        case PresentOp::set_snd_volume:          ar(f1); break;
        case PresentOp::add_cam_effector:        ar(name, id, flag); break;
        case PresentOp::add_cam_effector2:       ar(name, id, flag, f1); break;
        case PresentOp::remove_cam_effector:     ar(id); break;
        case PresentOp::add_pp_effector:         ar(name, id, flag); break;
        case PresentOp::set_pp_effector_factor:  ar(id, f1, f2); break;
        case PresentOp::set_pp_effector_factor2: ar(id, f1); break;
        case PresentOp::remove_pp_effector:      ar(id); break;
        case PresentOp::add_complex_effector:    ar(name, id); break;
        case PresentOp::remove_complex_effector: ar(id); break;
        case PresentOp::set_actor_position:      ar(pos); break;
        case PresentOp::set_actor_direction:     ar(f1); break;
        case PresentOp::start_tutorial:          ar(name, id); break; // net321: id - номер показа
        case PresentOp::stop_tutorial:           ar(name); break;
        }
    }

    bool operator==(const PresentCmd& o) const
    {
        return op == o.op &&
            name == o.name &&
            id == o.id &&
            flag == o.flag &&
            f1 == o.f1 &&
            f2 == o.f2 &&
            pos.x == o.pos.x &&
            pos.y == o.pos.y &&
            pos.z == o.pos.z;
    }
};
} // namespace mp::protocol
