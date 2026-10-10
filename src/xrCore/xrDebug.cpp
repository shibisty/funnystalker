#include "stdafx.h"
#pragma hdrstop

#include "xrDebug.h"
#include "Debug/StackTrace.h"
#include "os_clipboard.h"
#include "log.h"
#include "Threading/ScopeLock.hpp"
#include "CrashReport.h" // net755: sentry-native + Crashpad

#include <SDL.h>

#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <filesystem>

#if defined(XR_PLATFORM_WINDOWS)
#   include <dbghelp.h>
#   include <direct.h>
#   include <new.h> // for _set_new_mode
#   include <errorrep.h> // ReportFault

#   define USE_BUG_TRAP
#   ifdef USE_BUG_TRAP
#       include "BugTrap.h"
#   endif

#   include "Debug/dxerr.h"
#endif

#if defined(XR_PLATFORM_LINUX) || defined(XR_PLATFORM_APPLE) || defined(XR_PLATFORM_BSD)
#   if __has_include(<sys/ptrace.h>)
#       include <sys/ptrace.h>
#       define PTRACE_AVAILABLE

#       if defined(XR_PLATFORM_APPLE) || defined(XR_PLATFORM_BSD)
#           define PTRACE_TRACEME PT_TRACE_ME
#           define PTRACE_DETACH PT_DETACH
#       endif
#   endif
#endif

constexpr SDL_MessageBoxButtonData buttons[] =
{
    /* .flags, .buttonid, .text */
    { 0, (int)AssertionResult::ignore, "Continue"  },
    { 0, (int)AssertionResult::tryAgain, "Try again" },

    { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT |
      SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,
         (int)AssertionResult::abort, "Cancel" }
};

AssertionResult xrDebug::ShowMessage(pcstr title, pcstr message, bool simpleMode)
{
#ifdef XR_PLATFORM_WINDOWS // because Windows default Message box is fancy
    HWND hwnd = nullptr;
    if (windowHandler)
        hwnd = static_cast<HWND>(windowHandler->GetApplicationWindowHandle());

    if (simpleMode)
    {
        MessageBox(hwnd, message, title, MB_OK | MB_ICONERROR | MB_SYSTEMMODAL);
        return AssertionResult::ok;
    }

    const int result = MessageBox(hwnd, message, title,
        MB_CANCELTRYCONTINUE | MB_ICONERROR | MB_SYSTEMMODAL);

    switch (result)
    {
    case IDCANCEL: return AssertionResult::abort;
    case IDTRYAGAIN: return AssertionResult::tryAgain;
    case IDCONTINUE: return AssertionResult::ignore;
    default: return AssertionResult::undefined;
    }
#else
    if (simpleMode)
    {
        SDL_Window* parent = windowHandler ? windowHandler->GetApplicationWindow() : nullptr;
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, message, parent);
        return AssertionResult::ok;
    }

    SDL_MessageBoxData data =
    {
        SDL_MESSAGEBOX_ERROR,
        windowHandler ? windowHandler->GetApplicationWindow() : nullptr,
        title, message, SDL_arraysize(buttons), buttons, nullptr
    };

    int button = -1;
    SDL_ShowMessageBox(&data, &button);
    return (AssertionResult)button;
#endif
}

SDL_AssertState SDLAssertionHandler(const SDL_AssertData* data,
    void* /*userdata*/)
{
    if (data->always_ignore)
        return SDL_ASSERTION_ALWAYS_IGNORE;

    static constexpr pcstr desc = "SDL2 assertion triggered";
    bool alwaysIgnore = false;

    const auto result = xrDebug::Fail(alwaysIgnore,
        { data->filename, data->linenum, data->function },
        data->condition, desc);

    switch (result)
    {
    case AssertionResult::ignore:
        return SDL_ASSERTION_ALWAYS_IGNORE;

    case AssertionResult::tryAgain:
        return SDL_ASSERTION_RETRY;

    case AssertionResult::abort:
        return SDL_ASSERTION_ABORT;

    case AssertionResult::undefined:
    case AssertionResult::ok:
    default:
        return SDL_ASSERTION_IGNORE;
    }
}

