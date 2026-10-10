// net755 (E0, doc/architecture_plan.md): отчёты о падениях - sentry-native + Crashpad. См. CrashReport.h.
#include "stdafx.h"
#pragma hdrstop

#include "CrashReport.h"

#if defined(XR_USE_SENTRY)
#include <sentry.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>

#if defined(XR_PLATFORM_WINDOWS)
#   include <dbghelp.h>
#   pragma comment(lib, "dbghelp.lib")
#else
#   include <unistd.h>
#endif

bool TryFlushLog(); // log.cpp: сброс лога без ожидания замка (в обработчике падения замок может держать упавший поток)

namespace fs = std::filesystem;

namespace xray::crash
{
namespace
{
std::atomic_bool g_active{ false };
string_path g_db{};    // база Crashpad: reports\*.dmp и служебное sentry
string_path g_local{}; // события без DSN (зависания, ошибки) и полные дампы
bool g_full_dump{ false };
bool g_upload{ false };

std::mutex g_attach_lock;
xr_vector<xr_string> g_attached;

std::atomic<u32> g_crumb_second{ 0 };
std::atomic<u32> g_crumb_count{ 0 };

// ключ целым словом: "-bugtrap" не срабатывает от "-bugtrap_x"
bool has_key(pcstr params, pcstr key)
{
    const size_t len = std::strlen(key);
    for (pcstr p = std::strstr(params, key); p; p = std::strstr(p + 1, key))
    {
        const bool starts = p == params || p[-1] == ' ';
        const char next = p[len];
        if (starts && (next == 0 || next == ' '))
            return true;
    }
    return false;
}

// значение ключа - до пробела: "-sentry_dsn https://..."
bool key_value(pcstr params, pcstr key, char* out, size_t size)
{
    const size_t len = std::strlen(key);
    for (pcstr p = std::strstr(params, key); p; p = std::strstr(p + 1, key))
    {
        if ((p != params && p[-1] != ' ') || p[len] != ' ')
            continue;
        pcstr v = p + len;
        while (*v == ' ')
            ++v;
        size_t n = 0;
        while (v[n] && v[n] != ' ' && n + 1 < size)
        {
            out[n] = v[n];
            ++n;
        }
        out[n] = 0;
        return n > 0;
    }
    return false;
}

fs::path module_dir()
{
#if defined(XR_PLATFORM_WINDOWS)
    HMODULE module{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&module_dir), &module);
    wchar_t path[MAX_PATH * 2]{};
    GetModuleFileNameW(module, path, DWORD(std::size(path)));
    return fs::path(path).parent_path();
#else
    char path[4096]{};
    const ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (n <= 0)
        return fs::current_path();
    path[n] = 0;
    return fs::path(path).parent_path();
#endif
}

fs::path database_dir(const fs::path& fallback)
{
#if defined(XR_PLATFORM_WINDOWS)
    if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA"); local && *local)
        return fs::path(local) / L"OpenXRay" / L"crashdb";
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg)
        return fs::path(xdg) / "OpenXRay" / "crashdb";
    if (const char* home = std::getenv("HOME"); home && *home)
        return fs::path(home) / ".local" / "share" / "OpenXRay" / "crashdb";
#endif
    return fallback / "crashdb";
}

pcstr build_name()
{
#if defined(MASTER_GOLD)
    return "master_gold";
#elif defined(MIXED)
    return "mixed";
#elif defined(DEBUG)
    return "debug";
#else
    return "release";
#endif
}

void stamp(char* out, size_t size)
{
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#if defined(XR_PLATFORM_WINDOWS)
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    std::strftime(out, size, "%Y%m%d-%H%M%S", &tm);
}

// Без DSN: каждое событие - файлом в local\ (envelope: JSON события и вложения целиком)
void local_send(sentry_envelope_t* envelope, void*)
{
    static std::atomic<u32> counter{ 0 };
    char when[32];
    stamp(when, sizeof(when));
    string_path path;
    xr_sprintf(path, "%s%s%s_%u.envelope", g_local, DELIMITER, when, counter.fetch_add(1));
    sentry_envelope_write_to_file(envelope, path);
    sentry_envelope_free(envelope);
}

