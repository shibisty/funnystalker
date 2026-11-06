#pragma once
// net224: перепись кадра - куда уходит время главного потока и воркеров.
// Замер перед выбором «анимация / физика / рендер первым» (doc/physics_plan.md).
//
// Включается ключом -frame_diag. Раз в 5 с пишет в лог:
//   ~ frame.census: кадры, fps; кадр, move, graph (render, parallel), sleep -
//     мс за кадр, медиана/p95/максимум;
//   ~ frame.census <семья>: самые дорогие вёдра семьи - мс за кадр на главном
//     потоке (среднее/p95/максимум) и вызовов в секунду; на воркерах - мс в
//     секунду; у вёдер-счётчиков - значение за кадр;
//   ~ frame.census worst: худший кадр окна и восемь самых дорогих вёдер в нём.
//
// Ведро - пара (семья, имя). Семья - литерал ("seq", "shed", "ucl", "bones",
// "ph", "level", "ai" ...), имя - литерал или typeid(...).name(). Внутри одной
// семьи вёдра не вложены друг в друга; семьи - вложены (seq:CLevel включает
// ucl:* и level:*), поэтому суммировать строки разных семей нельзя.
//
// Выключено - Scope стоит одного чтения статического bool. Включено - один
// захват мьютекса на запись; для замера этого достаточно.
#include <cstdint>
#include <typeinfo> // typeid(...).name() у вызывающих
#include <utility>

#include "xr_diag.h"

namespace frame_census
{
#if XR_DIAG
[[nodiscard]] XRCORE_API bool enabled() noexcept;
[[nodiscard]] XRCORE_API std::uint64_t now_ns() noexcept;

// С любого потока. Главный поток (тот, что зовёт end_frame) копит значения
// по кадрам, остальные - сумму за окно.
XRCORE_API void add_time(const char* family, const char* name, std::uint64_t ns) noexcept;
XRCORE_API void add_count(const char* family, const char* name, std::uint64_t value) noexcept;

// net400 (T0, doc/threads_plan.md): часть кадра - кто читает и пишет состояние мира и когда. Литерал:
// "move" (FrameMove: логика), "render" (стадия render), "other" (между ними, загрузка). Одна на все
// потоки: воркер, который в это время работает на рендер, тоже попадает в "render".
XRCORE_API void set_section(const char* name) noexcept;
[[nodiscard]] XRCORE_API const char* section() noexcept;

struct FrameTimes
{
    std::uint64_t move_ns{};     // FrameMove: seqFrame (логика)
    std::uint64_t graph_ns{};    // граф кадра: стадии render и parallel_seq
    std::uint64_t sleep_ns{};    // сон под ограничителем fps
    std::uint64_t render_ns{};   // стадия render (главный поток)
    std::uint64_t parallel_ns{}; // стадия parallel_seq (воркер)
};

// Раз в кадр, из CRenderDevice, в конце кадра. Печать - раз в 5 с.
XRCORE_API void end_frame(const FrameTimes& times) noexcept;

// net225: отдельная операция дольше порога (15 мс) - строкой в лог:
//   ~ frame.census slow: <семья>:<имя> 123.4 ms <подробность>
// Не больше 40 строк за окно. Подробность (имя объекта, секция спавна,
// тип события) считается только для медленных.
[[nodiscard]] XRCORE_API std::uint64_t slow_threshold_ns() noexcept;
XRCORE_API void report_slow(const char* family, const char* name, std::uint64_t ns, const char* detail) noexcept;
#else
// net750: Release и Master Gold - перепись кадра не компилируется. Пустые встроенные функции: вызовы
// и ветки под enabled() компилятор выбрасывает целиком, вызывающий код менять не нужно.
struct FrameTimes
{
    std::uint64_t move_ns{}, graph_ns{}, sleep_ns{}, render_ns{}, parallel_ns{};
};
[[nodiscard]] constexpr bool enabled() noexcept { return false; }
[[nodiscard]] constexpr std::uint64_t now_ns() noexcept { return 0; }
constexpr void add_time(const char*, const char*, std::uint64_t) noexcept {}
constexpr void add_count(const char*, const char*, std::uint64_t) noexcept {}
constexpr void set_section(const char*) noexcept {}
[[nodiscard]] constexpr const char* section() noexcept { return ""; }
constexpr void end_frame(const FrameTimes&) noexcept {}
[[nodiscard]] constexpr std::uint64_t slow_threshold_ns() noexcept { return ~std::uint64_t(0); }
constexpr void report_slow(const char*, const char*, std::uint64_t, const char*) noexcept {}
#endif // XR_DIAG

// Время в ведро и, если дольше порога, строка slow. detail() -> строка
// (xr_string или shared_str - что угодно с c_str()); зовётся после операции,
// поэтому не должна трогать объект, который мог умереть.
template <class Detail>
class SlowScope
{
    const char* m_family;
    const char* m_name;
    std::uint64_t m_start;
    Detail m_detail;

public:
    SlowScope(const char* family, const char* name, Detail detail)
        : m_family(family), m_name(name), m_start(enabled() ? now_ns() : 0), m_detail(std::move(detail)) {}
    ~SlowScope()
    {
        if (!m_start)
            return;
        const std::uint64_t ns = now_ns() - m_start;
        add_time(m_family, m_name, ns);
        if (ns >= slow_threshold_ns())
        {
            const auto text = m_detail();
            report_slow(m_family, m_name, ns, text.c_str());
        }
    }
    SlowScope(const SlowScope&) = delete;
    SlowScope& operator=(const SlowScope&) = delete;
};

class Scope
{
    const char* m_family;
    const char* m_name;
    std::uint64_t m_start;

public:
    Scope(const char* family, const char* name) noexcept
        : m_family(family), m_name(name), m_start(enabled() ? now_ns() : 0) {}
    ~Scope()
    {
        if (m_start)
            add_time(m_family, m_name, now_ns() - m_start);
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
} // namespace frame_census
