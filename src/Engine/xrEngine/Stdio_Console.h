#pragma once
// net1172 (F5.1): консоль движка для консольного приложения (xrServer, -console_stdio): лог - в stdout,
// команды - строками из stdin, Ctrl+C - quit. В отличие от CTextConsole (окно Win32) не требует ни окна, ни GDI.
#include "XR_IOConsole.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <deque>
#include <string>

class ENGINE_API CStdioConsole : public CConsole
{
    typedef CConsole inherited;

    std::thread m_reader;
    std::mutex m_lock;
    std::deque<std::string> m_pending;
    std::atomic<bool> m_stop{false};
    LogCallback m_prev_log;

    static void LogToStdout(void* ctx, const char* s);
    void ReaderThread();

public:
    CStdioConsole() = default;
    void Initialize() override;
    void Destroy() override;
    void OnFrame() override;

    static std::atomic<bool> s_interrupted; // Ctrl+C / SIGINT - поставить снаружи, консоль выполнит quit
};