IWindowHandler* xrDebug::windowHandler = nullptr;
IUserConfigHandler* xrDebug::userConfigHandler = nullptr;
xrDebug::UnhandledExceptionFilter xrDebug::PrevFilter = nullptr;
bool xrDebug::s_installedProcessWideHandlers = true;

namespace
{
// The engine's own command line, not the process's.
//
// Every check here used to call the Win32 GetCommandLine(), which is fine while
// the engine owns the .exe and wrong the moment it does not: embedded in the
// SDK the process is python.exe, so `-no_call_stack_assert` passed to
// CApplication was invisible and asserts came up without a stack. Initialize()
// already receives the real thing, so keep it.
string4096 s_commandLine{};

bool CommandLineHas(pcstr option)
{
    return s_commandLine[0] != 0 && strstr(s_commandLine, option) != nullptr;
}
} // namespace
xrDebug::OutOfMemoryCallbackFunc xrDebug::OutOfMemoryCallback = nullptr;
string_path xrDebug::BugReportFile;
bool xrDebug::ErrorAfterDialog = false;
bool xrDebug::ShowErrorMessage = true;

#ifdef PROFILE_CRITICAL_SECTIONS
Lock xrDebug::failLock(MUTEX_PROFILE_ID(xrDebug::Backend));
#else
Lock xrDebug::failLock;
#endif

void xrDebug::SetBugReportFile(const char* fileName) { xr_strcpy(BugReportFile, fileName); }

void xrDebug::LogStackTrace(const char* header)
{
    xr_vector<xr_string> stackTrace = BuildStackTrace();
    Msg("%s", header);
    for (const auto& frame : stackTrace)
    {
        Msg("%s", frame.c_str());
    }
}


// Bounded append into a fixed buffer. Two reasons the reporter cannot use a
// bare xr_sprintf for this:
//   * xr_sprintf is vsprintf_s outside MASTER_GOLD, and vsprintf_s does not
//     truncate - it calls the CRT invalid-parameter handler, which calls
//     Fail(), which calls GatherInfo again. That is a closed loop, and it ends
//     with the stack gone;
//   * on failure it returns -1, and `buffer += -1` walks the cursor backwards
//     through the text already written.
// Truncating is the right behaviour for a message box; the log keeps the full
// text either way.
static int AppendBounded(char* at, const char* oneAboveBuffer, pcstr format, ...)
{
    const ptrdiff_t left = oneAboveBuffer - at;
    if (left < 2)
        return 0;

    va_list args;
    va_start(args, format);
    const int written = vsnprintf(at, size_t(left), format, args);
    va_end(args);

    if (written < 0)
        return 0;
    return written < left ? written : int(left) - 1;
}

