#include <vofelo/controls/appearance.hpp>
#include <vofelo/settings/window.hpp>
#include "dialog_ids.h"
#include <algorithm>
#include <utility>

namespace vofelo::settings
{
SIZE Window::Frame(int width, int height) const
{
    auto dpi = GetDpiForWindow(window_);
    RECT r{0, 0, MulDiv(width, dpi, 96), MulDiv(height, dpi, 96)};
    AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongPtr(window_, GWL_STYLE)), FALSE,
                             DWORD(GetWindowLongPtr(window_, GWL_EXSTYLE)), dpi);
    return {r.right - r.left, r.bottom - r.top};
}
void Window::RefreshLayout()
{
    auto dpi = GetDpiForWindow(window_);
    auto font = [dpi](int size, int weight, const wchar_t* face = L"Segoe UI") {
        return CreateFont(-MulDiv(size, dpi, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
    };
    auto body = font(14, FW_NORMAL);
    auto heading = font(21, FW_BOLD);
    auto section = font(16, FW_SEMIBOLD);
    for (HWND child = GetWindow(window_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        auto id = GetDlgCtrlID(child);
        auto face = id == IDC_HEADING || id == IDC_PRODUCT                                   ? heading
                    : id == IDC_APPEARANCE || id == IDC_START_GROUP || id == IDC_PROXY_GROUP ? section
                                                                                             : body;
        SendMessage(child, WM_SETFONT, reinterpret_cast<WPARAM>(face), FALSE);
        if (id >= IDC_KEY && id < IDC_KEY + 4)
        {
            auto ex = GetWindowLongPtr(child, GWL_EXSTYLE);
            SetWindowLongPtr(child, GWL_EXSTYLE,
                             (ex & ~(WS_EX_CLIENTEDGE | WS_EX_RTLREADING | WS_EX_LAYOUTRTL)) |
                                 WS_EX_NOINHERITLAYOUT);
            SetWindowPos(child, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }
    auto replace = [](HFONT& old, HFONT current) {
        if (auto prior = std::exchange(old, current))
            DeleteObject(prior);
    };
    replace(heading_, heading);
    replace(section_, section);
    replace(body_, body);
    replace(bold_, font(14, FW_SEMIBOLD));
    replace(symbols_, font(16, FW_NORMAL, L"Segoe MDL2 Assets"));
    SendMessage(tip_, TTM_SETMAXTIPWIDTH, 0, MulDiv(350, dpi, 96));
    Layout();
}
void Window::Layout()
{
    if (!body_)
        return;
    RECT client{};
    GetClientRect(window_, &client);
    int dpi = GetDpiForWindow(window_);
    auto px = [dpi](int value) { return MulDiv(value, dpi, 96); };
    int w = MulDiv(client.right, 96, dpi), h = MulDiv(client.bottom, 96, dpi);
    auto rect = [&](int x, int y, int width, int height) {
        return RECT{px(x), px(y), px(x + width), px(y + height)};
    };
    auto put = [&](int id, int x, int y, int width, int height) {
        auto r = rect(x, y, width, height);
        MoveWindow(GetDlgItem(window_, id), r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE);
    };
    int right = w - 28;
    const int nav[] = {IDC_KEYS, IDC_SERVICES, IDC_GENERAL, IDC_ABOUT};
    for (int i = 0; i < 4; ++i)
        put(nav[i], 14, 14 + i * 52, text_.Index() == 8 ? 166 : 144, 44);
    put(IDC_HEADING, 192, 30, w - 220, 34);
    bool shortWindow = h < 525;
    int saveWidth = text_.Index() < 5 ? 144 : 216;
    put(IDOK, w - 24 - saveWidth, h - 56, saveWidth, 40);
    put(IDC_STATUS, 188, h - 57, w - 228 - saveWidth, 46);
    for (auto& card : cards_)
        card = {};
    if (page_ == IDC_KEYS)
    {
        auto field = std::min(448, w - 380);
        bool longLabels = text_.Index() >= 5;
        int row = shortWindow ? 42 : 46;
        int buttons = 86 + 4 * row + (longLabels ? 53 : 36);
        cards_[0] = rect(186, 71, right - 186, buttons + 57 - 71);
        for (int i = 0; i < 4; i++)
        {
            int y = 89 + row * i;
            put(IDC_FLAG + i, 201, y, field - 209 - (i == 3 ? 94 : 0), 36);
            put(IDC_KEY + i, field + 3, y + 3, right - field - 59, 30);
            put(IDC_ERROR + i, right - 47, y + 2, 32, 32);
            auto edit = GetDlgItem(window_, IDC_KEY + i);
            RECT area{};
            GetClientRect(edit, &area);
            area.left = px(9);
            area.top = std::max(0L, (area.bottom - px(19)) / 2);
            SendMessage(edit, EM_SETRECTNP, 0, reinterpret_cast<LPARAM>(&area));
        }
        put(IDC_DELAY, field - 89, 89 + 3 * row + 3, 85, 160);
        SendDlgItemMessage(window_, IDC_DELAY, CB_SETITEMHEIGHT, WPARAM(-1), px(24));
        put(IDC_NOTE, 201, 89 + 4 * row + 3, right - 218, buttons - (89 + 4 * row + 3) - 2);
        int action = longLabels ? 187 : 116;
        put(IDC_DISABLE, right - 17 - action, buttons, action, 40);
        put(IDC_RESET, right - 25 - 2 * action, buttons, action, 40);
    }
    else if (page_ == IDC_GENERAL)
    {
        int second = shortWindow ? 215 : 234, third = second + (shortWindow ? 66 : 84);
        cards_[0] = rect(186, 71, right - 186, second - 81);
        cards_[1] = rect(186, second, right - 186, third - second - 10);
        cards_[2] = rect(186, third, right - 186, shortWindow ? 123 : 135);
        put(IDC_APPEARANCE, 205, 83, right - 230, 24);
        put(IDC_THEME_LABEL, 205, 112, right - 430, 22);
        put(IDC_THEME_NOTE, 205, 134, right - 430, 23);
        put(IDC_LANGUAGE_LABEL, 205, shortWindow ? 169 : 178, right - 430, 24);
        put(IDC_THEME, right - 201, 111, 180, 168);
        put(IDC_LANGUAGE, right - 201, shortWindow ? 162 : 171, 180, 275);
        for (int id : {IDC_THEME, IDC_LANGUAGE})
            SendDlgItemMessage(window_, id, CB_SETITEMHEIGHT, WPARAM(-1), px(30));
        int proxyY = second + (shortWindow ? 8 : 17);
        put(IDC_PROXY_GROUP, 205, proxyY - 3, right - 430, 23);
        put(IDC_PROXY_MODE, 205, proxyY + 21, right - 430, 22);
        put(IDC_PROXY, right - 201, proxyY, 180, 40);
        put(IDC_START_GROUP, 205, third + 9, right - 230, 25);
        put(IDC_STARTUP, 205, third + 35, right - 223, 40);
        put(IDC_HISTORY, 205, third + 76, right - 223, 40);
    }
    else
    {
        cards_[0] = rect(186, 71, right - 186, 182);
        put(IDC_PRODUCT, 206, 94, right - 225, 34);
        put(IDC_RELEASE, 206, 140, right - 225, 28);
        put(IDC_CREDITS, 206, 178, right - 225, 62);
    }
    RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
void Window::PaintBackground(HDC dc)
{
    RECT r{};
    GetClientRect(window_, &r);
    FillRect(dc, &r, canvas_);
    int saved = SaveDC(dc);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, border_);
    int radius = MulDiv(16, GetDpiForWindow(window_), 96);
    for (auto card : cards_)
        if (!IsRectEmpty(&card))
        {
            SetDCBrushColor(dc, card_);
            RoundRect(dc, card.left, card.top, card.right, card.bottom, radius, radius);
        }
    if (page_ == IDC_KEYS)
    {
        int pad = MulDiv(3, GetDpiForWindow(window_), 96);
        for (int i = 0; i < 4; i++)
        {
            auto key = GetDlgItem(window_, IDC_KEY + i);
            GetWindowRect(key, &r);
            MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&r), 2);
            InflateRect(&r, pad, pad);
            SetDCPenColor(dc, GetFocus() == key
                                  ? (highContrast_ ? ink_ : (dark_ ? RGB(67, 200, 223) : RGB(0, 117, 136)))
                                  : border_);
            SetDCBrushColor(dc, field_);
            RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
        }
    }
    RestoreDC(dc, saved);
}

LRESULT CALLBACK Window::Combo(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
{
    auto& self = *reinterpret_cast<Window*>(data);
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, Combo, id);
    if (self.highContrast_ || (msg != WM_PAINT && msg != WM_PRINTCLIENT))
        return DefSubclassProc(hwnd, msg, w, l);
    PAINTSTRUCT paint{};
    auto dc = msg == WM_PAINT ? BeginPaint(hwnd, &paint) : reinterpret_cast<HDC>(w);
    controls::DrawCombo(hwnd, dc, {self.highContrast_, self.dark_, self.card_, self.field_, self.ink_},
                        self.text_.Rtl());
    if (msg == WM_PAINT)
        EndPaint(hwnd, &paint);
    return 0;
}
bool Window::DrawButton(const NMCUSTOMDRAW& draw)
{
    if (highContrast_ || draw.dwDrawStage != CDDS_PREPAINT)
        return false;
    int id = int(draw.hdr.idFrom);
    bool nav = id == IDC_KEYS || id == IDC_GENERAL || id == IDC_SERVICES || id == IDC_ABOUT;
    bool check = (id >= IDC_FLAG && id < IDC_FLAG + 4) || id == IDC_HISTORY || id == IDC_STARTUP;
    bool warning = id >= IDC_ERROR && id < IDC_ERROR + 4;
    bool primary = id == IDOK;
    bool active = nav && id == page_;
    bool hover = (draw.uItemState & (CDIS_HOT | CDIS_SELECTED)) != 0;
    auto dc = draw.hdc;
    int saved = SaveDC(dc);
    auto r = draw.rc;
    auto px = [&](int v) { return MulDiv(v, GetDpiForWindow(window_), 96); };
    auto accent = dark_ ? RGB(67, 200, 223) : RGB(0, 117, 136);
    auto onAccent = dark_ ? RGB(16, 34, 38) : RGB(255, 255, 255);
    auto ink = ink_;
    auto fill = nav ? background_ : field_;
    if (hover)
        fill = dark_ ? RGB(65, 65, 71) : RGB(233, 237, 242);
    if (active)
    {
        fill = dark_ ? RGB(25, 62, 70) : RGB(221, 244, 247);
        ink = dark_ ? RGB(98, 217, 236) : RGB(0, 104, 120);
    }
    if (primary)
    {
        ink = onAccent;
        fill = hover ? (dark_ ? RGB(98, 217, 236) : RGB(0, 104, 120)) : accent;
    }
    if (warning)
        ink = dark_ ? RGB(255, 210, 74) : RGB(146, 85, 0);
    if (!IsWindowEnabled(draw.hdr.hwndFrom))
        ink = muted_;
    FillRect(dc, &r, nav || primary ? canvas_ : surface_);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    auto round = [&](RECT box, COLORREF bg, COLORREF edge, int radius) {
        SetDCBrushColor(dc, bg);
        SetDCPenColor(dc, edge);
        RoundRect(dc, box.left, box.top, box.right, box.bottom, px(radius), px(radius));
    };
    auto icon = [&](wchar_t ch, int x, COLORREF color) {
        RECT box{x, 0, x + px(20), r.bottom};
        SelectObject(dc, symbols_);
        SetTextColor(dc, color);
        DrawText(dc, &ch, 1, &box, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    };
    wchar_t caption[256]{};
    GetWindowText(draw.hdr.hwndFrom, caption, 256);
    auto font = nav || primary ? bold_ : body_;
    auto area = r;
    if (check)
    {
        auto checked = SendMessage(draw.hdr.hwndFrom, BM_GETCHECK, 0, 0) == BST_CHECKED;
        int top = (r.bottom - px(17)) / 2;
        round({0, top, px(17), top + px(17)}, checked ? accent : field_, hover || checked ? accent : muted_,
              8);
        if (checked)
            icon(L'\xe73e', -px(1), onAccent);
        area.left += px(28);
    }
    else
    {
        round(r, fill, nav || primary ? fill : border_, 12);
        if (active)
            round({px(4), px(12), px(7), r.bottom - px(12)}, accent, accent, 3);
        if (nav)
        {
            icon(id == IDC_KEYS      ? L'\xe765'
                 : id == IDC_GENERAL ? L'\xe713'
                 : id == IDC_ABOUT   ? L'\xe946'
                                     : L'\xe945',
                 px(15), ink);
            area.left += px(44);
            area.right -= px(5);
        }
        else if (primary || id == IDC_RESET || id == IDC_DISABLE)
        {
            SelectObject(dc, font);
            SIZE size{};
            GetTextExtentPoint32(dc, caption, int(wcslen(caption)), &size);
            int left = (r.right - size.cx - px(26)) / 2;
            if (left >= px(4))
            {
                icon(primary ? L'\xe74e' : id == IDC_RESET ? L'\xe72c' : L'\xe739', left, ink);
                area.left = left + px(26);
            }
        }
    }
    SelectObject(dc, font);
    SetTextColor(dc, ink);
    auto flags = DT_NOPREFIX | (text_.Rtl() ? DT_RTLREADING : 0) | (!area.left ? DT_CENTER : DT_LEFT);
    RECT measured = area;
    DrawText(dc, caption, -1, &measured, flags | DT_WORDBREAK | DT_NOFULLWIDTHCHARBREAK | DT_CALCRECT);
    area.top = std::max(0L, (r.bottom - (measured.bottom - measured.top)) / 2);
    DrawText(dc, caption, -1, &area, flags | DT_WORDBREAK | DT_NOFULLWIDTHCHARBREAK);
    if (draw.uItemState & CDIS_FOCUS)
    {
        InflateRect(&r, -2, -2);
        DrawFocusRect(dc, &r);
    }
    RestoreDC(dc, saved);
    return true;
}
} // namespace vofelo::settings
