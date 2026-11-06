#pragma once
// net755 (E0, doc/architecture_plan.md): отчёты о падениях - sentry-native с бэкендом Crashpad.
//
// Crashpad - отдельный процесс (crashpad_handler.exe): минидамп снимается и тогда, когда в игре испорчена куча,
// переполнен стек или поток завис. Без DSN всё остаётся на диске (база - %LOCALAPPDATA%\OpenXRay\crashdb:
// reports\*.dmp - падения, local\*.envelope - зависания и прочие события); с DSN (-sentry_dsn <dsn> или переменная
// окружения XR_SENTRY_DSN) - ещё и на сервер Sentry.
//
// В отчёт идут: лог и user.ltx (вложения), теги (рендер, уровень, сборка, коммит), текст R_ASSERT/FATAL,
// хлебные крошки (строки лога "!", события движка), имена потоков. -full_memory_dump - дополнительно полный
// дамп памяти рядом с отчётом. -bugtrap - старый обработчик (BugTrap) вместо Crashpad.
//
// Нет sentry.dll рядом с xrCore (сборка без sentry, ARM64) - Initialize() возвращает false, остальные функции
// ничего не делают; xrDebug тогда ставит BugTrap.

namespace xray::crash
{
XRCORE_API bool Initialize(pcstr commandLine);
XRCORE_API void Shutdown();
[[nodiscard]] XRCORE_API bool Active();
[[nodiscard]] XRCORE_API pcstr DatabasePath(); // "" - не активен

// После инициализации ФС: лог и пользовательский конфиг - во вложения отчёта
XRCORE_API void OnFilesystemInitialized(pcstr logPath, pcstr userConfigPath);
XRCORE_API void AttachFile(pcstr path);

XRCORE_API void SetTag(pcstr key, pcstr value);   // короткое, по нему ищут: renderer, level, game_mode
XRCORE_API void SetExtra(pcstr key, pcstr value); // длинное: текст ошибки, параметры
XRCORE_API void Breadcrumb(pcstr category, pcstr message, pcstr level = "info");

// Строка лога (log.cpp, под замком лога): ошибки "!" - хлебными крошками, не чаще 20 в секунду
XRCORE_API void OnLogLine(pcstr line);

// R_ASSERT / FATAL перед падением: текст ошибки - в отчёт того же падения (одно событие, не два)
XRCORE_API void OnFatal(pcstr text);

// Зависание (сторож): минидамп всех потоков без падения + событие с причиной.
// net766: дамп снимает отдельный процесс (тот же exe с -xr_dump_process) - см. DumpProcessMain
XRCORE_API void CaptureHang(pcstr reason);

#if defined(XR_PLATFORM_WINDOWS)
// net766: режим помощника - зовётся из WinMain до движка, если в командной строке есть -xr_dump_process
XRCORE_API int DumpProcessMain(pcstr commandLine);
#endif
} // namespace xray::crash
