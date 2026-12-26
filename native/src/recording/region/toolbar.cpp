#include <vofelo/controls/toolbar.hpp>
#include <vofelo/controls/appearance.hpp>
#include <vofelo/recording/session.hpp>
#include "controls.hpp"
#include <algorithm>
#include <windowsx.h>

namespace vofelo::recording
{
void Session::EnableInk(bool enabled)
{
    EnableWindow(GetDlgItem(window_, Draw), enabled && !typing_);
    for (int id = Pen; id <= Thick; ++id)
        EnableWindow(GetDlgItem(window_, id), enabled);
    EnableWindow(GetDlgItem(window_, UndoInk), enabled && !typing_ && ink_.CanUndo());
    EnableWindow(GetDlgItem(window_, RedoInk), enabled && !typing_ && ink_.CanRedo());
    EnableWindow(GetDlgItem(window_, ClearInk), enabled && !typing_ && ink_.CanClear());
}

void Session::SelectStyle(int id)
{
    if (id >= Pen && id <= Number)
        tool_ = id - Pen;
    if (id >= Red && id <= Yellow)
        color_ = id - Red;
    const bool label = kTools[tool_] == annotation::Tool::Text || kTools[tool_] == annotation::Tool::Number;
    auto& size = label ? textSize_ : width_;
    if (id >= Thin && id <= Thick)
        size = id - Thin;
    for (int button = Thin; button <= Thick; ++button)
    {
        const int pixels = (label ? kTextSizes : kWidths)[button - Thin];
        SetDlgItemText(window_, button, (std::to_wstring(pixels) + L" px").c_str());
    }
    for (int button = Pen; button <= Thick; ++button)
    {
        if (button >= Red && button <= Yellow)
            InvalidateRect(GetDlgItem(window_, button), nullptr, TRUE);
        else
            CheckDlgButton(window_, button,
                           button == Pen + tool_ || button == Thin + size ? BST_CHECKED : BST_UNCHECKED);
    }
}

void Session::ShowTextEntry(bool visible)
{
    typing_ = visible;
    for (int id = Pen; id <= Thick; ++id)
        ShowWindow(GetDlgItem(window_, id), visible ? SW_HIDE : SW_SHOWNA);
    for (int id = TextInput; id <= CancelText; ++id)
        ShowWindow(GetDlgItem(window_, id), visible ? SW_SHOWNA : SW_HIDE);
    EnableInk(true);
    if (overlay_)
        InvalidateRect(overlay_, nullptr, TRUE);
}

void Session::BeginText(POINT point)
{
    textPoint_ = point;
    ShowTextEntry(true);
    SetActiveWindow(window_);
    SetFocus(GetDlgItem(window_, TextInput));
}

void Session::FinishText(bool apply)
{
    if (!typing_)
        return;
    wchar_t value[4096]{};
    if (apply)
        GetDlgItemText(window_, TextInput, value, int(std::size(value)));
    SetDlgItemText(window_, TextInput, L"");
    ShowTextEntry(false);
    if (apply && ink_.AddLabel(annotation::Tool::Text, textPoint_, CanvasSize(), kColors[color_],
                               kTextSizes[textSize_], value))
        Publish();
    if (drawing_ && overlay_)
        SetFocus(overlay_);
}

void Session::PaintColor(const DRAWITEMSTRUCT& item) const
{
    int index = int(item.CtlID) - Red;
    auto r = item.rcItem;
    auto dc = item.hDC;
    auto flags = item.itemState;
    auto palette = controls::CurrentAppearance();
    auto saved = SaveDC(dc);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, palette.background);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    auto size = std::min(r.bottom - r.top, r.right - r.left);
    auto color = flags & ODS_DISABLED ? GetSysColor(COLOR_GRAYTEXT) : kColors[index];
    int inset = std::max(2L, size / 6);
    InflateRect(&r, -inset, -inset);
    SetDCPenColor(dc, palette.highContrast || index == color_ ? palette.ink : color);
    SetDCBrushColor(dc, color);
    Ellipse(dc, r.left, r.top, r.right, r.bottom);
    if (index == color_)
    {
        auto pen = CreatePen(PS_SOLID, std::max(2L, (r.bottom - r.top) / 8),
                             index >= 2 ? RGB(0, 0, 0) : RGB(255, 255, 255));
        auto previous = SelectObject(dc, pen);
        auto w = r.right - r.left, h = r.bottom - r.top;
        MoveToEx(dc, r.left + w / 4, r.top + h / 2, nullptr);
        LineTo(dc, r.left + w * 2 / 5, r.top + h * 3 / 4);
        LineTo(dc, r.left + w * 3 / 4, r.top + h / 4);
        SelectObject(dc, previous);
        DeleteObject(pen);
    }
    if (flags & ODS_FOCUS)
        DrawFocusRect(dc, &r);
    RestoreDC(dc, saved);
}

