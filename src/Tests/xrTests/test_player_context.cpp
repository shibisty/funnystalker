// player_context (net158): "от чьего имени идёт вызов". Закрепляем то, на
// чём стоит хук db.actor (net172): вложенность с восстановлением и
// независимость потоков (thread_local, под Lua на игрока в 17.7).
#include "tests.h"

#include "Game/xrGame/mp/core/player_context.h"

#include <thread>

namespace
{
// player_context хранит только указатель - CActor не разыменовывается.
CActor* fake_actor(uintptr_t n)
{
    return reinterpret_cast<CActor*>(n * 16);
}
} // namespace

TEST_CASE("player_context: world code has no acting player")
{
    CHECK(player_context::acting() == nullptr);
}

TEST_CASE("player_context: nested scopes restore the previous player")
{
    {
        player_context a(fake_actor(1));
        CHECK(player_context::acting() == fake_actor(1));
        {
            player_context b(fake_actor(2));
            CHECK(player_context::acting() == fake_actor(2));
        }
        CHECK(player_context::acting() == fake_actor(1));
    }
    CHECK(player_context::acting() == nullptr);
}

TEST_CASE("player_context: each thread has its own acting player")
{
    player_context main_ctx(fake_actor(1));
    CActor* seen_in_thread = fake_actor(99);
    CActor* inside_thread = nullptr;
    std::thread t(
        [&]
        {
            seen_in_thread = player_context::acting();
            player_context worker(fake_actor(3));
            inside_thread = player_context::acting();
        });
    t.join();
    CHECK(seen_in_thread == nullptr);
    CHECK(inside_thread == fake_actor(3));
    CHECK(player_context::acting() == fake_actor(1));
}
