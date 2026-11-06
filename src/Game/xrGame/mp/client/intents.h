#pragma once
// net192 (R4): намерения игрока с клиента (use, торговля). Разговор и апгрейд -
// talk.h, upgrade.h. Проверяет и исполняет сервер (mp/server/intents.h).
#include "../core/role.h"
#include "../protocol/trade.h"
#include "../protocol/tutorial.h" // net319
#include "../protocol/use.h"
#include "../protocol/vehicle.h"    // net255
#include "../protocol/world_fire.h" // net415
#include "../protocol/world_wind.h" // net372

class CActor;

namespace mp::client
{
// F по объекту (двери, рычагу, НПС): use исполнится на сервере от имени актёра.
void use_object(const ClientView& client, const CActor& actor, ObjectId object);
// Сделка (итог или перевод предмета) - проводит сервер.
void trade(const ClientView& client, const CActor& actor, const protocol::TradeIntent& intent);
// net255: клавиша за рулём машины сервера - жмёт её сервер.
void vehicle_input(const ClientView& client, const CActor& actor, const protocol::VehicleInput& input);
// net319: функция подсказки или «закрыта» - сервер зовёт Lua подсказки от имени актёра
void tutorial(const ClientView& client, const CActor& actor, const protocol::TutorialIntent& intent);
// net372: ветер вручную (консоль world_wind) - ставит сервер у своего мира.
void world_wind(const ClientView& client, const CActor& actor, const protocol::WorldWindIntent& intent);
// net415: огонь для проверок (консоль fire_ignite, fire_clear) - поджигает и гасит сервер.
void world_fire(const ClientView& client, const CActor& actor, const protocol::WorldFireIntent& intent);
} // namespace mp::client
