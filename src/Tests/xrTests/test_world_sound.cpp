// net197: GE_WORLD_SOUND (mp/protocol/world_sound.h) - звук сервера клиентам.
// Строгие флаги mp/ (см. test_mp_core.cpp).
#ifdef _MSC_VER
#    pragma warning(push, 2)
#endif
#include "tests.h"

#include "Core/xrCore/net_utils.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

#include "Game/xrGame/mp/protocol/world_sound.h"

#include <memory>

using namespace mp;
using namespace mp::protocol;

namespace
{
WorldSound round_trip(const WorldSound& in)
{
    auto P = std::make_unique<NET_Packet>();
    REQUIRE(write(*P, in));
    CHECK(encoded_size(in) == P->B.count);
    P->r_pos = 0;
    WorldSound out;
    REQUIRE(read(*P, out));
    return out;
}

WorldSound voice()
{
    WorldSound s;
    s.op = WorldSoundOp::play;
    s.id = 42;
    s.source = WorldSoundSource::voice;
    s.object = object_id(1234);
    s.file = "characters_voice\\human_01\\stalker\\states\\idle\\idle_1";
    s.bone = "bip01_head";
    s.flags = 0;
    s.delay = 0.25f;
    s.min_distance = 1.5f;
    s.max_distance = 50.f;
    s.pos = { 10.f, 2.f, -3.f };
    s.volume = 0.8f;
    s.frequency = 1.f;
    return s;
}
} // namespace

TEST_CASE("world sound: every operation round-trips")
{
    const WorldSound play = voice();
    CHECK(round_trip(play) == play);

    WorldSound other;
    other.id = 7;
    other.op = WorldSoundOp::stop;
    CHECK(round_trip(other) == other);
    other.op = WorldSoundOp::stop_deferred;
    CHECK(round_trip(other) == other);
    other.op = WorldSoundOp::set_position;
    other.pos = { 1.f, 2.f, 3.f };
    CHECK(round_trip(other) == other);
    other.op = WorldSoundOp::set_volume;
    other.pos = {};
    other.volume = 0.3f;
    CHECK(round_trip(other) == other);
    other.op = WorldSoundOp::set_frequency;
    other.volume = 1.f;
    other.frequency = 1.2f;
    CHECK(round_trip(other) == other);
}

TEST_CASE("world sound: play without feedback has no number, control needs one")
{
    WorldSound fire_and_forget = voice();
    fire_and_forget.id = 0;
    fire_and_forget.source = WorldSoundSource::script;
    CHECK(round_trip(fire_and_forget) == fire_and_forget);

    WorldSound stop;
    stop.op = WorldSoundOp::stop;
    stop.id = 0;
    CHECK_FALSE(write(*std::make_unique<NET_Packet>(), stop));
}

TEST_CASE("world sound: play needs a file, unknown values are rejected")
{
    WorldSound s = voice();
    s.file = "";
    CHECK_FALSE(write(*std::make_unique<NET_Packet>(), s));

    s = voice();
    auto P = std::make_unique<NET_Packet>();
    REQUIRE(write(*P, s));
    P->B.data[0] = 0; // op вне перечисления
    P->r_pos = 0;
    WorldSound out;
    CHECK_FALSE(read(*P, out));

    REQUIRE(write(*(P = std::make_unique<NET_Packet>()), s));
    P->B.data[5] = 9; // source вне перечисления (после op и id)
    P->r_pos = 0;
    CHECK_FALSE(read(*P, out));
}