void xrDebug::GatherInfo(char* assertionInfo, size_t bufferSize, const ErrorLocation& loc, const char* expr,
                         const char* desc, const char* arg1, const char* arg2)
{
    char* buffer = assertionInfo;
    if (!expr)
        expr = "<no expression>";
    bool extendedDesc = desc && strchr(desc, '\n');
    pcstr prefix = "[error] ";
    const char* oneAboveBuffer = assertionInfo + bufferSize;
    buffer += AppendBounded(buffer, oneAboveBuffer, "\nFATAL ERROR\n\n");
    buffer += AppendBounded(buffer, oneAboveBuffer, "%sExpression    : %s\n", prefix, expr);
    buffer += AppendBounded(buffer, oneAboveBuffer, "%sFunction      : %s\n", prefix, loc.Function);
    buffer += AppendBounded(buffer, oneAboveBuffer, "%sFile          : %s\n", prefix, loc.File);
    buffer += AppendBounded(buffer, oneAboveBuffer, "%sLine          : %d\n", prefix, loc.Line);
    if (extendedDesc)
    {
        buffer += AppendBounded(buffer, oneAboveBuffer, "\n%s\n", desc);
        if (arg1)
        {
            buffer += AppendBounded(buffer, oneAboveBuffer, "%s\n", arg1);
            if (arg2)
                buffer += AppendBounded(buffer, oneAboveBuffer, "%s\n", arg2);
        }
    }
    else
    {
        buffer += AppendBounded(buffer, oneAboveBuffer, "%sDescription   : %s\n", prefix, desc);
        if (arg1)
        {
            if (arg2)
            {
                buffer += AppendBounded(buffer, oneAboveBuffer, "%sArgument 0    : %s\n", prefix, arg1);
                buffer += AppendBounded(buffer, oneAboveBuffer, "%sArgument 1    : %s\n", prefix, arg2);
            }
            else
                buffer += AppendBounded(buffer, oneAboveBuffer, "%sArguments     : %s\n", prefix, arg1);
        }
    }
    buffer += AppendBounded(buffer, oneAboveBuffer, "\n");

    Log(assertionInfo);
    FlushLog();

    buffer = assertionInfo;
#if defined(XR_PLATFORM_WINDOWS)
    // Polarity now matches the flag's own name, and matches how the very same
    // flag is used for hardware exceptions further down this file: there the
    // stack is collected BY DEFAULT and suppressed by the flag, here it was the
    // other way round. One key meaning opposite things in two places is why no
    // setting of it ever produced a stack for both - you lost it either on
    // asserts or on crashes.
    if (DebuggerIsPresent() || CommandLineHas("-no_call_stack_assert"))
        return;
#endif

    Log("stack trace:\n");
    buffer += AppendBounded(buffer, oneAboveBuffer, "stack trace:\n\n");

    xr_vector<xr_string> stackTrace = BuildStackTrace();
    for (size_t i = 2; i < stackTrace.size(); i++)
    {
        // The log always gets every frame; the dialog buffer takes what fits.
        // A deep trace is easily past 4096 bytes at ~150 per frame, and that
        // overflow used to reach the CRT handler - see the latch on it.
        Log(stackTrace[i].c_str());
        buffer += AppendBounded(buffer, oneAboveBuffer, "%s\n", stackTrace[i].c_str());
    }

    FlushLog();
    os_clipboard::copy_to_clipboard(assertionInfo);
}

void xrDebug::Fatal(const ErrorLocation& loc, const char* format, ...)
{
    string1024 desc;
    va_list args;
    va_start(args, format);
    vsnprintf(desc, sizeof(desc), format, args);
    va_end(args);
    bool ignoreAlways = true;
    Fail(ignoreAlways, loc, nullptr, "fatal error", desc);
}

AssertionResult xrDebug::Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr, long hresult, const char* arg1,
                   const char* arg2)
{
    return Fail(ignoreAlways, loc, expr, xrDebug::ErrorToString(hresult), arg1, arg2);
}

