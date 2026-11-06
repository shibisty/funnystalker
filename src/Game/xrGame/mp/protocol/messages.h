#pragma once
// net186 (R1, doc/refactor_mp.md §5.1): реестр сообщений игрока GE_PLAYER_*.
//
// Одно место на сообщение: msg_traits<PlayerMsg::X> - событие, имя для логов
// и полезная нагрузка в каждую сторону (none - в эту сторону не ходит). Из
// реестра строятся:
//   * белый список сервера (xrServer::Process_event): от клиента принимается
//     только то, у чего есть to_server;
//   * имена событий для переписи (mp::diag::census::event_name);
//   * разбор у получателя (receive): пакет читается кодеком в тип нагрузки и
//     отдаётся обработчику с перегрузкой под этот тип.
// Добавили PlayerMsg без msg_traits - не соберётся (неполный тип); добавили
// нагрузку без обработчика - не соберётся (static_assert в receive).
#include "codec.h"
#include "condition.h"   // net316
#include "item_effect.h" // net313
#include "pda.h"
#include "present.h"
#include "talk.h"
#include "trade.h"
#include "tutorial.h" // net319
#include "upgrade.h"
#include "use.h"
#include "vehicle.h"    // net255
#include "world_fire.h" // net415
#include "world_wind.h" // net372

#ifdef _MSC_VER
#    pragma warning(push, 2)
#endif
#include "Game/xrGame/entities/xrMessages.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

#include <array>

namespace mp::protocol
{
enum class PlayerMsg : u8
{
    use_object,
    dialog_select,
    dialog_close,
    dialog_view,
    pda_state,
    trade,
    present,
    upgrade,
    vehicle_input, // net255
    item_effect,   // net313
    condition,     // net316
    tutorial,      // net319
    world_wind,    // net372
    world_fire,    // net415
    count_         // не сообщение: число сообщений
};

inline constexpr u32 player_msg_count = static_cast<u32>(PlayerMsg::count_);

// Нагрузки в эту сторону нет.
struct none
{};

template <PlayerMsg M>
struct msg_traits; // специализация на каждое сообщение - ниже

template <>
struct msg_traits<PlayerMsg::use_object>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_USE_OBJECT);
    static constexpr pcstr name = "use";
    using to_server = UseObject;
    using to_client = none;
};

template <>
struct msg_traits<PlayerMsg::dialog_select>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_DIALOG_SELECT);
    static constexpr pcstr name = "talk_select";
    using to_server = DialogSelect;
    using to_client = none;
};

template <>
struct msg_traits<PlayerMsg::dialog_close>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_DIALOG_CLOSE);
    static constexpr pcstr name = "talk_close";
    using to_server = DialogClose;
    using to_client = none;
};

template <>
struct msg_traits<PlayerMsg::dialog_view>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_DIALOG_VIEW);
    static constexpr pcstr name = "talk_view";
    using to_server = none;
    using to_client = DialogView;
};

template <>
struct msg_traits<PlayerMsg::pda_state>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_PDA_STATE);
    static constexpr pcstr name = "pda_state";
    using to_server = none;
    using to_client = PdaChunk;
};

template <>
struct msg_traits<PlayerMsg::trade>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_TRADE);
    static constexpr pcstr name = "trade";
    using to_server = TradeIntent;
    using to_client = none;
};

template <>
struct msg_traits<PlayerMsg::present>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_PRESENT);
    static constexpr pcstr name = "present";
    using to_server = none;
    using to_client = PresentCmd;
};

template <>
struct msg_traits<PlayerMsg::upgrade>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_UPGRADE);
    static constexpr pcstr name = "upgrade";
    using to_server = UpgradeIntent;
    using to_client = UpgradeView;
};

template <>
struct msg_traits<PlayerMsg::vehicle_input>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_VEHICLE);
    static constexpr pcstr name = "vehicle";
    using to_server = VehicleInput;
    using to_client = none;
};

template <>
struct msg_traits<PlayerMsg::item_effect>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_ITEM_EFFECT);
    static constexpr pcstr name = "item_effect";
    using to_server = none;
    using to_client = ItemEffect;
};

