#pragma once
// net758 (E1, doc/architecture_plan.md): реестр потоков - роль, имя и «что делает сейчас» у каждого потока.
//
// Зачем: в отчёте о падении и у сторожа зависаний видно не только стеки, но и кто есть кто (главный, воркер задач,
// сеть, звук) и где каждый был: стадия графа кадра (xrJobs), задача. Записи - без замков и без выделений памяти:
// одно чтение thread_local и одна запись атомика на смену работы. Описание для отчёта - DescribeThreads() в
// готовый буфер (можно звать из обработчика падения).
//
// Роль ставит тот, кто создаёт поток: Threading::RunThread(ThreadRole::net, "net-client-recv", ...); чужие потоки
// (обратный вызов miniaudio, поток хоста SDK) - RegisterCurrentThread() при первом входе.
#include <atomic>
#include <cstddef>

namespace Threading
{
enum class ThreadRole : unsigned char
{
    unknown,
    primary,  // главный поток движка (кадр, логика); не "main" - SDL делает #define main SDL_main
    job,      // воркер TaskManager / xrJobs
    render,   // свой поток рендера (если появится)
    sound,    // микшер звука (поток miniaudio)
    net,      // приём сети, синхронизация времени
    loader,   // фоновая загрузка и построение (CDB, прогрев голосов)
    watchdog, // сторож зависаний
    host,     // поток хоста (Python/Qt в SDK)
};

[[nodiscard]] XRCORE_API const char* RoleName(ThreadRole role) noexcept;

// Записать поток в реестр (имя ОС не меняет - для этого SetCurrentThreadName)
XRCORE_API void RegisterCurrentThread(ThreadRole role, const char* name) noexcept;
XRCORE_API void SetCurrentThreadRole(ThreadRole role) noexcept;
[[nodiscard]] XRCORE_API ThreadRole CurrentThreadRole() noexcept;

// Что поток делает сейчас: строковый литерал (имя стадии, задачи) или nullptr
XRCORE_API void SetCurrentWork(const char* literal) noexcept;
[[nodiscard]] XRCORE_API const char* CurrentWork() noexcept;

// net764 (E1, хвост): чья задача выполняется. Задача TaskManager запоминает номер потока, который её поставил
// (PushTask), воркер на время выполнения - «помогает» ему. В описании: "... <- for main 'primary' render_sun",
// т.е. видно, для какой стадии/работы постановщика крутится задача, хотя у самой задачи имени нет.
constexpr unsigned char no_thread_slot = 0xFF;
[[nodiscard]] XRCORE_API unsigned char CurrentThreadSlot() noexcept; // no_thread_slot - не в реестре
XRCORE_API void SetCurrentHelping(unsigned char slot) noexcept;
[[nodiscard]] XRCORE_API unsigned char CurrentHelping() noexcept;

class HelpScope
{
    unsigned char m_prev;

public:
    explicit HelpScope(unsigned char slot) noexcept : m_prev(CurrentHelping()) { SetCurrentHelping(slot); }
    ~HelpScope() { SetCurrentHelping(m_prev); }
    HelpScope(const HelpScope&) = delete;
    HelpScope& operator=(const HelpScope&) = delete;
};

// Номер кадра движка (главный поток, раз в кадр) - в описание и отчёт
XRCORE_API void SetFrame(unsigned frame) noexcept;
[[nodiscard]] XRCORE_API unsigned Frame() noexcept;

// Описание всех живых потоков строками "<id> <роль> '<имя>' <работа>" в out (с нулём в конце).
// Без выделений памяти и замков. Возвращает длину.
XRCORE_API size_t DescribeThreads(char* out, size_t size) noexcept;
// net765: кратко "роль 'имя'" по номеру слота - для самописца. os_id - id потока, записавшего событие:
// слот мог перейти к другому потоку, тогда false (имя уже не его)
XRCORE_API bool DescribeSlotShort(unsigned char slot, unsigned long long os_id, char* out, size_t size) noexcept;
// Один поток по id ОС (сторож зависаний): false - его нет в реестре
XRCORE_API bool DescribeThread(unsigned long long os_id, char* out, size_t size) noexcept;

// Работа на время блока: Threading::WorkScope work("physics");
class WorkScope
{
    const char* m_prev;

public:
    explicit WorkScope(const char* literal) noexcept : m_prev(CurrentWork()) { SetCurrentWork(literal); }
    ~WorkScope() { SetCurrentWork(m_prev); }
    WorkScope(const WorkScope&) = delete;
    WorkScope& operator=(const WorkScope&) = delete;
};
} // namespace Threading