AssertionResult xrDebug::Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr, const char* desc, const char* arg1,
                   const char* arg2)
{
    ScopeLock lock(&failLock);

    if (windowHandler)
        windowHandler->OnErrorDialog(true); // Call it only after locking so that multiple threads won't call this function simultaneously.

    ErrorAfterDialog = true;
    string4096 assertionInfo;
    GatherInfo(assertionInfo, sizeof(assertionInfo), loc, expr, desc, arg1, arg2);

    if (ShowErrorMessage)
    {
        // Bounded, not xr_strcat. GatherInfo above may have filled the buffer
        // to the brim (a deep stack trace does), and strcat_s with no room left
        // does not truncate - it calls the CRT invalid-parameter handler, which
        // reports a second, empty FATAL box on top of the real error. That is
        // the "error with no text" that follows every script error.
        char* const end = assertionInfo + sizeof(assertionInfo);
        AppendBounded(assertionInfo + xr_strlen(assertionInfo), end,
            "\r\n"
            "Press CANCEL to abort execution\r\n"
            "Press TRY AGAIN to continue execution\r\n"
            "Press CONTINUE to continue execution and ignore all the errors of this type\r\n"
            "\r\n");
    }

    FlushLog();

    bool resetFullscreen = false;
    AssertionResult result = AssertionResult::abort;
    if (Core.PluginMode)
        /*result =*/ ShowMessage("X-Ray error", assertionInfo); // Do not assign 'result'
    else
    {
        if (ShowErrorMessage)
            result = ShowMessage("Fatal error", assertionInfo, false);

        switch (result)
        {
        case AssertionResult::tryAgain:
            ErrorAfterDialog = false;
            resetFullscreen = windowHandler != nullptr;
            break;

        case AssertionResult::ignore:
            ErrorAfterDialog = false;
            ignoreAlways = true;
            resetFullscreen = windowHandler != nullptr;
            break;

        case AssertionResult::undefined:
            xr_strcat(assertionInfo, SDL_GetError());
            [[fallthrough]];
        case AssertionResult::abort:
            [[fallthrough]];
        default:
            xray::crash::OnFatal(assertionInfo); // net755: текст ошибки - в отчёт Crashpad этого же падения
#ifdef USE_BUG_TRAP
            if (!xray::crash::Active())
                BT_SetUserMessage(assertionInfo);
#endif
            // calling DEBUG_BREAK with no debugger will trigger the crash handler (Crashpad or BugTrap)
            // we must hide the window
            if (windowHandler && !DebuggerIsPresent())
                windowHandler->OnFatalError();
            DEBUG_BREAK;
        } // switch (result)
    }

    if (resetFullscreen)
        windowHandler->OnErrorDialog(false); // Call it only before unlocking so that multiple threads won't call this function simultaneously.

    return result;
}

AssertionResult xrDebug::Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr, const std::string& desc,
                   const char* arg1, const char* arg2)
{
    return Fail(ignoreAlways, loc, expr, desc.c_str(), arg1, arg2);
}

[[noreturn]]
void xrDebug::DoExit(const std::string& message)
{
    ScopeLock lock(&failLock);

    if (windowHandler)
        windowHandler->OnErrorDialog(true);

    FlushLog();

    if (ShowErrorMessage)
    {
        const auto result = ShowMessage(Core.ApplicationName, message.c_str(), false);
        if (result != AssertionResult::abort && DebuggerIsPresent())
            DEBUG_BREAK;
    }
    else
        ShowMessage(Core.ApplicationName, message.c_str());

    if (windowHandler)
        windowHandler->OnFatalError();

#if defined(XR_PLATFORM_WINDOWS)
    TerminateProcess(GetCurrentProcess(), 1);
#else
    exit(1);
#endif
    // if you're under debugger, you can jump here manually
    if (windowHandler)
        windowHandler->OnErrorDialog(false);
}

pcstr xrDebug::ErrorToString(long code)
{
    const char* result = nullptr;
#if defined(XR_PLATFORM_WINDOWS)
    static string1024 descStorage;
    DXGetErrorDescription(code, descStorage, sizeof(descStorage));
    if (!result)
    {
        FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM, 0, code, 0, descStorage, sizeof(descStorage) - 1, 0);
        result = descStorage;
    }
#endif
    return result;
}

int out_of_memory_handler(size_t size)
{
    xrDebug::OutOfMemoryCallbackFunc cb = xrDebug::GetOutOfMemoryCallback();
    if (cb)
        cb();
    else
    {
        Memory.mem_compact();
        const size_t processHeap = Memory.mem_usage();
        const auto [ecoStringsBytes, ecoStringsCount] = g_pStringContainer->stat_economy();
        const size_t ecoSmem = g_pSharedMemoryContainer->stat_economy();
        Msg("* [x-ray]: process heap[%zu K]", processHeap / 1024);
        Msg("* [x-ray]: shared strings: memory[%ld K], count[%lu]", ecoStringsBytes / 1024, ecoStringsCount);
        Msg("* [x-ray]: shared memory[%ld K]", ecoSmem);
    }
    xrDebug::Fatal(DEBUG_INFO, "Out of memory. Memory request: %zu K", size / 1024);
    return 1;
}

extern pcstr log_name();

