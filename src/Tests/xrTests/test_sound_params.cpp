// net199 (S2): параметры звука - ogg-комментарий, файл-спутник, умолчания по
// типу (xrSound/SoundRender_Params.h).
#include "tests.h"

#include "Engine/Sound/xrSound/SoundRender_Params.h"

#include <vector>

using namespace sound_params;

namespace
{
template <class T>
void put(std::vector<u8>& b, T v)
{
    const u8* p = reinterpret_cast<const u8*>(&v);
    b.insert(b.end(), p, p + sizeof(v));
}

std::vector<u8> comment_v3(float min, float max, float volume, u32 gt, float ai)
{
    std::vector<u8> b;
    put(b, u32(3));
    put(b, min);
    put(b, max);
    put(b, volume);
    put(b, gt);
    put(b, ai);
    return b;
}
} // namespace

TEST_CASE("sound params: ogg comment of all three SDK versions")
{
    Params p;
    const auto v3 = comment_v3(2.f, 75.f, 0.8f, 0x20004000u, 30.f);
    REQUIRE(parse_ogg_comment(v3.data(), v3.size(), p));
    CHECK(*p.min_dist == 2.f);
    CHECK(*p.max_dist == 75.f);
    CHECK(*p.volume == 0.8f);
    CHECK(*p.game_type == 0x20004000u);
    CHECK(*p.max_ai_dist == 30.f);

    std::vector<u8> v2;
    put(v2, u32(2));
    put(v2, 1.f);
    put(v2, 40.f);
    put(v2, 0.5f);
    put(v2, u32(0x80200000u));
    Params q;
    REQUIRE(parse_ogg_comment(v2.data(), v2.size(), q));
    CHECK(*q.volume == 0.5f);
    CHECK(*q.max_ai_dist == 40.f); // у v2 слышимость ИИ = дальность

    std::vector<u8> v1;
    put(v1, u32(1));
    put(v1, 1.f);
    put(v1, 20.f);
    put(v1, u32(7));
    Params r;
    REQUIRE(parse_ogg_comment(v1.data(), v1.size(), r));
    CHECK(*r.volume == 1.f);
    CHECK(*r.game_type == 7u);
}

TEST_CASE("sound params: broken or foreign comments are ignored, not fatal")
{
    Params p;
    const auto v3 = comment_v3(2.f, 75.f, 1.f, 0, 30.f);
    for (size_t size = 0; size < v3.size(); ++size)
        CHECK_FALSE(parse_ogg_comment(v3.data(), size, p)); // обрезан
    CHECK(p.empty());

    std::vector<u8> foreign;
    put(foreign, u32(1768845139u)); // «TITLE=...» - обычный комментарий ogg (так в ЧН)
    put(foreign, 1.f);
    put(foreign, 2.f);
    CHECK_FALSE(parse_ogg_comment(foreign.data(), foreign.size(), p));

    const auto bad = comment_v3(1.f, 0.f, 1.f, 0, 0.f); // дальность 0 - битый
    CHECK_FALSE(parse_ogg_comment(bad.data(), bad.size(), p));
    CHECK(p.empty());
}

TEST_CASE("sound params: defaults by type are the measured medians")
{
    const Resolved voice = defaults(type::monster | type::talking);
    CHECK(voice.min_dist == 1.5f);
    CHECK(voice.max_dist == 50.f);
    CHECK(voice.max_ai_dist == 30.f);

    const Resolved shot = defaults(type::weapon | type::shooting);
    CHECK(shot.max_dist == 200.f);
    CHECK(shot.max_ai_dist == 55.f);

    CHECK(defaults(type::weapon | type::hiding).max_dist == shot.max_dist); // класс оружия
    const Resolved none = defaults(0);
    CHECK(none.max_dist == 300.f); // прежние умолчания движка
    CHECK(none.max_ai_dist == 300.f);
}

TEST_CASE("sound params: caller, sidecar, comment, defaults - field by field")
{
    Params comment;
    const auto v3 = comment_v3(2.f, 75.f, 0.9f, type::monster | type::talking, 30.f);
    REQUIRE(parse_ogg_comment(v3.data(), v3.size(), comment));

    Params sidecar; // моддер задал только слышимость для ИИ
    sidecar.max_ai_dist = 60.f;

    Params file = comment;
    file.overlay(sidecar);
    const Resolved r = resolve(file, 0);
    CHECK(r.min_dist == 2.f);
    CHECK(r.max_dist == 75.f);
    CHECK(r.volume == 0.9f);
    CHECK(r.max_ai_dist == 60.f);

    // Файл без комментария и без спутника: умолчания типа, заданного при создании.
    const Resolved bare = resolve(Params{}, type::weapon | type::shooting);
    CHECK(bare.max_dist == 200.f);
    CHECK(bare.max_ai_dist == 55.f);

    // Спутник задал только дальность - слышимость ИИ не больше неё.
    Params only_range;
    only_range.max_dist = 20.f;
    CHECK(resolve(only_range, type::weapon | type::shooting).max_ai_dist == 20.f);

    // Тип из спутника важнее типа вызывающего для умолчаний.
    Params typed;
    typed.game_type = type::world | type::object_exploding;
    CHECK(resolve(typed, type::monster | type::talking).max_dist == 500.f);
}

TEST_CASE("sound params: game type by name or number")
{
    CHECK(game_type_from_name("weapon_shooting") == (type::weapon | type::shooting));
    CHECK(game_type_from_name("monster_talking") == (type::monster | type::talking));
    CHECK(game_type_from_name("no_sound") == 0u);
    CHECK(game_type_from_name("0x80200000") == 0x80200000u);
    CHECK(game_type_from_name("2149580800") == 0x80200000u);
    CHECK_FALSE(game_type_from_name("Weapon_Shooting").has_value()); // имена строчными
    CHECK_FALSE(game_type_from_name("0x1ffffffff").has_value());
    CHECK_FALSE(game_type_from_name("").has_value());
    CHECK_FALSE(game_type_from_name("12ab").has_value());
}
