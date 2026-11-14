// net771 (E3-E6, doc/architecture_plan.md): самописец, стражи владения, именованные замки.
#include "tests.h"

#include "Core/xrCore/Threading/FlightRecorder.h"
#include "Core/xrCore/Threading/Guards.h"
#include "Core/xrCore/Threading/Lock.hpp"
#include "Core/xrCore/Threading/ScopeLock.hpp"

#include <cstring>
#include <string>
#include <thread>

TEST_CASE("flight recorder: an event of this thread is in the dump")
{
    xray::flight::Mark("xrTests", "net771 flight marker");
    static char out[64 * 1024];
    const size_t len = xray::flight::Dump(out, sizeof(out), 200);
    REQUIRE(len > 0);
    if (xray::flight::Enabled())
        CHECK(std::strstr(out, "net771 flight marker") != nullptr);
}

TEST_CASE("exclusive guard: nested entry on one thread, free for another thread afterwards")
{
    Threading::ExclusiveGuard guard;
    guard.enter("outer");
    guard.enter("inner"); // тот же поток - можно
    guard.assert_free("same thread");
    guard.leave();
    guard.leave();
    bool other_ok = false;
    std::thread(
        [&]
        {
            guard.assert_free("other thread, guard is free");
            guard.enter("other");
            guard.leave();
            other_ok = true;
        })
        .join();
    CHECK(other_ok);
}

TEST_CASE("lock: name, place of creation, scoped enter/leave")
{
    Lock named{ "xrTests lock", LockRank::fs };
    CHECK(std::string(named.Name()) == "xrTests lock");
    Lock unnamed;
    CHECK(std::strstr(unnamed.Name(), "test_threading.cpp") != nullptr);
    {
        ScopeLock scope{ &named };
        CHECK(named.IsLocked());
        ScopeLock nested{ &unnamed };
        CHECK(unnamed.IsLocked());
    }
    CHECK_FALSE(named.IsLocked());
    CHECK_FALSE(unnamed.IsLocked());
}