void WINAPI xrDebug::PreErrorHandler(INT_PTR)
{
#if defined(USE_BUG_TRAP) && defined(XR_PLATFORM_WINDOWS)
    if (xr_FS && FS.m_Flags.test(CLocatorAPI::flReady))
    {
        string_path cfg_full_name;
        __try
        {
            // Code below copied from CCC_LoadCFG::Execute (xr_ioc_cmd.cpp)
            // XXX: Refactor Console to accept user config filename on initialization or even construction!
            // XXX: Maybe refactor CCC_LoadCFG, move code for loading user.ltx into a generic function
            const auto cfg_name = userConfigHandler ? userConfigHandler->GetUserConfigFileName() : "user.ltx";
            FS.update_path(cfg_full_name, "$app_data_root$", cfg_name);

            if (!FS.exist(cfg_full_name))
                FS.update_path(cfg_full_name, "$fs_root$", cfg_name);

            if (!FS.exist(cfg_full_name))
                xr_strcpy(cfg_full_name, cfg_name);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            xr_strcpy(cfg_full_name, "user.ltx");
        }
        BT_AddLogFile(cfg_full_name);
    }

    if (*BugReportFile)
        BT_AddLogFile(BugReportFile);

    BT_SaveSnapshot(nullptr);
#endif
}

void xrDebug::SetupExceptionHandler()
{
    // net755 (E0): Crashpad (отдельный процесс) - основной; BugTrap - если sentry.dll нет или ключ -bugtrap
    if (xray::crash::Initialize(s_commandLine))
    {
#if defined(XR_PLATFORM_WINDOWS)
        const auto prevMode = SetErrorMode(SEM_NOGPFAULTERRORBOX);
        SetErrorMode(prevMode | SEM_NOGPFAULTERRORBOX);
#endif
        return;
    }
#if defined(USE_BUG_TRAP) && defined(XR_PLATFORM_WINDOWS)
    const auto commandLine = s_commandLine;

    // disable 'appname has stopped working' popup dialog
    const auto prevMode = SetErrorMode(SEM_NOGPFAULTERRORBOX);
    SetErrorMode(prevMode | SEM_NOGPFAULTERRORBOX);
    BT_InstallSehFilter();

    if (!GEnv.isDedicatedServer && !strstr(commandLine, "-silent_error_mode"))
        BT_SetActivityType(BTA_SHOWUI);
    else
        BT_SetActivityType(BTA_SAVEREPORT);
    BT_SetDialogMessage(BTDM_INTRO2,
                        "This is OpenXRay crash reporting client. "
                        "To help the development process, "
                        "please Submit Bug or save report and email it manually (button More...)."
                        "\r\n"
                        "Many thanks in advance and sorry for the inconvenience.");
    BT_SetPreErrHandler(PreErrorHandler, 0);
    BT_SetAppName("OpenXRay");
    BT_SetReportFormat(BTRF_TEXT);
    BT_SetFlags(BTF_DETAILEDMODE | BTF_ATTACHREPORT);

    auto minidumpFlags = MiniDumpWithDataSegs|
        MiniDumpWithIndirectlyReferencedMemory |
        MiniDumpScanMemory |
        MiniDumpWithProcessThreadData |
        MiniDumpWithThreadInfo;

    if (strstr(commandLine, "-full_memory_dump"))
        minidumpFlags |= MiniDumpWithFullMemory | MiniDumpIgnoreInaccessibleMemory;
    else if (strstr(commandLine, "-detailed_minidump"))
        minidumpFlags |= MiniDumpWithIndirectlyReferencedMemory;

    BT_SetDumpType(minidumpFlags);
    //BT_SetSupportEMail("cop-crash-report@stalker-game.com");
    BT_SetSupportEMail("openxray@yahoo.com");
    BT_SetSupportURL("https://github.com/OpenXRay/xray-16/issues");
#endif
}

