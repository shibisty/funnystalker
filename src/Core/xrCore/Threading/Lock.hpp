#pragma once
#include <atomic>
#include <source_location>

#include "Core/xrCore/common/Noncopyable.hpp"
#include "ThreadSafety.h" // net771 (E6)

#ifdef CONFIG_PROFILE_LOCKS // старое (давно не собиралось); имя замка теперь - первый аргумент конструктора (net771)
#define MUTEX_PROFILE_PREFIX_ID #mutexes /
#define MUTEX_PROFILE_ID(a) MACRO_TO_STRING(CONCATENIZE(MUTEX_PROFILE_PREFIX_ID, a))
#endif

// net771 (E6, doc/architecture_plan.md): Lock с именем и рангом.
//
// Debug (не Mixed) - проверка порядка захвата (lockdep): каждый поток помнит, какие замки держит; первая пара
// «держу A - беру B» запоминается, и если где-то потом «держу B - беру A» - это готовая взаимная блокировка двух
// потоков, даже если сейчас она не случилась. Ранг (0 - без ранга): брать можно только в порядке возрастания;
// держу ранг 500 - беру 300 - нарушение. Оба нарушения - мягкие: один раз на пару в лог со стеком и в самописец,
// -strict_locks - FATAL.
//
// Mixed с Tracy - именованные замки видны на графике (кто ждёт, сколько, кто держит).
//
// Имя - строковый литерал; без имени в сообщениях - место создания (source_location).
namespace LockRank
{
enum : unsigned
{
    none = 0,
    resources = 250,   // net911: реестр xrResources (под ним - только контейнеры; FS - вне его)
    fs = 300,          // CLocatorAPI
    spatial = 400,     // ISpatial_DB
    cdb = 450,         // xrCDB MODEL
    log = 1000,        // лог: писать можно под любым замком (под ним - только обратный вызов консоли)
    containers = 1100, // str_container, smem_container - листья: внутри ничего не берут
};
}

class XR_CAPABILITY("mutex") XRCORE_API Lock
{
    struct LockImpl* impl{};

public:
    // не explicit: агрегаты с полем Lock инициализируются через {} (копирующая инициализация)
    Lock(const char* name = nullptr, unsigned rank = LockRank::none,
        std::source_location where = std::source_location::current());
    ~Lock();

    Lock(Lock& other) = delete;
    Lock& operator=(Lock& other) = delete;

    Lock(Lock&& other) noexcept(false);
    Lock& operator=(Lock&& other) noexcept(false);

    void Enter() XR_ACQUIRE();
    bool TryEnter() XR_TRY_ACQUIRE(true);
    void Leave() XR_RELEASE();

    bool IsLocked() const { return !!lockCounter; }
    [[nodiscard]] const char* Name() const noexcept;

private:
    std::atomic_int lockCounter;
};
