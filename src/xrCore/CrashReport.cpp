// net755 (E0, doc/architecture_plan.md): отчёты о падениях - sentry-native + Crashpad. См. CrashReport.h.
#include "stdafx.h"
#pragma hdrstop

#include "CrashReport.h"

#if defined(XR_USE_SENTRY)
#include <sentry.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <mutex>

#include "Threading/ThreadRegistry.h" // net758
#include "Threading/FlightRecorder.h" // net765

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
string_path g_flight{}; // net765: самописец - вложение каждого отчёта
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

// net764 (E0, хвост): дампы зависаний копятся в local (под ASan - по ~140 МБ). Оставляем keep самых новых.
// net766: и конверты *.envelope - без DSN локальный транспорт кладёт в них копию минидампа
void prune_files(pcstr dir, pcstr pattern, size_t keep)
{
    string_path mask;
    xr_sprintf(mask, "%s%s%s", dir, DELIMITER, pattern);
    WIN32_FIND_DATAA fd;
    const HANDLE find = FindFirstFileA(mask, &fd);
    if (find == INVALID_HANDLE_VALUE)
        return;
    xr_vector<std::pair<u64, xr_string>> dumps;
    do
    {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            dumps.emplace_back(u64(fd.ftLastWriteTime.dwHighDateTime) << 32 | fd.ftLastWriteTime.dwLowDateTime,
                fd.cFileName);
    } while (FindNextFileA(find, &fd));
    FindClose(find);
    if (dumps.size() <= keep)
        return;
    std::sort(dumps.begin(), dumps.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = keep; i < dumps.size(); ++i)
    {
        string_path path;
        xr_sprintf(path, "%s%s%s", dir, DELIMITER, dumps[i].second.c_str());
        DeleteFileA(path);
    }
}

// net766: дамп зависания - ДРУГИМ процессом (тот же exe с ключом -xr_dump_process, см. DumpProcessMain).
// MiniDumpWriteDump своего процесса останавливает все потоки и сам берёт замок загрузчика и кучи: если
// остановленный поток держал их (клиент 12.10 грузил уровень), запись встаёт навсегда - игра «зависла» уже из-за
// сторожа, файл дампа 0 байт. Чужой процесс читает память через ReadProcessMemory, замков игры не трогает.
bool write_dump_out_of_process(pcstr path, bool full)
{
    wchar_t exe[MAX_PATH * 2];
    if (!GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe))))
        return false;
    wchar_t wpath[MAX_PATH * 2];
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, int(std::size(wpath))))
        return false;
    wchar_t cmd[MAX_PATH * 6];
    swprintf_s(cmd, L"\"%s\" -xr_dump_process %lu %d \"%s\"", exe, GetCurrentProcessId(), full ? 1 : 0, wpath);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    const DWORD wait = WaitForSingleObject(pi.hProcess, 180 * 1000);
    DWORD code = 1;
    if (wait == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &code);
    else
        TerminateProcess(pi.hProcess, 2);
    CloseHandle(pi.hProcess);
    return wait == WAIT_OBJECT_0 && code == 0;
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
// net758: потоки из реестра (роль, имя, стадия/работа) и кадр - в событие падения. Буфер статический:
// в падающем процессе куча может быть испорчена, своё описание собираем без выделений.
char g_threads_text[16 * 1024];

void add_threads(sentry_value_t event)
{
    Threading::DescribeThreads(g_threads_text, sizeof(g_threads_text));
    sentry_value_t extra = sentry_value_get_by_key(event, "extra");
    if (sentry_value_is_null(extra))
    {
        extra = sentry_value_new_object();
        sentry_value_set_by_key(event, "extra", extra);
    }
    sentry_value_set_by_key(extra, "threads", sentry_value_new_string(g_threads_text));
    char frame[16];
    std::snprintf(frame, sizeof(frame), "%u", Threading::Frame());
    sentry_value_t tags = sentry_value_get_by_key(event, "tags");
    if (sentry_value_is_null(tags))
    {
        tags = sentry_value_new_object();
        sentry_value_set_by_key(event, "tags", tags);
    }
    sentry_value_set_by_key(tags, "frame", sentry_value_new_string(frame));
    if (const char* work = Threading::CurrentWork())
        sentry_value_set_by_key(tags, "crashed_work", sentry_value_new_string(work)); // стадия упавшего потока
    sentry_value_set_by_key(tags, "crashed_role", sentry_value_new_string(Threading::RoleName(Threading::CurrentThreadRole())));
}