template <>
struct msg_traits<PlayerMsg::condition>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_CONDITION);
    static constexpr pcstr name = "condition";
    using to_server = none;
    using to_client = ConditionChange;
};

template <>
struct msg_traits<PlayerMsg::tutorial>
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_TUTORIAL);
    static constexpr pcstr name = "tutorial";
    using to_server = TutorialIntent;
    using to_client = none;
};

template <>
struct msg_traits<PlayerMsg::world_wind> // net372
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_WORLD_WIND);
    static constexpr pcstr name = "world_wind";
    using to_server = WorldWindIntent;
    using to_client = none;
};

template <>
struct msg_traits<PlayerMsg::world_fire> // net415
{
    static constexpr u16 event = static_cast<u16>(GE_PLAYER_WORLD_FIRE);
    static constexpr pcstr name = "world_fire";
    using to_server = WorldFireIntent;
    using to_client = none;
};

// ------------------------------------------------------------------ реестр

struct MsgInfo
{
    PlayerMsg msg;
    u16 event;
    pcstr name;
    bool to_server; // клиент может прислать серверу
    bool to_client; // сервер шлёт владельцу актёра
};

template <PlayerMsg M>
[[nodiscard]] constexpr MsgInfo info_of() noexcept
{
    using T = msg_traits<M>;
    static_assert(!std::same_as<typename T::to_server, none> || !std::same_as<typename T::to_client, none>, "message goes nowhere");
    static_assert(std::same_as<typename T::to_server, none> || Serializable<typename T::to_server>);
    static_assert(std::same_as<typename T::to_client, none> || Serializable<typename T::to_client>);
    return { M, T::event, T::name, !std::same_as<typename T::to_server, none>, !std::same_as<typename T::to_client, none> };
}

namespace detail
{
template <size_t... I>
[[nodiscard]] constexpr std::array<MsgInfo, sizeof...(I)> make_registry(std::index_sequence<I...>) noexcept
{
    return { info_of<static_cast<PlayerMsg>(I)>()... };
}

[[nodiscard]] constexpr bool same_text(pcstr a, pcstr b) noexcept
{
    while (*a && *a == *b)
    {
        ++a;
        ++b;
    }
    return *a == *b;
}
} // namespace detail

inline constexpr std::array<MsgInfo, player_msg_count> registry = detail::make_registry(std::make_index_sequence<player_msg_count>{});

[[nodiscard]] constexpr bool registry_is_consistent() noexcept
{
    for (u32 i = 0; i < player_msg_count; ++i)
    {
        if (registry[i].msg != static_cast<PlayerMsg>(i))
            return false;
        for (u32 j = i + 1; j < player_msg_count; ++j)
            if (registry[i].event == registry[j].event || detail::same_text(registry[i].name, registry[j].name))
                return false;
    }
    return true;
}

static_assert(registry_is_consistent(), "GE_PLAYER_* events and names must be unique");

// Сообщение игрока по событию; nullptr - не сообщение игрока.
[[nodiscard]] constexpr const MsgInfo* find(u16 event) noexcept
{
    for (const MsgInfo& info : registry)
        if (info.event == event)
            return &info;
    return nullptr;
}

[[nodiscard]] constexpr const MsgInfo& info(PlayerMsg msg) noexcept
{
    return registry[static_cast<u32>(msg)];
}

// ------------------------------------------------------------------ нагрузка -> событие

