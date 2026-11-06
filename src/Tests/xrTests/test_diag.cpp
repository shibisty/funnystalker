// net194 (R6): ключ -mp_diag (mp/diag/diag.h). Строгие флаги mp/ (см.
// test_mp_core.cpp).
#ifdef _MSC_VER
#    pragma warning(push, 2)
#endif
#include "tests.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

#include "Game/xrGame/mp/diag/diag.h"

using namespace mp::diag;

namespace
{
constexpr u32 mask_of(std::string_view params)
{
    return parse_channels(params).mask;
}
} // namespace

// Разбор - constexpr: ошибка в нём видна уже при сборке.
static_assert(mask_of("") == 0);
static_assert(mask_of("-mp_diag all") == all_channels);
static_assert(mask_of("-mp_diag events") == bit(Channel::events));

TEST_CASE("diag: channels from the command line")
{
    CHECK(mask_of("") == 0);
    CHECK(mask_of("-headless -start server(all/single/alife/new) client(localhost)") == 0);
    CHECK(mask_of("-mp_diag events,timing") == (bit(Channel::events) | bit(Channel::timing)));
    CHECK(mask_of("-headless -mp_diag stalkers -hang_ms 8000") == bit(Channel::stalkers));
    CHECK(mask_of("-mp_diag frame,,anim,") == (bit(Channel::frame) | bit(Channel::anim)));
    CHECK(mask_of("-mp_diag all") == all_channels);
    CHECK(mask_of("-mp_diag events,all") == all_channels);
}

TEST_CASE("diag: bare key means every channel")
{
    CHECK(mask_of("-mp_diag") == all_channels);
    CHECK(mask_of("-mp_diag -headless") == all_channels);
    CHECK(mask_of("-headless -mp_diag  ") == all_channels);
}

TEST_CASE("diag: other keys and unknown names")
{
    CHECK(mask_of("-mp_diagnose events") == 0); // другой ключ
    CHECK(mask_of("x-mp_diag events") == 0);    // не начало слова
    const Parsed p = parse_channels("-mp_diag events,nope,camera,");
    CHECK(p.mask == (bit(Channel::events) | bit(Channel::camera)));
    CHECK(p.unknown == 1);
    CHECK(parse_channels("-mp_diag Events").unknown == 1); // имена - строчными
}

TEST_CASE("diag: every channel has a name the parser accepts")
{
    for (u8 i = 0; i < channel_count; ++i)
    {
        const Channel c = static_cast<Channel>(i);
        const std::string prefix = "-mp_diag ";
        CHECK(std::strcmp(channel_name(c), "?") != 0);
        CHECK(mask_of(prefix + channel_name(c)) == bit(c));
    }
}