void Session::CreateControls()
{
    auto add = [this](int id, const wchar_t* type, const std::wstring& name, DWORD style) {
        auto control =
            CreateWindow(type, name.c_str(), WS_VISIBLE | WS_CHILD | WS_TABSTOP | style, 0, 0, 1, 1, window_,
                         reinterpret_cast<HMENU>(UINT_PTR(id)), GetModuleHandle(nullptr), nullptr);
        if (!control)
            throw E_FAIL;
        return control;
    };
    auto format = add(Format, L"COMBOBOX", L"", CBS_DROPDOWNLIST);
    for (auto name : {L"GIF", L"MP4"})
        ComboBox_AddString(format, name);
    auto rate = add(Rate, L"COMBOBOX", L"", CBS_DROPDOWNLIST);
    for (auto name : {L"10 FPS", L"15 FPS", L"24 FPS", L"30 FPS", L"60 FPS"})
        ComboBox_AddString(rate, name);
    ComboBox_SetCurSel(format, 0);
    ComboBox_SetCurSel(rate, 3);

    const wchar_t* names[] = {L"开始录制", L"暂停录制", L"鼠标指针", L"标注", L"撤销", L"重做",
                              L"清空",     L"画笔",     L"直线",     L"箭头", L"矩形", L"椭圆",
                              L"文字",     L"标号",     L"红色",     L"蓝色", L"绿色", L"黄色"};
    using controls::Icon;
    constexpr Icon symbols[] = {Icon::Record,
                                Icon::Pause,
                                Icon::Cursor,
                                Icon::Edit,
                                Icon::ArrowUndo,
                                Icon::ArrowRedo,
                                Icon::Delete,
                                Icon::Pen,
                                Icon::Line,
                                Icon::ArrowUpRight,
                                Icon::RectangleLandscape,
                                Icon::Circle,
                                Icon::TextFont,
                                Icon::NumberSymbol};
    static_assert(std::size(symbols) == Number - StartStop + 1);
    static_assert(std::size(names) == Yellow - StartStop + 1);
    for (int id = StartStop; id <= Yellow; ++id)
    {
        DWORD style = id == Cursor ? BS_AUTOCHECKBOX | BS_PUSHLIKE
                      : id >= Red  ? BS_OWNERDRAW
                      : id >= Pen  ? BS_PUSHLIKE | BS_CHECKBOX
                                   : BS_PUSHBUTTON;
        auto button = add(id, L"BUTTON", text_(names[id - StartStop]), style | BS_MULTILINE);
        if (id <= Number)
            controls::ToolButton(button, symbols[id - StartStop]);
    }
    for (int id = Thin; id <= Thick; ++id)
        controls::ToolButton(
            add(id, L"BUTTON", std::to_wstring(kWidths[id - Thin]) + L" px", BS_PUSHLIKE | BS_CHECKBOX),
            Icon::Text);
    auto edit = add(TextInput, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL);
    SendMessage(edit, EM_SETLIMITTEXT, 4095, 0);
    controls::ToolButton(add(AddText, L"BUTTON", text_(L"添加文字"), BS_PUSHBUTTON), Icon::Checkmark);
    controls::ToolButton(add(CancelText, L"BUTTON", text_(L"取消"), BS_PUSHBUTTON), Icon::Dismiss);
    for (int id = TextInput; id <= CancelText; ++id)
        ShowWindow(GetDlgItem(window_, id), SW_HIDE);
    typing_ = false;
    tool_ = color_ = 0;
    width_ = textSize_ = 1;
    SelectStyle(Pen);
    EnableWindow(GetDlgItem(window_, Pause), FALSE);
    EnableInk(false);
}