namespace detail
{
// Номер сообщения, которым ходит нагрузка; player_msg_count - такой нет или
// она у нескольких сообщений.
template <class Payload, size_t... I>
[[nodiscard]] constexpr u32 payload_index(std::index_sequence<I...>) noexcept
{
    constexpr bool match[] = { (std::same_as<typename msg_traits<static_cast<PlayerMsg>(I)>::to_server, Payload> ||
        std::same_as<typename msg_traits<static_cast<PlayerMsg>(I)>::to_client, Payload>)... };
    u32 found = player_msg_count;
    u32 matches = 0;
    for (u32 i = 0; i < sizeof...(I); ++i)
    {
        if (match[i])
        {
            found = i;
            ++matches;
        }
    }
    return matches == 1 ? found : player_msg_count;
}

template <class Payload>
[[nodiscard]] constexpr const MsgInfo& info_of_payload() noexcept
{
    constexpr u32 index = payload_index<Payload>(std::make_index_sequence<player_msg_count>{});
    static_assert(index < player_msg_count, "payload must belong to exactly one message of the registry");
    return registry[index];
}

template <class Payload, size_t... I>
[[nodiscard]] constexpr bool is_to_server(std::index_sequence<I...>) noexcept
{
    return (std::same_as<typename msg_traits<static_cast<PlayerMsg>(I)>::to_server, Payload> || ...);
}

template <class Payload, size_t... I>
[[nodiscard]] constexpr bool is_to_client(std::index_sequence<I...>) noexcept
{
    return (std::same_as<typename msg_traits<static_cast<PlayerMsg>(I)>::to_client, Payload> || ...);
}
} // namespace detail

// Нагрузка - намерение (клиент -> сервер) или вид (сервер -> клиент).
template <class Payload>
inline constexpr bool is_intent = detail::is_to_server<Payload>(std::make_index_sequence<player_msg_count>{});

template <class Payload>
inline constexpr bool is_view = detail::is_to_client<Payload>(std::make_index_sequence<player_msg_count>{});

// Событие, которым ходит эта нагрузка. Отправитель пишет заголовок события
// через event_of<P> - перепутать событие и нагрузку нельзя.
template <class Payload>
inline constexpr u16 event_of = detail::info_of_payload<Payload>().event;

template <class Payload>
inline constexpr pcstr name_of = detail::info_of_payload<Payload>().name;

// ------------------------------------------------------------------ приём

enum class Side : u8
{
    server,
    client,
};

enum class Received : u8
{
    handled,
    not_for_this_side, // сообщение в эту сторону не ходит - пропущено
    malformed,         // пакет не читается как нагрузка этого сообщения
};

template <Side S, PlayerMsg M>
using payload_t = std::conditional_t<S == Side::server, typename msg_traits<M>::to_server, typename msg_traits<M>::to_client>;

namespace detail
{
template <class F, size_t... I>
void visit(PlayerMsg msg, F&& f, std::index_sequence<I...>)
{
    const bool found = ((msg == static_cast<PlayerMsg>(I) ? (f.template operator()<static_cast<PlayerMsg>(I)>(), true) : false) || ...);
    (void)found;
}

template <Side S, class Handler, size_t... I>
[[nodiscard]] constexpr bool handles_all(std::index_sequence<I...>) noexcept
{
    return ((std::same_as<payload_t<S, static_cast<PlayerMsg>(I)>, none> || std::is_invocable_v<Handler&, const payload_t<S, static_cast<PlayerMsg>(I)>&>) && ...);
}
} // namespace detail

// Прочитать нагрузку сообщения msg, идущего на сторону S, и отдать её
// handler(const Payload&). Обработчик обязан принимать нагрузку каждого
// сообщения этой стороны - иначе не соберётся.
template <Side S, class Handler>
[[nodiscard]] Received receive(PlayerMsg msg, NET_Packet& packet, Handler&& handler)
{
    static_assert(detail::handles_all<S, std::remove_reference_t<Handler>>(std::make_index_sequence<player_msg_count>{}),
        "handler must accept the payload of every message going to this side");
    Received result = Received::malformed;
    detail::visit(
        msg,
        [&]<PlayerMsg M>()
        {
            using Payload = payload_t<S, M>;
            if constexpr (std::same_as<Payload, none>)
                result = Received::not_for_this_side;
            else
            {
                Payload payload{};
                if (read(packet, payload))
                {
                    handler(std::as_const(payload));
                    result = Received::handled;
                }
            }
        },
        std::make_index_sequence<player_msg_count>{});
    return result;
}
} // namespace mp::protocol