void xrDebug::OnFilesystemInitialized()
{
    // net755: лог и user.ltx - вложения отчёта Crashpad; без него - лог в BugTrap, как раньше
    string_path path{};
    FS.update_path(path, "$logs$", log_name(), false);
    std::error_code ec;
    const auto logPath = std::filesystem::absolute(std::filesystem::path(path), ec).string();
    if (xray::crash::Active())
    {
        string_path cfg{};
        const auto cfgName = userConfigHandler ? userConfigHandler->GetUserConfigFileName() : "user.ltx";
        FS.update_path(cfg, "$app_data_root$", cfgName);
        if (!FS.exist(cfg))
            FS.update_path(cfg, "$fs_root$", cfgName);
        xray::crash::OnFilesystemInitialized(logPath.c_str(), FS.exist(cfg) ? cfg : nullptr);
        if (*BugReportFile)
            xray::crash::AttachFile(BugReportFile);
        return;
    }
#ifdef USE_BUG_TRAP
    BT_AddLogFile(logPath.c_str());

    if (FS.update_path(path, "$app_data_root$", "reports", false))
    {
        BT_SetReportFilePath(path);
    }
#endif
}

bool xrDebug::DebuggerIsPresent()
{
#ifdef XR_PLATFORM_WINDOWS
    return IsDebuggerPresent();
#elif defined(PTRACE_AVAILABLE)
    if (ptrace(PTRACE_TRACEME, 0, 0, 0) == -1)
        return true;
    ptrace(PTRACE_DETACH, 0, 0, 0);
    return false;
#else
    return false;
#endif
}

void xrDebug::FormatLastError(char* buffer, const size_t& bufferSize)
{
#if defined(XR_PLATFORM_WINDOWS)
    const int lastErr = GetLastError();
    if (lastErr == ERROR_SUCCESS)
    {
        *buffer = 0;
        return;
    }
    void* msg = nullptr;
    FormatMessage(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM, nullptr, lastErr,
                  MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (pstr)&msg, 0, nullptr);
    // XXX nitrocaster: check buffer overflow
    xr_sprintf(buffer, bufferSize, "[error][%8d]: %s", lastErr, (char*)msg);
    LocalFree(msg);
#endif
}

LONG WINAPI xrDebug::UnhandledFilter(EXCEPTION_POINTERS* exPtrs)
{
#if defined(XR_PLATFORM_WINDOWS)
    ScopeLock lock(&failLock);

    string256 errMsg;
    FormatLastError(errMsg, sizeof(errMsg));
    if (!ErrorAfterDialog && !CommandLineHas("-no_call_stack_assert"))
    {
        CONTEXT save = *exPtrs->ContextRecord;
        xr_vector<xr_string> stackTrace = BuildStackTrace(exPtrs->ContextRecord, 1024);
        *exPtrs->ContextRecord = save;
        Msg("stack trace:\n");
#ifdef DEBUG
        if (!DebuggerIsPresent())
            os_clipboard::copy_to_clipboard("stack trace:\r\n\r\n");
#endif
        string4096 buffer;
        for (size_t i = 0; i < stackTrace.size(); i++)
        {
            Log(stackTrace[i].c_str());
            xr_sprintf(buffer, sizeof(buffer), "%s\r\n", stackTrace[i].c_str());
#ifdef DEBUG
            if (!DebuggerIsPresent())
                os_clipboard::update_clipboard(buffer);
#endif
        }
        if (*errMsg)
        {
            Msg("\n%s", errMsg);
            xr_strcat(errMsg, "\r\n");
#ifdef DEBUG
            if (!DebuggerIsPresent())
                os_clipboard::update_clipboard(buffer);
#endif
        }
    }
    FlushLog();

    if (windowHandler)
        windowHandler->OnErrorDialog(true);

    static constexpr pcstr fatalError = "Fatal error";

    AssertionResult msgRes = AssertionResult::abort;

    if (!ErrorAfterDialog && ShowErrorMessage)
    {
        static constexpr pcstr msg = "Fatal error occurred\n\n"
            "Press OK to abort program execution";
        msgRes = ShowMessage(fatalError, msg);
    }

    auto reportRes = frrvOk;
    if (xray::crash::Active())
        Msg("! crash: report -> %s (Crashpad)", xray::crash::DatabasePath()); // дамп снимет обработчик ниже (PrevFilter)
    else
    {
        BT_SetUserMessage(fatalError);
        BT_SaveSnapshotEx(exPtrs, nullptr);
        reportRes = ReportFault(exPtrs, 0);
    }
    FlushLog();
    if (msgRes != AssertionResult::abort ||
        reportRes == frrvLaunchDebugger)
    {
        constexpr cpcstr debugger = "Please, attach the debugger to the process"
            " if you want to debug this fatal error.";
        ShowMessage("xrDebug", debugger);
        if (DebuggerIsPresent())
            DEBUG_BREAK;
    }

    // PrevFilter - обработчик Crashpad (net755) или BugTrap
    if (PrevFilter)
    {
        if (windowHandler)
            windowHandler->OnFatalError();
        PrevFilter(exPtrs);
    }

    if (windowHandler)
        windowHandler->OnErrorDialog(false);

    return EXCEPTION_CONTINUE_SEARCH;
#else
    return 0;
#endif
}