sentry_value_t on_crash(const sentry_ucontext_t* uctx, sentry_value_t event, sentry_hint_t* hint, void*)
{
    TryFlushLog();
    xray::flight::DumpToFile(g_flight); // net765 (E3): события всех потоков до падения - вложением
    add_threads(event);
#if defined(XR_PLATFORM_WINDOWS)
    if (g_full_dump && uctx)
    {
        char when[32];
        stamp(when, sizeof(when));
        string_path path;
        xr_sprintf(path, "%s%scrash_%s_full.dmp", g_local, DELIMITER, when);
        if (write_dump(path, const_cast<EXCEPTION_POINTERS*>(&uctx->exception_ptrs), true) && hint)
            sentry_hint_attach_file(hint, path); // полный дамп - вложением того же отчёта
    }
#else
    (void)uctx;
    (void)hint;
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

    // net765 (E3): самописец - файл пишется при падении/зависании, вложение регистрируется заранее
    xr_sprintf(g_flight, "%s%sflight_recorder.txt", g_local, DELIMITER);
    std::remove(g_flight); // прошлый не должен уйти с новым отчётом
    AttachFile(g_flight);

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
    Threading::DescribeThreads(g_threads_text, sizeof(g_threads_text)); // net758
    sentry_set_extra("threads", sentry_value_new_string(g_threads_text));
    TryFlushLog();
    xray::flight::DumpToFile(g_flight); // net765
#if defined(XR_PLATFORM_WINDOWS)
    char when[32];
    stamp(when, sizeof(when));
    string_path path;
    prune_files(g_local, "hang_*.dmp", 4); // net764: с новым - не больше 5
    prune_files(g_local, "*.envelope", 9); // net766
    xr_sprintf(path, "%s%shang_%s.dmp", g_local, DELIMITER, when);
    if (write_dump_out_of_process(path, g_full_dump)) // net766: не своим процессом - см. выше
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
    sentry_remove_extra("threads");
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

// net766: помощник дампа зависаний. Тот же exe, запущенный с "-xr_dump_process <pid> <full 0/1> \"<путь>\"",
// до движка (WinMain) снимает минидамп процесса pid и выходит: 0 - готово.
#if defined(XR_PLATFORM_WINDOWS)
#   include <dbghelp.h>
#   pragma comment(lib, "dbghelp.lib")

namespace xray::crash
{
int DumpProcessMain(pcstr args)
{
    unsigned long pid = 0;
    int full = 0;
    char path[MAX_PATH * 2]{};
    const char* p = strstr(args, "-xr_dump_process");
    if (!p || sscanf_s(p, "-xr_dump_process %lu %d \"%519[^\"]\"", &pid, &full, path, unsigned(sizeof(path))) != 3 || !pid || !*path)
        return 3;
    const HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE, pid);
    if (!process)
        return 4;
    const HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        CloseHandle(process);
        return 5;
    }
    auto flags = MINIDUMP_TYPE(MiniDumpWithDataSegs | MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory |
        MiniDumpWithProcessThreadData | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
    if (full)
        flags = MINIDUMP_TYPE(flags | MiniDumpWithFullMemory | MiniDumpIgnoreInaccessibleMemory |
            MiniDumpWithHandleData | MiniDumpWithFullMemoryInfo);
    const BOOL ok = MiniDumpWriteDump(process, pid, file, flags, nullptr, nullptr, nullptr);
    CloseHandle(file);
    CloseHandle(process);
    if (!ok)
        DeleteFileA(path);
    return ok ? 0 : 6;
}
} // namespace xray::crash
#endif
