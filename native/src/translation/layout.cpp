#include <vofelo/controls/appearance.hpp>
#include <vofelo/translation/window.hpp>
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>

namespace vofelo::translation
{
namespace
{
COLORREF Card(const controls::Appearance& theme)
{
    return theme.highContrast ? GetSysColor(COLOR_WINDOW) : theme.dark ? RGB(39, 39, 42) : RGB(255, 255, 255);
}
// Editable language boxes preserve the native caret and IME while focused.
// On blur, show the whole label from the start, even after a theme change.
LRESULT CALLBACK LanguageEdit(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, LanguageEdit, id);
    if ((msg == WM_PAINT || msg == WM_PRINTCLIENT) && GetFocus() != h &&
        !controls::CurrentAppearance().highContrast)
    {
        auto colors = controls::CurrentAppearance();
        PAINTSTRUCT ps{};
        auto dc = msg == WM_PAINT ? BeginPaint(h, &ps) : reinterpret_cast<HDC>(w);
        auto saved = SaveDC(dc);
        RECT box{};
        GetClientRect(h, &box);
        SetDCBrushColor(dc, colors.field);
        FillRect(dc, &box, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(h, WM_GETFONT, 0, 0)));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, colors.ink);
        wchar_t title[256]{};
        GetWindowText(h, title, 256);
        UINT flags = DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS | DT_VCENTER;
        if (GetWindowLongPtr(GetParent(GetParent(h)), GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
            flags |= DT_RIGHT | DT_RTLREADING;
        DrawText(dc, title, -1, &box, flags);
        RestoreDC(dc, saved);
        if (msg == WM_PAINT)
            EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_KILLFOCUS || msg == WM_SETFOCUS)
        InvalidateRect(h, nullptr, TRUE);
    return DefSubclassProc(h, msg, w, l);
}
} // namespace
void Window::UpdateScroll(HWND edit)
{
    RECT client{};
    GetClientRect(edit, &client);
    auto dc = GetDC(edit);
    if (!dc)
        return;
    auto old = SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(edit, WM_GETFONT, 0, 0)));
    TEXTMETRIC font{};
    GetTextMetrics(dc, &font);
    SelectObject(dc, old);
    ReleaseDC(edit, dc);
    bool overflow = SendMessage(edit, EM_GETLINECOUNT, 0, 0) * font.tmHeight > client.bottom - 4;
    if (overflow != bool(GetWindowLongPtr(edit, GWL_STYLE) & WS_VSCROLL))
        ShowScrollBar(edit, SB_VERT, overflow);
}
void Window::Resize()
{
    if (!configured_ || !window_)
        return;
    RECT client{};
    GetClientRect(window_, &client);
    if (IsRectEmpty(&client))
        return;
    auto px = [dpi = GetDpiForWindow(window_)](int dip) { return MulDiv(dip, dpi, 96); };
    int width = client.right, height = client.bottom;
    auto place = [&](int id, int x, int y, int w, int h) {
        MoveWindow(GetDlgItem(window_, id), x, y, std::max(1, w), std::max(1, h), TRUE);
    };
    auto combo = [&](int id, int x, int y, int w) {
        auto h = GetDlgItem(window_, id);
        SendMessage(h, CB_SETITEMHEIGHT, WPARAM(-1), px(24));
        RECT bounds{};
        GetWindowRect(h, &bounds);
        place(id, x, y - (bounds.bottom - bounds.top) / 2, w, px(240));
        SendMessage(h, CB_SETDROPPEDWIDTH, std::max(w, px(210)), 0);
        if (id == 501 || id == 503)
        {
            COMBOBOXINFO info{sizeof(info)};
            if (GetComboBoxInfo(h, &info) && info.hwndItem)
                SetWindowSubclass(info.hwndItem, LanguageEdit, 1, 0);
        }
    };
    const int gap = px(8), slot = px(38), top = px(46);
    const int half = width / 2;
    place(504, px(5), px(2), slot, slot);
    place(505, px(5) + slot, px(2), slot, slot);
    place(IDCANCEL, width - px(5) - slot, px(2), slot, slot);
    if (image_)
    {
        int end = height - px(41);
        int actions = end - gap - slot;
        sourceCard_ = {gap, top, half - gap / 2, end};
        languageCard_ = {half + gap / 2, top, width - gap, end};
        int left = sourceCard_.left + gap, right = sourceCard_.right - gap;
        place(507, left, top + gap, right - left, actions - top - 2 * gap);
        int split = (right - left - slot - gap * 2) / 2;
        combo(501, left, actions + slot / 2, split);
        combo(519, left + split + gap, actions + slot / 2, right - slot - left - split - 2 * gap);
        place(508, right - slot, actions, slot, slot);
        left = languageCard_.left + gap;
        right = languageCard_.right - gap;
        bool hasServices = !services_.empty();
        ShowWindow(GetDlgItem(window_, 512), hasServices ? SW_SHOWNA : SW_HIDE);
        if (hasServices)
            combo(512, left, top + gap + px(15), right - left);
        int result = top + (hasServices ? px(45) : gap);
        place(513, left, result, right - left, actions - result - px(4));
        int x = right - 5 * slot;
        for (int id : {515, 516, 511, 514, 517})
        {
            place(id, x, actions, slot, slot);
            x += slot;
        }
        place(518, gap, end + px(2), width - gap * 2, height - end - px(4));
    }
    else
    {
        int end = top + px(152);
        int actions = end - px(10) - slot;
        sourceCard_ = {gap, top, width - gap, end};
        languageCard_ = {gap, end + gap, width - gap, end + gap + px(62)};
        place(506, px(20), top + px(11), width - px(40), actions - top - px(16));
        int x = px(20);
        for (int id : {509, 508, 510})
        {
            place(id, x, actions, slot, slot);
            x += slot + px(5);
        }
        place(511, width - px(20) - slot, actions, slot, slot);
        int mid = (languageCard_.top + languageCard_.bottom) / 2;
        int field = half - slot / 2 - px(22);
        combo(501, px(15), mid, field);
        place(502, half - slot / 2, mid - slot / 2, slot, slot);
        combo(503, width - px(15) - field, mid, field);
        int resultTop = languageCard_.bottom + gap;
        int resultHeight = height - resultTop - px(42);
        place(518, gap, height - px(40), width - 2 * gap, px(38));
        place(513, gap, resultTop, width - 2 * gap, resultHeight);
        if (panel_)
        {
            place(520, gap, resultTop, width - 2 * gap, resultHeight);
            ArrangeCards();
        }
    }
    UpdateScroll(GetDlgItem(window_, image_ ? 513 : 506));
    InvalidateRect(window_, nullptr, TRUE);
}

