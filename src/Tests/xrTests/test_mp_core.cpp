// mp/core: строгие id и XR_EXPECT. Файл собирается со строгими флагами
// каталога mp/ (/W4 /permissive- ...) - заодно проверка, что заголовки mp/
// их выдерживают. Заголовки движка подключаются раньше и на уровне движка:
// их /W4 не касается (в mp/ они тоже приходят из StdAfx.h).
#ifdef _MSC_VER
#    pragma warning(push, 2)
#endif
#include "tests.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

#include "Game/xrGame/mp/core/expect.h"
#include "Game/xrGame/mp/core/ids.h"
#include "Game/xrGame/mp/core/role.h"

#include <type_traits>

// Строгий id не превращается в число и обратно сам по себе.
static_assert(!std::is_convertible_v<mp::ObjectId, u16>);
static_assert(!std::is_convertible_v<u16, mp::ObjectId>);
static_assert(sizeof(mp::ObjectId) == sizeof(u16));

TEST_CASE("mp::ObjectId: raw/object_id are inverse, none is invalid")
{
    CHECK(mp::raw(mp::object_id(1234)) == 1234);
    CHECK(mp::valid(mp::object_id(0)));
    CHECK_FALSE(mp::valid(mp::ObjectId::none));
    CHECK(mp::raw(mp::ObjectId::none) == 0xffff);
}

namespace
{
int g_failures = 0;
pcstr g_last_condition = nullptr;

void counting_sink(pcstr condition, pcstr, int)
{
    ++g_failures;
    g_last_condition = condition;
}

struct sink_guard
{
    mp::expect_sink_fn prev = mp::expect_sink();

    sink_guard()
    {
        mp::expect_sink() = &counting_sink;
        g_failures = 0;
        g_last_condition = nullptr;
    }

    ~sink_guard()
    {
        mp::expect_sink() = prev;
    }
};

int checked_div(int a, int b)
{
    XR_EXPECT(b != 0, return -1);
    return a / b;
}
} // namespace

TEST_CASE("XR_EXPECT: passes silently when the condition holds")
{
    sink_guard guard;
    CHECK(checked_div(6, 3) == 2);
    CHECK(g_failures == 0);
}

TEST_CASE("XR_EXPECT: reports and runs the action when the condition fails")
{
    sink_guard guard;
    CHECK(checked_div(6, 0) == -1);
    CHECK(g_failures == 1);
    REQUIRE(g_last_condition != nullptr);
    CHECK(xr_strcmp(g_last_condition, "b != 0") == 0);
}

// ------------------------------------------------------------------ жетоны (net187)

// Жетон нельзя сделать самому и нельзя получить из жетона другой стороны:
// серверная функция (const ServerAuthority&) из клиентского пути не вызывается.
static_assert(!std::is_default_constructible_v<mp::ServerAuthority>);
static_assert(!std::is_default_constructible_v<mp::ClientView>);
static_assert(!std::is_constructible_v<mp::ServerAuthority, mp::ClientView>);
static_assert(!std::is_constructible_v<mp::ClientView, mp::ServerAuthority>);
static_assert(std::is_copy_constructible_v<mp::ServerAuthority>);

struct mp::TestTokens
{
    static ServerAuthority server()
    {
        return {};
    }

    static ClientView client()
    {
        return {};
    }
};

namespace
{
int side(const mp::ServerAuthority&)
{
    return 1;
}

int side(const mp::ClientView&)
{
    return 2;
}
} // namespace

TEST_CASE("mp role tokens: each side's code takes only its own token")
{
    CHECK(side(mp::TestTokens::server()) == 1);
    CHECK(side(mp::TestTokens::client()) == 2);
}
