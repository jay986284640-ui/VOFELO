#include <vofelo/controls/appearance.hpp>
#include <commctrl.h>
#include <algorithm>
#include <dwmapi.h>
#include <uxtheme.h>

namespace vofelo::controls
{
SystemTheme ReadSystemTheme()
{
    HIGHCONTRAST contrast{sizeof(contrast)};
    SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    DWORD light = 1, size = sizeof(light);
    RegGetValue(HKEY_CURRENT_USER, LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)",
                L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return {(contrast.dwFlags & HCF_HIGHCONTRASTON) != 0, light == 0};
}
Appearance ResolveTheme(std::wstring_view requested, SystemTheme system)
{
    if (system.highContrast)
        return {true, false, GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOW),
                GetSysColor(COLOR_WINDOWTEXT)};
    if (requested == L"Dark" || (requested == L"System" && system.dark))
        return {false, true, RGB(28, 28, 30), RGB(50, 50, 54), RGB(244, 244, 245)};
    return {false, false, RGB(243, 244, 246), RGB(250, 250, 250), RGB(24, 24, 27)};
}
void DrawCombo(HWND h, HDC dc, const Appearance& palette, bool rtl)
{
    int saved = SaveDC(dc);
    auto px = [h](int v) { return MulDiv(v, GetDpiForWindow(h), 96); };
    RECT r{};
    GetClientRect(h, &r);
    auto focus = GetFocus();
    bool focused = focus == h || IsChild(h, focus);
    bool list = (GetWindowLongPtr(h, GWL_STYLE) & 3) == CBS_DROPDOWNLIST;
    if (!list)
    {
        COMBOBOXINFO info{sizeof(info)};
        if (GetComboBoxInfo(h, &info) && info.hwndItem)
        {
            RECT edit{};
            GetWindowRect(info.hwndItem, &edit);
            MapWindowPoints(nullptr, h, reinterpret_cast<POINT*>(&edit), 2);
            ExcludeClipRect(dc, edit.left, edit.top, edit.right, edit.bottom);
        }
    }
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, palette.background);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SelectObject(dc, GetStockObject(DC_PEN));
    auto border = palette.dark ? RGB(70, 70, 75) : RGB(211, 214, 220);
    auto muted = palette.dark ? RGB(177, 177, 186) : RGB(96, 96, 104);
    SetDCBrushColor(dc, palette.field);
    SetDCPenColor(dc, focused ? palette.ink : border);
    RoundRect(dc, 0, 0, r.right, r.bottom, px(12), px(12));
    if (list)
    {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, IsWindowEnabled(h) ? palette.ink : muted);
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(h, WM_GETFONT, 0, 0)));
        wchar_t label[512]{};
        GetWindowText(h, label, 512);
        RECT content{px(9), 0, r.right - px(22), r.bottom};
        DrawText(dc, label, -1, &content,
                 DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS |
                     (rtl ? DT_RTLREADING | DT_RIGHT : 0));
    }
    SetDCPenColor(dc, muted);
    int x = r.right - px(list ? 13 : 10), y = r.bottom / 2;
    MoveToEx(dc, x - px(4), y - px(2), nullptr);
    LineTo(dc, x, y + px(2));
    LineTo(dc, x + px(4), y - px(2));
    RestoreDC(dc, saved);
}
namespace
{
thread_local bool dialogRtl = false;
thread_local std::wstring_view mode = L"System";
thread_local Appearance colors = ResolveTheme(mode);
LRESULT CALLBACK Combo(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, Combo, id);
    if (colors.highContrast || (msg != WM_PAINT && msg != WM_PRINTCLIENT))
        return DefSubclassProc(h, msg, w, l);
    PAINTSTRUCT paint{};
    auto dc = msg == WM_PAINT ? BeginPaint(h, &paint) : reinterpret_cast<HDC>(w);
    DrawCombo(h, dc, colors, (GetWindowLongPtr(GetParent(h), GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0);
    if (msg == WM_PAINT)
        EndPaint(h, &paint);
    return 0;
}
bool DrawAction(const NMCUSTOMDRAW& draw)
{
    if (draw.dwDrawStage != CDDS_PREPAINT)
        return false;
    HWND button = draw.hdr.hwndFrom;
    wchar_t name[16]{};
    GetClassName(button, name, 16);
    auto style = GetWindowLongPtr(button, GWL_STYLE);
    if (_wcsicmp(name, L"Button") || (style & BS_TYPEMASK) > BS_DEFPUSHBUTTON ||
        (style & (BS_BITMAP | BS_ICON)))
        return false;
    auto dc = draw.hdc;
    int saved = SaveDC(dc);
    auto r = draw.rc;
    auto px = [button](int v) { return MulDiv(v, GetDpiForWindow(button), 96); };
    bool enabled = IsWindowEnabled(button) != FALSE;
    bool primary = enabled && (style & BS_TYPEMASK) == BS_DEFPUSHBUTTON;
    bool down = (draw.uItemState & CDIS_SELECTED) != 0;
    bool hot = enabled && (down || (draw.uItemState & CDIS_HOT));
    auto face = colors.field, ink = colors.ink;
    auto edge = colors.dark ? RGB(70, 70, 75) : RGB(213, 216, 221);
    if (primary)
    {
        face = colors.dark ? (hot ? RGB(98, 217, 236) : RGB(67, 200, 223))
                           : (hot ? RGB(0, 104, 120) : RGB(0, 117, 136));
        edge = face;
        ink = colors.dark ? RGB(16, 34, 38) : RGB(255, 255, 255);
    }
    else if (hot)
        face = colors.dark ? RGB(65, 65, 71) : RGB(233, 237, 242);
    if (!enabled)
        ink = colors.dark ? RGB(170, 170, 178) : RGB(102, 102, 110);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, colors.background);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc, face);
    SetDCPenColor(dc, edge);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, px(12), px(12));
    if (draw.uItemState & CDIS_FOCUS)
    {
        RECT focus = r;
        InflateRect(&focus, -px(3), -px(3));
        DrawFocusRect(dc, &focus);
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink);
    SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(button, WM_GETFONT, 0, 0)));
    wchar_t label[512]{};
    GetWindowText(button, label, 512);
    UINT flags = DT_NOPREFIX | DT_CENTER | ((style & BS_MULTILINE) ? DT_WORDBREAK : DT_SINGLELINE);
    if (GetWindowLongPtr(button, GWL_EXSTYLE) & WS_EX_RTLREADING)
        flags |= DT_RTLREADING;
    InflateRect(&r, -px(5), 0);
    RECT text = r;
    int height = DrawText(dc, label, -1, &text, flags | DT_CALCRECT);
    r.top += std::max(0L, (r.bottom - r.top - height) / 2) + (down ? 1 : 0);
    DrawText(dc, label, -1, &r, flags | DT_END_ELLIPSIS);
    RestoreDC(dc, saved);
    return true;
}
LRESULT CALLBACK FormControls(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, FormControls, id);
    if (msg == WM_NOTIFY && l && !colors.highContrast && reinterpret_cast<NMHDR*>(l)->code == NM_CUSTOMDRAW &&
        DrawAction(*reinterpret_cast<NMCUSTOMDRAW*>(l)))
        return CDRF_SKIPDEFAULT;
    return DefSubclassProc(h, msg, w, l);
}
void Apply(HWND h)
{
    BOOL dark = colors.dark;
    if (!(GetWindowLongPtr(h, GWL_STYLE) & WS_CHILD))
        DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        SetWindowTheme(child, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
HBRUSH Brush(HDC dc, COLORREF color)
{
    SetBkColor(dc, color);
    SetDCBrushColor(dc, color);
    return static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
}
LRESULT CALLBACK Surface(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR customLabel)
{
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, Surface, id);
    if (msg == WM_SETTINGCHANGE || msg == WM_SYSCOLORCHANGE)
    {
        colors = ResolveTheme(mode);
        Apply(h);
    }
    if (!colors.highContrast)
    {
        auto dc = reinterpret_cast<HDC>(w);
        switch (msg)
        {
        case WM_ERASEBKGND: {
            RECT r{};
            GetClientRect(h, &r);
            FillRect(dc, &r, Brush(dc, colors.background));
            return TRUE;
        }
        case WM_CTLCOLORDLG:
            return reinterpret_cast<LRESULT>(Brush(dc, colors.background));
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            auto child = reinterpret_cast<HWND>(l);
            if (customLabel && GetDlgCtrlID(child) == int(customLabel))
                break;
            wchar_t name[16]{};
            GetClassName(child, name, 16);
            bool field = msg != WM_CTLCOLORSTATIC || !_wcsicmp(name, L"Edit");
            SetTextColor(dc, IsWindowEnabled(child) ? colors.ink
                             : colors.dark          ? RGB(170, 170, 178)
                                                    : RGB(102, 102, 110));
            return reinterpret_cast<LRESULT>(Brush(dc, field ? colors.field : colors.background));
        }
        }
    }
    return DefSubclassProc(h, msg, w, l);
}
BOOL CALLBACK Refresh(HWND h, LPARAM)
{
    DWORD_PTR data{};
    if (GetWindowSubclass(h, Surface, 1, &data))
        Apply(h);
    return TRUE;
}
} // namespace
Appearance CurrentAppearance()
{
    return colors;
}
void SetTheme(std::wstring_view requested, SystemTheme system)
{
    mode = requested == L"Dark" ? L"Dark" : requested == L"Light" ? L"Light" : L"System";
    colors = ResolveTheme(mode, system);
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND h, LPARAM) -> BOOL {
            Refresh(h, 0);
            EnumChildWindows(h, Refresh, 0);
            return TRUE;
        },
        0);
}
void SetDialogRtl(bool rtl)
{
    dialogRtl = rtl;
}
void ThemeDialog(HWND h, int customLabel)
{
    if (dialogRtl && !(GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))
    {
        auto style = GetWindowLongPtr(h, GWL_EXSTYLE);
        SetWindowLongPtr(h, GWL_EXSTYLE, style | WS_EX_LAYOUTRTL | WS_EX_NOINHERITLAYOUT);
        SetWindowPos(h, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE);
        // The dialog manager has already placed resource controls in physical coordinates.
        // Reapply each original offset in the new logical coordinate system.
        RECT client{};
        GetClientRect(h, &client);
        for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        {
            RECT r{};
            GetWindowRect(child, &r);
            MapWindowPoints(nullptr, h, reinterpret_cast<POINT*>(&r), 2);
            SetWindowPos(child, nullptr, client.right - r.right, r.top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            wchar_t name[16]{};
            GetClassName(child, name, 16);
            if (!_wcsicmp(name, L"Static") || !_wcsicmp(name, L"Button"))
                SetWindowLongPtr(child, GWL_EXSTYLE, GetWindowLongPtr(child, GWL_EXSTYLE) | WS_EX_RTLREADING);
            if (!_wcsicmp(name, L"Static") && (GetWindowLongPtr(child, GWL_STYLE) & SS_TYPEMASK) == SS_LEFT)
                SetWindowLongPtr(child, GWL_STYLE, GetWindowLongPtr(child, GWL_STYLE) | SS_RIGHT);
            if (!_wcsicmp(name, L"Button") &&
                (GetWindowLongPtr(child, GWL_STYLE) & BS_TYPEMASK) == BS_AUTOCHECKBOX)
                SetWindowLongPtr(child, GWL_STYLE,
                                 GetWindowLongPtr(child, GWL_STYLE) | BS_RIGHTBUTTON | BS_RIGHT);
        }
    }
    SetWindowSubclass(h, FormControls, 1, 0);
    ThemeWindow(h, customLabel);
}
void ThemeWindow(HWND h, int customLabel)
{
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        wchar_t name[16]{};
        GetClassName(child, name, 16);
        if (!_wcsicmp(name, L"ComboBox"))
            SetWindowSubclass(child, Combo, 1, 0);
    }
    if (SetWindowSubclass(h, Surface, 1, static_cast<DWORD_PTR>(customLabel)))
        Apply(h);
}
} // namespace vofelo::controls
