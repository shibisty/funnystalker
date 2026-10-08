// net196: счётчик ссылок shared_str под нагрузкой нескольких потоков.
//
// Клиент 25.09 упал в str_container::clean (выход в меню, stat_memory):
// счётчик str_value менялся обычным ++/-- с главного потока, TaskScheduler и
// потока прогрева голосов, обновления терялись, живая строка получала ноль,
// clean() её освобождал. Тест: потоки берут и отпускают одну и ту же строку
// (из литерала - через dock, и копией), главный поток в это время чистит пул.
// В конце у строки ровно одна ссылка - та, что держит тест.
#include "tests.h"

#include <atomic>
#include <thread>
#include <vector>

TEST_CASE("shared_str: reference count survives concurrent use and pool cleaning")
{
    const shared_str held("net196 shared string under threads");
    REQUIRE(held._get() != nullptr);
    const u32 before = held._get()->dwReference;

    std::atomic<bool> go{ false };
    std::atomic<int> running{ 0 };
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
    {
        threads.emplace_back(
            [&go, &running]
            {
                ++running;
                while (!go.load())
                    std::this_thread::yield();
                for (int i = 0; i < 100000; ++i)
                {
                    shared_str a("net196 shared string under threads"); // dock
                    shared_str b = a;                                   // копия
                    shared_str c;
                    c = b;
                    a = nullptr;
                }
                --running;
            });
    }
    while (running.load() < 4)
        std::this_thread::yield();
    go = true;
    while (running.load() > 0)
        g_pStringContainer->clean(); // как mem_compact на главном потоке
    for (std::thread& th : threads)
        th.join();

    CHECK(held._get()->dwReference == before);
    CHECK(held == shared_str("net196 shared string under threads"));
}