#if defined(XR_PLATFORM_WINDOWS)
MINIDUMP_TYPE dump_flags(bool full)
{
    auto flags = MINIDUMP_TYPE(MiniDumpWithDataSegs | MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory |
        MiniDumpWithProcessThreadData | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
    if (full)
        flags = MINIDUMP_TYPE(flags | MiniDumpWithFullMemory | MiniDumpIgnoreInaccessibleMemory |
            MiniDumpWithHandleData | MiniDumpWithFullMemoryInfo);
    return flags;
}

// Свой минидамп процесса (зависание - без падения, -full_memory_dump - вся память). false - не вышло
bool write_dump(pcstr path, EXCEPTION_POINTERS* exception, bool full)
{
    const HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    MINIDUMP_EXCEPTION_INFORMATION info{};
    info.ThreadId = GetCurrentThreadId();
    info.ExceptionPointers = exception;
    info.ClientPointers = FALSE;
    const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, dump_flags(full),
        exception ? &info : nullptr, nullptr, nullptr);
    CloseHandle(file);
    return ok != FALSE;
}
#endif

// В падающем процессе: только то, что безопасно - лог на диск (вложение читает уже обработчик Crashpad),
// по -full_memory_dump - полный дамп рядом. Событие не трогаем.
sentry_value_t on_crash(const sentry_ucontext_t* uctx, sentry_value_t event, sentry_hint_t*, void*)
{
    TryFlushLog();
#if defined(XR_PLATFORM_WINDOWS)
    if (g_full_dump && uctx)
    {
        char when[32];
        stamp(when, sizeof(when));
        string_path path;
        xr_sprintf(path, "%s%scrash_%s_full.dmp", g_local, DELIMITER, when);
        write_dump(path, const_cast<EXCEPTION_POINTERS*>(&uctx->exception_ptrs), true);
    }
#else
    (void)uctx;
#endif
    return event;
}

u32 g_last_run_crashes = 0;
void on_crashed_last_run(const sentry_envelope_t*, void*) { ++g_last_run_crashes; }

sentry_value_t breadcrumb(pcstr category, pcstr message, pcstr level)
{
    sentry_value_t crumb = sentry_value_new_breadcrumb("default", message);
    sentry_value_set_by_key(crumb, "category", sentry_value_new_string(category));
    sentry_value_set_by_key(crumb, "level", sentry_value_new_string(level));
    return crumb;
}
} // namespace

bool Initialize(pcstr params)
{
    if (g_active)
        return true;
    params = params ? params : "";
    if (has_key(params, "-bugtrap") || std::getenv("XR_NO_SENTRY"))
        return false;

    const fs::path dir = module_dir();
#if defined(XR_PLATFORM_WINDOWS)
    const fs::path library = dir / L"sentry.dll";
    const fs::path handler = dir / L"crashpad_handler.exe";
#else
    const fs::path library = dir / "libsentry.so";
    const fs::path handler = dir / "crashpad_handler";
#endif
    std::error_code ec;
    // sentry.dll грузится отложенно: без неё первый вызов sentry_* уронил бы процесс - проверяем заранее
    if (!fs::exists(library, ec) || !fs::exists(handler, ec))
        return false;

    const fs::path db = database_dir(dir);
    const fs::path local = db / "local";
    fs::create_directories(local, ec);
    xr_strcpy(g_db, db.string().c_str());
    xr_strcpy(g_local, local.string().c_str());
    g_full_dump = has_key(params, "-full_memory_dump");

    sentry_options_t* options = sentry_options_new();
#if defined(XR_PLATFORM_WINDOWS)
    sentry_options_set_handler_pathw(options, handler.wstring().c_str());
    sentry_options_set_database_pathw(options, db.wstring().c_str());
#else
    sentry_options_set_handler_path(options, handler.string().c_str());
    sentry_options_set_database_path(options, db.string().c_str());
#endif

    char dsn[512]{};
    if (!key_value(params, "-sentry_dsn", dsn, sizeof(dsn)))
    {
        if (const char* env = std::getenv("XR_SENTRY_DSN"); env && *env)
            xr_strcpy(dsn, env);
    }
    g_upload = dsn[0] != 0;
    if (g_upload)
    {
        sentry_options_set_dsn(options, dsn);
        sentry_options_set_auto_session_tracking(options, 1); // доля сессий без падений - на сервере
    }
    else
    {
        sentry_options_set_transport(options, sentry_transport_new(local_send));
        sentry_options_set_auto_session_tracking(options, 0);
    }

    string256 release;
    xr_sprintf(release, "openxray@%s", xrCore::GetBuildCommit());
    sentry_options_set_release(options, release);
    sentry_options_set_environment(options, build_name());
    sentry_options_set_max_breadcrumbs(options, 200);
    sentry_options_set_symbolize_stacktraces(options, 1);
    sentry_options_set_shutdown_timeout(options, 2000);
    sentry_options_set_on_crash(options, on_crash, nullptr);
    sentry_options_set_on_crashed_last_run(options, on_crashed_last_run, nullptr);
    if (has_key(params, "-sentry_debug"))
        sentry_options_set_debug(options, 1);

    if (sentry_init(options) != 0) // options отдаются sentry и в случае ошибки
        return false;
    g_active = true;

    sentry_set_tag("build", build_name());
    sentry_set_tag("commit", xrCore::GetBuildCommit());
    sentry_set_tag("branch", xrCore::GetBuildBranch());
    sentry_set_extra("command_line", sentry_value_new_string(params));

    Msg("* crash: Crashpad on, reports -> %s%s", g_db, g_upload ? " (upload to Sentry)" : "");
    if (g_last_run_crashes)
        Msg("! crash: previous run crashed (%u report(s)) - %s%sreports", g_last_run_crashes, g_db, DELIMITER);
    return true;
}

