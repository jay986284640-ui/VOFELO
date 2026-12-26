#pragma once
#include <windows.h>
#include <cstdio>
#include <stdexcept>

// Exercise the DPI-change positioning path on equal-DPI screens, without changing OS settings.
// The suggested rectangle starts on the neighbouring display but belongs to the toolbar's monitor.
inline void CheckSuggestedBounds(HWND bar)
{
    RECT original{};
    MONITORINFO screen{sizeof(screen)};
    auto monitor = MonitorFromWindow(bar, MONITOR_DEFAULTTONULL);
    if (!GetWindowRect(bar, &original) || !GetMonitorInfo(monitor, &screen))
        throw std::runtime_error("toolbar monitor");
    for (bool left : {true, false})
    {
        auto bounds = screen.rcMonitor;
        auto x = left ? bounds.left - 1 : (bounds.left + bounds.right) / 2;
        auto y = left ? (bounds.top + bounds.bottom) / 2 : bounds.top - 1;
        auto neighbour = MonitorFromPoint({x, y}, MONITOR_DEFAULTTONULL);
        if (!neighbour || neighbour == monitor)
            continue;
        RECT suggested{x, y, x + original.right - original.left, y + original.bottom - original.top};
        if (MonitorFromRect(&suggested, MONITOR_DEFAULTTONULL) != monitor)
            continue;
        auto dpi = GetDpiForWindow(bar);
        SendMessage(bar, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&suggested));
        RECT actual{}, inside{};
        if (!GetWindowRect(bar, &actual) || !IntersectRect(&inside, &screen.rcWork, &actual) ||
            !EqualRect(&inside, &actual))
            throw std::runtime_error("toolbar followed the corner onto the wrong monitor");
        if (!SetWindowPos(bar, nullptr, original.left, original.top, 0, 0,
                          SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE))
            throw std::runtime_error("restore test window");
        std::puts("PASS toolbar DPI message with a suggested rectangle across the display seam");
        return;
    }
    std::puts("SKIP no adjacent left or upper display for the suggested rectangle");
}
