#include "stdafx.h"
#include "Text_Console.h"

#if defined(XR_PLATFORM_WINDOWS)
LRESULT CALLBACK TextConsole_WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg)
    {
    case WM_PAINT:
    {
        // net146: раньше здесь звался OnPaint(), а он делает BeginPaint/EndPaint
        // для ОКНА ЛОГА (m_hLogWnd), не для этого окна. Область обновления
        // родительского окна никогда не подтверждалась, и Windows присылала
        // WM_PAINT на каждой прокачке сообщений - то есть каждый кадр, а
        // OnPaint каждый раз рисовал GDI-текстом весь лог (~28 мс). Ровно
        // столько безголовый сервер терял вне ProcessFrame (frame census:
        // outside=623/30 при 22 кадрах в секунду), и ограничитель net144 на
        // InvalidateRect ему не помогал - область и так оставалась грязной.
        CTextConsole* pTextConsole = (CTextConsole*)Console;
        pTextConsole->OnConsolePaint(hWnd);
        return 0;
    }
    break;
    case WM_ERASEBKGND:
    {
        int x = 0;
        x = x;
        // CTextConsole* pTextConsole = (CTextConsole*)Console;
        // pTextConsole->OnPaint();
        // return 1;
    }
    break;
    case WM_NCPAINT:
    {
        // CTextConsole* pTextConsole = (CTextConsole*)Console;
        // pTextConsole->OnPaint();
        int x = 0;
        x = x;
        // return 0;
    }
    break;
    default: break;
    }
    return DefWindowProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK TextConsole_LogWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg)
    {
    case WM_ERASEBKGND:
        return (LRESULT)1; // Say we handled it.

    case WM_PAINT:
    {
        CTextConsole* pTextConsole = (CTextConsole*)Console;
        pTextConsole->OnPaint();
        return (LRESULT)0; // Say we handled it.
    }
    break;
    default: break;
    }
    return DefWindowProc(hWnd, uMsg, wParam, lParam);
}
#endif
