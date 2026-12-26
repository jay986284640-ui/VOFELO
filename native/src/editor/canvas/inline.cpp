#include <vofelo/editor/window.hpp>
#include <vofelo/controls/toolbar.hpp>
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
namespace vofelo::editor
{
LRESULT CALLBACK Editor::Toolbar(HWND bar, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
{
    auto owner = GetWindow(bar, GW_OWNER);
    switch (msg)
    {
    case WM_DPICHANGED: {
        auto self = reinterpret_cast<Editor*>(data);
        auto target = reinterpret_cast<RECT*>(l);
        MONITORINFO monitor{sizeof(monitor)};
        if (GetMonitorInfo(MonitorFromRect(target, MONITOR_DEFAULTTONEAREST), &monitor))
        {
            self->Dismiss();
            auto work = monitor.rcWork;
            auto [width, height] = self->LayoutButtons({work.right - work.left, work.bottom - work.top});
            auto x = std::clamp(target->left, work.left, work.right - width);
            auto y = std::clamp(target->top, work.top, std::max(work.top, work.bottom - height));
            SetWindowPos(bar, nullptr, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
        }
        return 0;
    }
    case WM_PAINT:
    case WM_PRINTCLIENT: {
        PAINTSTRUCT paint{};
        auto dc = msg == WM_PAINT ? BeginPaint(bar, &paint) : reinterpret_cast<HDC>(w);
        RECT client{};
        GetClientRect(bar, &client);
        controls::DrawGrip(dc, client, MulDiv(24, GetDpiForWindow(bar), 96));
        if (msg == WM_PAINT)
            EndPaint(bar, &paint);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCAPTION)
        {
            SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
            return TRUE;
        }
        break;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_COMMAND:
        // A push button may take focus on mouse-down even in a no-activate toolbar.
        // Keep keyboard input on the canvas before opening an owned properties window.
        SetActiveWindow(owner);
        SetFocus(GetDlgItem(owner, 500));
        return SendMessage(owner, msg, w, l);
    case WM_CLOSE:
        return SendMessage(owner, WM_CLOSE, 0, 0);
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(bar, &point);
        return ChildWindowFromPointEx(bar, point, CWP_SKIPINVISIBLE) == bar ? HTCAPTION : HTCLIENT;
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(bar, Toolbar, id);
        break;
    }
    return DefSubclassProc(bar, msg, w, l);
}
bool Editor::CreateBar()
{
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfo(MonitorFromRect(&anchor_, MONITOR_DEFAULTTONEAREST), &monitor))
        return false;
    auto work = monitor.rcWork;
    bar_ = CreateWindowEx(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"STATIC", L"",
                          WS_POPUP | WS_CLIPCHILDREN | SS_NOTIFY, work.left, work.top, 1, 1, window_, nullptr,
                          GetModuleHandle(nullptr), nullptr);
    if (!bar_ || !SetWindowSubclass(bar_, Toolbar, 1, reinterpret_cast<DWORD_PTR>(this)))
        return false;
    auto dpi = GetDpiForWindow(bar_);
    auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
    int gap = px(5);
    if (!CreateButtons(bar_))
        return false;
    auto [width, height] = LayoutButtons({work.right - work.left, work.bottom - work.top});
    int x = std::clamp<LONG>(anchor_.right - width, work.left, work.right - width);
    int y = anchor_.bottom + gap;
    if (y + height > work.bottom)
        y = anchor_.top - height - gap;
    if (y < work.top)
        y = work.bottom - height - gap;
    y = std::clamp<LONG>(y, work.top, std::max(work.top, work.bottom - height));
    if (!SetWindowPos(bar_, nullptr, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER))
        return false;
    return true;
}
} // namespace vofelo::editor