#ifndef USE_BUG_TRAP
[[noreturn]]
void xr_terminate()
{
#if defined(XR_PLATFORM_WINDOWS)
    if (CommandLineHas("-silent_error_mode"))
        exit(-1);
#endif
    //ScopeLock lock(&failLock);

    string4096 assertionInfo;
    xrDebug::GatherInfo(assertionInfo,sizeof(assertionInfo), DEBUG_INFO, nullptr, "Unexpected application termination");
    xr_strcat(assertionInfo, "Press OK to abort execution\r\n");
    xrDebug::ShowMessage("Fatal Error", assertionInfo);
    exit(-1);
}
#endif // USE_BUG_TRAP

static void handler_base(const char* reason)
{
    bool ignoreAlways = false;
    xrDebug::Fail(ignoreAlways, DEBUG_INFO, nullptr, reason, nullptr, nullptr);
}

// net755: std::terminate при Crashpad - через Fail: окно ошибки, затем падение и дамп
[[noreturn]] static void xr_terminate_report()
{
    handler_base("unexpected application termination (std::terminate)");
    std::abort();
}

#if defined(XR_PLATFORM_WINDOWS)
static void invalid_parameter_handler(const wchar_t* expression, const wchar_t* function, const wchar_t* file,
                                      unsigned int line, uintptr_t reserved)
{
    // Re-entrancy latch. The reporter formats its message with xr_sprintf,
    // which in a non-MASTER_GOLD build is vsprintf_s - so an overlong report
    // lands right back here, calls Fail() again, formats again, and the stack
    // is gone in a few hundred frames. It is not hypothetical: it is exactly
    // what the trace below showed, a perfect feedback loop where the stack
    // being printed is the recursion that printing it caused.
    //
    // A rejected CRT call has already done nothing by the time we are called,
    // so returning is safe and is the whole contract of this handler.
    static thread_local bool reporting = false;
    if (reporting)
        return;

    struct latch_t
    {
        ~latch_t() { reporting = false; }
    } latch;
    reporting = true;

    bool ignoreAlways = false;
    string4096 mbExpression;
    string4096 mbFunction;
    string4096 mbFile;
    size_t convertedChars = 0;
    if (expression)
        wcstombs_s(&convertedChars, mbExpression, sizeof(mbExpression), expression, (wcslen(expression) + 1) * 2);
    else
        xr_strcpy(mbExpression, "");
    if (function)
        wcstombs_s(&convertedChars, mbFunction, sizeof(mbFunction), function, (wcslen(function) + 1) * 2);
    else
        xr_strcpy(mbFunction, __FUNCTION__);
    if (file)
        wcstombs_s(&convertedChars, mbFile, sizeof(mbFile), file, (wcslen(file) + 1) * 2);
    else
    {
        line = __LINE__;
        xr_strcpy(mbFile, __FILE__);
    }
    // The release CRT hands this handler nothing: expression, function and file
    // are only filled in by the debug CRT, which is why the dialog shows three
    // empty fields and names xrDebug.cpp itself. The stack comes from
    // GatherInfo() below - it is what actually names the offending call, and
    // every xr_strcpy/xr_strcat/xr_sprintf in a non-MASTER_GOLD build is
    // strcpy_s/strcat_s/vsprintf_s, any of which lands here on overflow.
    xrDebug::Fail(ignoreAlways, {mbFile, int(line), mbFunction}, mbExpression, "invalid parameter");
}
#endif