void Shutdown()
{
    if (!g_active.exchange(false))
        return;
    sentry_close();
}

bool Active() { return g_active; }
pcstr DatabasePath() { return g_active ? g_db : ""; }

void AttachFile(pcstr path)
{
    if (!g_active || !path || !*path)
        return;
    std::scoped_lock lock(g_attach_lock);
    for (const xr_string& p : g_attached)
    {
        if (p == path)
            return;
    }
    g_attached.emplace_back(path);
    sentry_attach_file(path);
}

void OnFilesystemInitialized(pcstr logPath, pcstr userConfigPath)
{
    AttachFile(logPath);
    AttachFile(userConfigPath);
}

void SetTag(pcstr key, pcstr value)
{
    if (g_active)
        sentry_set_tag(key, value ? value : "");
}

void SetExtra(pcstr key, pcstr value)
{
    if (g_active)
        sentry_set_extra(key, sentry_value_new_string(value ? value : ""));
}

void Breadcrumb(pcstr category, pcstr message, pcstr level)
{
    if (g_active)
        sentry_add_breadcrumb(breadcrumb(category, message, level));
}

void OnLogLine(pcstr line)
{
    if (!g_active || !line || line[0] != '!')
        return;
    // не больше 20 в секунду: поток одинаковых ошибок вытеснил бы из 200 крошек всё остальное
    const u32 second = u32(std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    if (g_crumb_second.exchange(second) != second)
        g_crumb_count = 0;
    if (g_crumb_count.fetch_add(1) >= 20)
        return;
    sentry_add_breadcrumb(breadcrumb("log", line, "error"));
}

void OnFatal(pcstr text)
{
    if (!g_active)
        return;
    sentry_set_extra("fatal", sentry_value_new_string(text ? text : ""));
    sentry_set_tag("fatal", "1");
    sentry_add_breadcrumb(breadcrumb("fatal", text ? text : "", "fatal"));
    TryFlushLog();
}

void CaptureHang(pcstr reason)
{
    if (!g_active)
        return;
    sentry_set_extra("hang", sentry_value_new_string(reason ? reason : ""));
    TryFlushLog();
#if defined(XR_PLATFORM_WINDOWS)
    char when[32];
    stamp(when, sizeof(when));
    string_path path;
    xr_sprintf(path, "%s%shang_%s.dmp", g_local, DELIMITER, when);
    if (write_dump(path, nullptr, g_full_dump))
    {
        sentry_capture_minidump(path);
        Msg("! crash: hang dump - %s", path);
    }
    else
#endif
    {
        sentry_value_t event = sentry_value_new_message_event(SENTRY_LEVEL_ERROR, "hang", reason ? reason : "hang");
        sentry_capture_event(event);
    }
    sentry_remove_extra("hang");
}
} // namespace xray::crash

#else // XR_USE_SENTRY

namespace xray::crash
{
bool Initialize(pcstr) { return false; }
void Shutdown() {}
bool Active() { return false; }
pcstr DatabasePath() { return ""; }
void OnFilesystemInitialized(pcstr, pcstr) {}
void AttachFile(pcstr) {}
void SetTag(pcstr, pcstr) {}
void SetExtra(pcstr, pcstr) {}
void Breadcrumb(pcstr, pcstr, pcstr) {}
void OnLogLine(pcstr) {}
void OnFatal(pcstr) {}
void CaptureHang(pcstr) {}
} // namespace xray::crash

#endif // XR_USE_SENTRY