void Window::Paint(HDC dc) const
{
    auto theme = controls::CurrentAppearance();
    auto px = [dpi = GetDpiForWindow(window_)](int dip) { return MulDiv(dip, dpi, 96); };
    auto saved = SaveDC(dc);
    RECT r{};
    GetClientRect(window_, &r);
    auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, theme.background);
    FillRect(dc, &r, brush);
    SelectObject(dc, brush);
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, Card(theme));
    SetDCPenColor(dc, theme.highContrast ? theme.ink : theme.dark ? RGB(70, 70, 75) : RGB(223, 225, 230));
    for (auto card : {sourceCard_, languageCard_})
        RoundRect(dc, card.left, card.top, card.right, card.bottom, px(16), px(16));
    SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(window_, WM_GETFONT, 0, 0)));
    SetTextColor(dc, theme.ink);
    SetBkMode(dc, TRANSPARENT);
    SIZE label{};
    GetTextExtentPoint32(dc, L"VOFELO", 6, &label);
    int mark = px(18), space = px(10);
    int x = (r.right - mark - space - label.cx) / 2;
    auto icon = static_cast<HICON>(
        LoadImage(GetModuleHandle(nullptr), MAKEINTRESOURCE(101), IMAGE_ICON, mark, mark, LR_SHARED));
    if (icon)
        DrawIconEx(dc, x, (px(42) - mark) / 2, icon, mark, mark, 0, nullptr, DI_NORMAL | DI_NOMIRROR);
    RECT title{x + mark + space, 0, r.right, px(42)};
    DrawText(dc, L"VOFELO", -1, &title, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    RestoreDC(dc, saved);
}

LRESULT CALLBACK Window::Background(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
{
    auto& self = *reinterpret_cast<Window*>(data);
    switch (msg)
    {
    case WM_ERASEBKGND:
    case WM_PRINTCLIENT:
        self.Paint(reinterpret_cast<HDC>(w));
        return TRUE;
    case WM_NCHITTEST: {
        auto hit = DefSubclassProc(h, msg, w, l);
        if (hit != HTCLIENT)
            return hit;
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(h, &pt);
        if (pt.y < self.sourceCard_.top && ChildWindowFromPointEx(h, pt, CWP_SKIPINVISIBLE) == h)
            return HTCAPTION;
        return hit;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        int control = GetDlgCtrlID(reinterpret_cast<HWND>(l));
        if (control != 506 && control != 513)
            break;
        auto palette = controls::CurrentAppearance();
        if (palette.highContrast)
            break;
        auto dc = reinterpret_cast<HDC>(w);
        auto fill = control == 506 ? Card(palette) : palette.field;
        SetBkColor(dc, fill);
        SetDCBrushColor(dc, fill);
        SetTextColor(dc, palette.ink);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, Background, id);
        break;
    }
    return DefSubclassProc(h, msg, w, l);
}
} // namespace vofelo::translation