void Session::Layout(RECT target, bool initial)
{
    POINT anchor{target.left, target.top};
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfo(MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST), &mi))
        return;
    const auto work = mi.rcWork;
    const auto dpi = GetDpiForWindow(window_);
    auto px = [dpi](int dip) { return MulDiv(dip, dpi, 96); };
    auto font =
        CreateFont(-px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                   CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    RECT frame{};
    AdjustWindowRectExForDpi(&frame, DWORD(GetWindowLongPtr(window_, GWL_STYLE)), FALSE,
                             DWORD(GetWindowLongPtr(window_, GWL_EXSTYLE)), dpi);
    int border = frame.right - frame.left;
    int gap = px(3), row = px(40);
    int limit = work.right - work.left - border - gap;
    int x = gap, y = gap, right = 0, editorY = 0;
    HDC dc = GetDC(window_);
    auto old = SelectObject(dc, font);
    auto measure = [&](const std::wstring& name) {
        SIZE size{};
        GetTextExtentPoint32(dc, name.c_str(), int(name.size()), &size);
        return int(size.cx) + px(20);
    };
    for (int id = Format; id <= Thick; ++id)
    {
        HWND control = GetDlgItem(window_, id);
        SendMessage(control, WM_SETFONT, WPARAM(font), TRUE);
        int width = row;
        if (id == Format || id == Rate)
            width = px(id == Format ? 74 : 90);
        else if (id >= Thin)
            width = std::max(px(56), measure(L"36 px"));
        if (id == Pen || x + width > limit)
        {
            x = gap;
            y += row + gap;
        }
        if (id == Pen)
            editorY = y;
        bool combo = id <= Rate;
        MoveWindow(control, x, y + (combo ? px(6) : 0), width, combo ? px(190) : row, TRUE);
        x += width + gap;
        right = std::max(right, x);
    }
    const int addWidth = row, cancelWidth = row;
    const int inputWidth = right - addWidth - cancelWidth - 4 * gap;
    for (int id = TextInput; id <= CancelText; ++id)
        SendDlgItemMessage(window_, id, WM_SETFONT, WPARAM(font), TRUE);
    MoveWindow(GetDlgItem(window_, TextInput), gap, editorY + px(5), inputWidth, row - px(10), TRUE);
    MoveWindow(GetDlgItem(window_, AddText), inputWidth + 2 * gap, editorY, addWidth, row, TRUE);
    MoveWindow(GetDlgItem(window_, CancelText), right - gap - cancelWidth, editorY, cancelWidth, row, TRUE);
    SelectObject(dc, old);
    ReleaseDC(window_, dc);
    font_.reset(font);
    int w = right + border, h = y + row + gap + frame.bottom - frame.top;
    if (initial)
        anchor.y = area_.bottom + gap + h <= work.bottom ? area_.bottom + gap : area_.top - gap - h;
    anchor.x = std::max(work.left, std::min(anchor.x, work.right - w));
    anchor.y = std::max(work.top, std::min(anchor.y, work.bottom - h));
    SetWindowPos(window_, nullptr, anchor.x, anchor.y, w, h, SWP_NOACTIVATE | SWP_NOZORDER);
    ClipOverlay();
}

bool Session::Filter(MSG& message)
{
    if (!window_ || message.message != WM_KEYDOWN ||
        (message.hwnd != window_ && message.hwnd != overlay_ && !IsChild(window_, message.hwnd)))
        return false;
    if (controls::ToolbarKey(window_, message, overlay_))
        return true;
    if (typing_)
    {
        if (message.wParam == VK_ESCAPE ||
            (message.wParam == VK_RETURN && message.hwnd == GetDlgItem(window_, TextInput)))
        {
            FinishText(message.wParam == VK_RETURN);
            return true;
        }
        // Leave editing shortcuts and IME composition with the standard edit control.
        return false;
    }
    if (message.hwnd != overlay_ && overlay_ &&
        ((drawing_ && message.wParam == VK_ESCAPE) ||
         ((message.wParam == 'Z' || message.wParam == 'Y') && GetKeyState(VK_CONTROL) < 0)))
    {
        SendMessage(overlay_, WM_KEYDOWN, message.wParam, message.lParam);
        return true;
    }
    return false;
}
} // namespace vofelo::recording