void xrDebug::OnThreadSpawn()
{
#ifndef __SANITIZE_ADDRESS__
    std::signal(SIGINT,  nullptr);
    std::signal(SIGILL,  +[](int signal) { handler_base("illegal instruction"); });
    std::signal(SIGFPE,  +[](int signal) { handler_base("floating point error"); });
#   ifdef DEBUG
    std::signal(SIGSEGV, +[](int signal) { handler_base("segmentation fault"); });
#   endif
    std::signal(SIGABRT, +[](int signal) { handler_base("application is aborting"); });
    std::signal(SIGTERM, +[](int signal) { handler_base("termination with exit code 3"); });

#   if defined(XR_PLATFORM_WINDOWS)
    std::signal(SIGABRT_COMPAT, +[](int signal) { handler_base("application is aborting"); });
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_invalid_parameter_handler(&invalid_parameter_handler);
    _set_new_mode(1);
    _set_new_handler(&out_of_memory_handler);
    _set_purecall_handler(+[] { handler_base("pure virtual function call"); });
#   endif

#   ifdef USE_BUG_TRAP
    if (xray::crash::Active())
        std::set_terminate(xr_terminate_report);
    else
        BT_SetTerminate();
#   else
    std::set_terminate(xray::crash::Active() ? xr_terminate_report : xr_terminate);
#   endif
#endif
}

void xrDebug::OnThreadExit()
{
#ifndef __SANITIZE_ADDRESS__
    std::signal(SIGINT,  nullptr);
    std::signal(SIGILL,  nullptr);
    std::signal(SIGFPE,  nullptr);
    std::signal(SIGSEGV, nullptr);
    std::signal(SIGABRT, nullptr);
    std::signal(SIGTERM, nullptr);
    std::set_terminate(nullptr);

#   if defined(XR_PLATFORM_WINDOWS)
    std::signal(SIGABRT_COMPAT, nullptr);
    _set_abort_behavior(0, 0);
    _set_invalid_parameter_handler(nullptr);
    _set_new_mode(1);
    _set_new_handler(nullptr);
    _set_purecall_handler(nullptr);
#   endif
#endif
}

void xrDebug::Initialize(pcstr commandLine, bool installProcessWideHandlers /*= true*/)
{
    ZoneScoped;
    *BugReportFile = 0;
    if (commandLine)
        xr_strcpy(s_commandLine, commandLine);
    OnThreadSpawn();
    SDL_SetAssertionHandler(SDLAssertionHandler, nullptr);
#ifdef MASTER_GOLD
    ShowErrorMessage = commandLine ? !!strstr(commandLine, "-show_error_window") : false;
#endif

    s_installedProcessWideHandlers = installProcessWideHandlers;
    if (!installProcessWideHandlers)
        return; // hosted: the outer runtime keeps its own crash handling

    SetupExceptionHandler();
    OnThreadSpawn(); // net755: std::terminate - уже с учётом Crashpad
    // exception handler to all "unhandled" exceptions
#if defined(XR_PLATFORM_WINDOWS)
    PrevFilter = SetUnhandledExceptionFilter(UnhandledFilter);
#endif
}

void xrDebug::Finalize()
{
    OnThreadExit();
    if (s_installedProcessWideHandlers)
        xray::crash::Shutdown(); // net755
    SDL_SetAssertionHandler(nullptr, nullptr);
#if defined(XR_PLATFORM_WINDOWS)
    // Only undo what we installed - in hosted mode the filter belongs to the host.
    if (s_installedProcessWideHandlers)
        SetUnhandledExceptionFilter(nullptr);
#endif
#ifdef MASTER_GOLD
    ShowErrorMessage = false;
#endif
}
