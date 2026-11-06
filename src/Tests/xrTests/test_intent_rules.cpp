// net190 (R3): правила проверки намерений игрока (mp/server/rules.h).
// Файл собирается со строгими флагами mp/ (см. test_mp_core.cpp).
#ifdef _MSC_VER
#    pragma warning(push, 2)
#endif
#include "tests.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

#include "Game/xrGame/mp/server/rules.h"

using namespace mp;
using namespace mp::server;

namespace
{
constexpr ObjectId actor = object_id(0);
constexpr ObjectId trader = object_id(10);
constexpr ObjectId other_npc = object_id(20);
constexpr ObjectId other_player = object_id(30);
} // namespace

TEST_CASE("intent rules: use reaches objects within 4 m plus their radius")
{
    CHECK(rules::within_use_reach(3.9f, 0.f));
    CHECK(rules::within_use_reach(5.5f, 2.f));
    CHECK_FALSE(rules::within_use_reach(4.1f, 0.f));
    CHECK_FALSE(rules::within_use_reach(500.f, 1.f)); // намерение с другого конца уровня
}

TEST_CASE("intent rules: talking_to needs the very partner")
{
    CHECK(rules::talking_to(true, trader, trader));
    CHECK_FALSE(rules::talking_to(false, trader, trader));   // разговор уже закончен
    CHECK_FALSE(rules::talking_to(true, trader, other_npc)); // другой механик
    CHECK_FALSE(rules::talking_to(true, ObjectId::none, ObjectId::none));
}

TEST_CASE("intent rules: trade only between the actor and its talk partner")
{
    // Обе стороны сделки: pThis - актёр или собеседник (окно торговли у торговца).
    CHECK(rules::trade_parties_valid(actor, actor, trader, true, trader));
    CHECK(rules::trade_parties_valid(actor, trader, actor, true, trader));
    // Сделка без участия актёра - чужими руками.
    CHECK_FALSE(rules::trade_parties_valid(actor, trader, other_npc, true, trader));
    // Сделка с тем, с кем актёр не говорит (net166: this_id/partner_id от клиента).
    CHECK_FALSE(rules::trade_parties_valid(actor, actor, other_npc, true, trader));
    CHECK_FALSE(rules::trade_parties_valid(actor, actor, other_player, true, trader));
    // Разговор закончен.
    CHECK_FALSE(rules::trade_parties_valid(actor, actor, trader, false, trader));
}

TEST_CASE("intent rules: item must be held by its owner")
{
    CHECK(rules::held_by(actor, actor));
    CHECK_FALSE(rules::held_by(trader, actor));
    CHECK_FALSE(rules::held_by(ObjectId::none, actor)); // лежит на земле
}

TEST_CASE("intent rules: buyer can afford")
{
    CHECK(rules::can_afford(100, 100, false, false));
    CHECK_FALSE(rules::can_afford(99, 100, false, false));
    CHECK(rules::can_afford(0, 100, true, false)); // бесплатно
    CHECK(rules::can_afford(0, 100, false, true)); // торговец с бесконечными деньгами
}

static_assert(rules::within_use_reach(4.f, 0.f));
static_assert(!rules::trade_parties_valid(actor, trader, other_npc, true, trader));
