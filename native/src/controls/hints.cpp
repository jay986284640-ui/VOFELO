#include <vofelo/controls/hints.hpp>
#include <commctrl.h>
#include <cstddef>
#include <cwchar>
namespace vofelo::controls
{
namespace
{
LRESULT CALLBACK Owner(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
{
    auto tips = reinterpret_cast<HWND>(data);
    if (msg == WM_NOTIFY && l)
    {
        auto header = reinterpret_cast<NMHDR*>(l);
        if (header->hwndFrom == tips && header->code == TTN_GETDISPINFOW)
        {
            auto info = reinterpret_cast<NMTTDISPINFOW*>(l);
            auto child = reinterpret_cast<HWND>(header->idFrom);
            if (IsWindowVisible(child) && GetParent(child) == hwnd && !IsIconic(hwnd))
            {
                auto length = GetWindowText(child, info->szText, ARRAYSIZE(info->szText));
                auto keys = reinterpret_cast<const wchar_t*>(info->lParam);
                if (length && keys && length + std::wcslen(keys) + 3 < ARRAYSIZE(info->szText))
                    swprintf_s(info->szText + length, ARRAYSIZE(info->szText) - length, L" (%s)", keys);
            }
            info->lpszText = info->szText;
            return 0;
        }
    }
    if (msg == WM_SHOWWINDOW || msg == WM_SIZE || msg == WM_DESTROY)
    {
        bool hide = msg == WM_DESTROY || (msg == WM_SIZE ? w == SIZE_MINIMIZED : !w);
        if (hide)
            SendMessage(tips, TTM_POP, 0, 0);
        SendMessage(tips, TTM_ACTIVATE, !hide, 0);
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, Owner, id);
    return DefSubclassProc(hwnd, msg, w, l);
}
LRESULT CALLBACK Target(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
{
    if (msg == WM_NCDESTROY || (msg == WM_SHOWWINDOW && !w) || (msg == WM_ENABLE && !w))
    {
        auto tips = reinterpret_cast<HWND>(data);
        if (IsWindow(tips))
            SendMessage(tips, TTM_POP, 0, 0);
        if (msg == WM_NCDESTROY)
            RemoveWindowSubclass(hwnd, Target, id);
    }
    return DefSubclassProc(hwnd, msg, w, l);
}
} // namespace
HWND ButtonHints(HWND owner, bool excludeFromCapture, std::initializer_list<KeyHint> shortcuts)
{
    auto tips = CreateWindowEx(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASS, nullptr,
                               WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX | TTS_NOFADE | TTS_NOANIMATE, 0, 0, 0,
                               0, owner, nullptr, GetModuleHandle(nullptr), nullptr);
    if (!tips)
        return nullptr;
    if ((excludeFromCapture && !SetWindowDisplayAffinity(tips, WDA_EXCLUDEFROMCAPTURE)) ||
        !SetWindowSubclass(owner, Owner, 1, reinterpret_cast<DWORD_PTR>(tips)))
    {
        DestroyWindow(tips);
        return nullptr;
    }
    SendMessage(tips, CCM_SETUNICODEFORMAT, TRUE, 0);
    SendMessage(tips, TTM_SETDELAYTIME, TTDT_INITIAL, 400);
    for (auto child = GetWindow(owner, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        wchar_t cls[32]{};
        GetClassName(child, cls, 32);
        if (_wcsicmp(cls, L"Button"))
            continue;
        TOOLINFO tool{offsetof(TOOLINFO, lpReserved)};
        tool.hwnd = owner;
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.uId = reinterpret_cast<UINT_PTR>(child);
        tool.lpszText = LPSTR_TEXTCALLBACK;
        for (const auto& hint : shortcuts)
            if (hint.id == GetDlgCtrlID(child))
                tool.lParam = reinterpret_cast<LPARAM>(hint.keys);
        if (SendMessage(tips, TTM_ADDTOOL, 0, reinterpret_cast<LPARAM>(&tool)))
            SetWindowSubclass(child, Target, 1, reinterpret_cast<DWORD_PTR>(tips));
    }
    return tips;
}
} // namespace vofelo::controls
