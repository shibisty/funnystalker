#include "stdafx.h"
#include "Stdio_Console.h"
#include <cstdio>
#include <iostream>
#include <cstdlib>
#include <SDL.h>
#if defined(XR_PLATFORM_WINDOWS)
#include <windows.h>
#endif

std::atomic<bool> CStdioConsole::s_interrupted{false};

void CStdioConsole::LogToStdout(void* ctx, const char* s)
{
    auto* self = static_cast<CStdioConsole*>(ctx);
    std::fputs(s, stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    if (self->m_prev_log)
        self->m_prev_log(s);
}

void CStdioConsole::ReaderThread()
{
    std::string line;
    while (!m_stop.load(std::memory_order_acquire) && std::getline(std::cin, line))
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
            line.pop_back();
        if (line.empty())
            continue;
        std::lock_guard<std::mutex> g(m_lock);
        m_pending.push_back(line);
    }
    // stdin закрыт (EOF) - сервер под оркестратором: завершаемся, как по Ctrl+C
    if (!m_stop.load(std::memory_order_acquire))
        s_interrupted = true;
}

#if defined(XR_PLATFORM_WINDOWS)
static BOOL WINAPI StdioCtrlHandler(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT)
    {
        // Первый раз - штатный quit через консоль (кадр выполнит disconnect и quit); второй - SDL_QUIT напрямую
        // (цикл Run() выйдет на следующем кадре); третий - выход процесса без разбора.
        static std::atomic<int> s_presses{0};
        const int n = ++s_presses;
        const char* msg = n == 1 ? "xrServer: Ctrl+C - quit\n" : n == 2 ? "xrServer: Ctrl+C again - SDL_QUIT\n" : "xrServer: Ctrl+C x3 - exit now\n";
        std::fputs(msg, stderr);
        std::fflush(stderr);
        if (n == 1)
            CStdioConsole::s_interrupted = true;
        else if (n == 2)
        {
            SDL_Event quit = { SDL_QUIT };
            SDL_PushEvent(&quit);
        }
        else
            std::_Exit(3);
        return TRUE;
    }
    return FALSE;
}
#endif

void CStdioConsole::Initialize()
{
    inherited::Initialize();
    m_prev_log = SetLogCB(LogCallback(&CStdioConsole::LogToStdout, this));
#if defined(XR_PLATFORM_WINDOWS)
    SetConsoleCtrlHandler(StdioCtrlHandler, TRUE);
#endif
    m_reader = std::thread(&CStdioConsole::ReaderThread, this);
    // CConsole встаёт в seqFrame только в Show() (экранная консоль); нам кадр нужен всегда - очередь stdin и Ctrl+C
    Device.seqFrame.Add(this);
    Msg("* Stdio console: log -> stdout, commands <- stdin, Ctrl+C -> quit");
}

void CStdioConsole::Destroy()
{
    m_stop = true;
    Device.seqFrame.Remove(this);
    SetLogCB(m_prev_log);
    // std::getline на stdin не прервать переносимо - поток отпускается, процесс всё равно завершается
    if (m_reader.joinable())
        m_reader.detach();
    inherited::Destroy();
}

void CStdioConsole::OnFrame()
{
    // Базовый OnFrame - подсказки и ввод экранной консоли; экрана нет, поэтому только очередь stdin
    if (s_interrupted.exchange(false))
    {
        Msg("* Stdio console: interrupted - quit");
        ExecuteCommand("quit", false);
        return;
    }
    std::deque<std::string> batch;
    {
        std::lock_guard<std::mutex> g(m_lock);
        batch.swap(m_pending);
    }
    for (const std::string& cmd : batch)
        ExecuteCommand(cmd.c_str());
}
