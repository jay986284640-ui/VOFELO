#include <vofelo/controls/appearance.hpp>
#include <vofelo/controls/toolbar.hpp>
#include <vofelo/translation/window.hpp>
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
namespace vofelo::translation
{
namespace
{
constexpr int kFirst = 1000, kColumns = 5;
int Id(int row, int column)
{
    return kFirst + row * kColumns + column;
}
} // namespace
void Window::BuildCards()
{
    if (image_)
        return;
    if (panel_)
        DestroyWindow(panel_);
    panel_ = nullptr;
    folded_.clear();
    scroll_ = 0;
    bool show = !services_.empty();
    for (int id = 512; id <= 516; ++id)
        ShowWindow(GetDlgItem(window_, id), SW_HIDE);
    if (!show)
    {
        Resize();
        return;
    }
    panel_ = CreateWindowEx(WS_EX_CONTROLPARENT, L"STATIC", L"",
                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN, 0, 0, 1, 1, window_,
                            reinterpret_cast<HMENU>(INT_PTR(520)), GetModuleHandle(nullptr), nullptr);
    if (!panel_ || !SetWindowSubclass(panel_, Panel, 1, reinterpret_cast<DWORD_PTR>(this)))
        throw E_FAIL;
    folded_.resize(services_.size());
    auto font = SendMessage(window_, WM_GETFONT, 0, 0);
    for (int i = 0; i < int(services_.size()); ++i)
    {
        const wchar_t* labels[] = {L"", L"复制译文", L"朗读译文", L"添加到单词本", L""};
        for (int j = 0; j < kColumns; ++j)
        {
            auto style = j == 4 ? (ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL)
                                : BS_MULTILINE | BS_NOTIFY;
            auto control =
                CreateWindowEx(0, j == 4 ? L"EDIT" : L"BUTTON", *labels[j] ? text_(labels[j]).c_str() : L"",
                               WS_VISIBLE | WS_CHILD | WS_TABSTOP | style, 0, 0, 1, 1, panel_,
                               reinterpret_cast<HMENU>(INT_PTR(Id(i, j))), GetModuleHandle(nullptr), nullptr);
            if (!control)
                throw E_FAIL;
            if (j == 0)
                controls::ToolButton(control, controls::Icon::Text);
            if (j > 0 && j < 4)
            {
                using controls::Icon;
                constexpr Icon icons[] = {Icon::CopyPlain, Icon::Speaker2, Icon::Bookmark};
                controls::ToolButton(control, icons[j - 1]);
            }
            SendMessage(control, WM_SETFONT, font, FALSE);
        }
    }
    controls::ThemeDialog(panel_);
    controls::Toolbar(panel_);
    Resize();
}
void Window::ArrangeCards()
{
    if (!panel_)
        return;
    auto px = [&](int v) { return MulDiv(v, GetDpiForWindow(panel_), 96); };
    int gap = px(4), bar = px(38), body = px(78);
    int total = 0;
    for (bool closed : folded_)
        total += bar + gap + (closed ? 0 : body + gap);
    RECT r{};
    GetClientRect(panel_, &r);
    scroll_ = std::clamp(scroll_, 0, std::max(0, total - int(r.bottom)));
    SCROLLINFO info{
        sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS, 0, std::max(0, total - 1), UINT(r.bottom), scroll_, 0};
    SetScrollInfo(panel_, SB_VERT, &info, TRUE);
    GetClientRect(panel_, &r);
    int y = -scroll_, titleWidth = std::max(1L, r.right - 3 * bar);
    for (int i = 0; i < int(folded_.size()); ++i)
    {
        auto title = (folded_[i] ? L"+  " : L"−  ") + services_[i].name;
        SetDlgItemText(panel_, Id(i, 0), title.c_str());
        MoveWindow(GetDlgItem(panel_, Id(i, 0)), 0, y, titleWidth - gap, bar, TRUE);
        for (int j = 1; j < 4; ++j)
            MoveWindow(GetDlgItem(panel_, Id(i, j)), titleWidth + (j - 1) * bar, y, bar, bar, TRUE);
        y += bar + gap;
        auto edit = GetDlgItem(panel_, Id(i, 4));
        ShowWindow(edit, folded_[i] ? SW_HIDE : SW_SHOWNA);
        if (!folded_[i])
        {
            MoveWindow(edit, 0, y, r.right, body, TRUE);
            SendMessage(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(px(10), px(10)));
            UpdateScroll(edit);
            y += body + gap;
        }
    }
}
LRESULT CALLBACK Window::Panel(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data)
{
    auto& self = *reinterpret_cast<Window*>(data);
    try
    {
        if (msg == WM_VSCROLL || msg == WM_MOUSEWHEEL)
        {
            SCROLLINFO info{sizeof(info), SIF_ALL};
            GetScrollInfo(hwnd, SB_VERT, &info);
            if (msg == WM_MOUSEWHEEL)
                self.scroll_ -=
                    GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * MulDiv(60, GetDpiForWindow(hwnd), 96);
            else
                switch (LOWORD(w))
                {
                case SB_LINEUP:
                    self.scroll_ -= MulDiv(30, GetDpiForWindow(hwnd), 96);
                    break;
                case SB_LINEDOWN:
                    self.scroll_ += MulDiv(30, GetDpiForWindow(hwnd), 96);
                    break;
                case SB_PAGEUP:
                    self.scroll_ -= int(info.nPage);
                    break;
                case SB_PAGEDOWN:
                    self.scroll_ += int(info.nPage);
                    break;
                case SB_THUMBPOSITION:
                case SB_THUMBTRACK:
                    self.scroll_ = info.nTrackPos;
                    break;
                }
            self.ArrangeCards();
            return 0;
        }
        if (msg == WM_COMMAND && (HIWORD(w) == BN_SETFOCUS || HIWORD(w) == EN_SETFOCUS))
        {
            // Keep the focused row reachable when Tab crosses the viewport edge.
            auto child = reinterpret_cast<HWND>(l);
            RECT viewport{}, item{};
            if (GetParent(child) == hwnd && GetClientRect(hwnd, &viewport) && GetWindowRect(child, &item))
            {
                MapWindowPoints(nullptr, hwnd, reinterpret_cast<POINT*>(&item), 2);
                auto delta = item.top < 0 ? item.top : std::max(0L, item.bottom - viewport.bottom);
                if (delta)
                {
                    self.scroll_ += delta;
                    self.ArrangeCards();
                }
            }
        }
        if (msg == WM_COMMAND && HIWORD(w) == BN_CLICKED && LOWORD(w) >= kFirst)
        {
            int id = LOWORD(w) - kFirst, i = id / kColumns, j = id % kColumns;
            if (i >= int(self.folded_.size()))
                return 0;
            if (!j)
            {
                self.folded_[i] = !self.folded_[i];
                self.ArrangeCards();
                return 0;
            }
            if (j <= 3 && self.valid_[i])
            {
                ComboBox_SetCurSel(GetDlgItem(self.window_, 512), i);
                self.Update();
                SendMessage(self.window_, WM_COMMAND, 513 + j, 0);
            }
            return 0;
        }
    }
    catch (...)
    {
        return 0;
    }
    return DefSubclassProc(hwnd, msg, w, l);
}
} // namespace vofelo::translation
