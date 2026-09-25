#pragma once
// net192 (R4): намерения игрока с клиента (use, торговля). Разговор и апгрейд -
// talk.h, upgrade.h. Проверяет и исполняет сервер (mp/server/intents.h).
#include "../core/role.h"
#include "../protocol/trade.h"
#include "../protocol/use.h"

class CActor;

namespace mp::client
{
// F по объекту (двери, рычагу, НПС): use исполнится на сервере от имени актёра.
void use_object(const ClientView& client, const CActor& actor, ObjectId object);
// Сделка (итог или перевод предмета) - проводит сервер.
void trade(const ClientView& client, const CActor& actor, const protocol::TradeIntent& intent);
} // namespace mp::client
