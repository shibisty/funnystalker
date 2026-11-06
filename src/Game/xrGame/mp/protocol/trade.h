#pragma once
// net186 (R1): GE_PLAYER_TRADE (net166) - сделка игрока проводится сервером
// (CTrade::TransferItem / OnPerformTrade). Клиент -> сервер, dest = актёр игрока.
#include "../core/ids.h"
#include "codec.h"

namespace mp::protocol
{
enum class TradeOp : u8
{
    summary = 0,  // итог сделки: деньги (колбэк торговца для скриптов)
    transfer = 1, // перевод предмета
};

[[nodiscard]] constexpr bool wire_valid(TradeOp op) noexcept
{
    switch (op)
    {
    case TradeOp::summary:
    case TradeOp::transfer: return true;
    }
    return false;
}

struct TradeIntent
{
    TradeOp op{ TradeOp::summary };
    ObjectId this_id{ ObjectId::none };    // CTrade::pThis
    ObjectId partner_id{ ObjectId::none }; // CTrade::pPartner
    // summary
    u32 money_get{ 0 };
    u32 money_put{ 0 };
    // transfer
    ObjectId item{ ObjectId::none };
    bool buying{ false };   // pThis покупает (предмет у pPartner)
    bool for_free{ false }; // без оплаты (CTrade::TransferItem bFree)

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(op, this_id, partner_id);
        switch (op)
        {
        case TradeOp::summary:  ar(money_get, money_put); break;
        case TradeOp::transfer: ar(item, buying, for_free); break;
        }
    }

    bool operator==(const TradeIntent&) const = default;
};
} // namespace mp::protocol
