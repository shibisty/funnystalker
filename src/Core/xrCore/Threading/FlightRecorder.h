#pragma once
// net765 (E3, doc/architecture_plan.md): самописец (flight recorder).
//
// У каждого потока из реестра (ThreadRegistry) - своё кольцо последних событий: строки лога, смена работы
// (стадии графа кадра xrJobs), начало кадра, отметки. Запись - без замков и без выделений (кольцо выделяется
// один раз, при первой записи потока): один писатель на кольцо, читатель - обработчик падения или сторож.
//
// При падении (Crashpad), зависании (сторож) и FATAL/VERIFY - все кольца сливаются по времени (самые свежие
// события), текст - во вложение отчёта flight_recorder.txt и последние строки - в лог. Работает и в Release.
// -no_flight - выключить.
#include <cstddef>

namespace xray::flight
{
enum class Kind : unsigned char
{
    log,   // строка лога (текст)
    work,  // поток взялся за работу: стадия xrJobs и т.п. (литерал)
    frame, // начало кадра (номер)
    mark,  // отметка в коде: литерал + необязательный текст
};

// Ключи командной строки (-no_flight). Вызывается из xrDebug::Initialize; до вызова запись включена.
XRCORE_API void Initialize(const char* commandLine) noexcept;
[[nodiscard]] XRCORE_API bool Enabled() noexcept;

// literal - строковый литерал (хранится указатель), text - копируется (обрезается)
XRCORE_API void Record(Kind kind, const char* literal, const char* text = nullptr) noexcept;
inline void Mark(const char* literal, const char* text = nullptr) noexcept { Record(Kind::mark, literal, text); }
XRCORE_API void Markf(const char* literal, const char* format, ...) noexcept;

// Слить кольца: последние max_events событий по времени, строками "-12.345 ms f1234 <поток> <вид> <текст>".
// Без выделений и замков (можно из обработчика падения). Возвращает длину.
XRCORE_API size_t Dump(char* out, size_t size, size_t max_events = 400) noexcept;
// В файл (статический буфер; обработчик падения, сторож). false - не вышло
XRCORE_API bool DumpToFile(const char* path, size_t max_events = 400) noexcept;
// Последние события - в лог (FATAL, консоль flight_dump)
XRCORE_API void DumpToLog(size_t max_events = 40) noexcept;
} // namespace xray::flight

// Отметка: XR_FLIGHT("level_load") / XR_FLIGHTF("net_connect", "%s:%d", host, port)
#define XR_FLIGHT(literal) ::xray::flight::Mark(literal)
#define XR_FLIGHTF(literal, ...) ::xray::flight::Markf(literal, __VA_ARGS__)
