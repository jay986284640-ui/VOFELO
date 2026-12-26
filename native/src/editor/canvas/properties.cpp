#include <vofelo/controls/appearance.hpp>
#include <vofelo/editor/window.hpp>
#include <vofelo/controls/toolbar.hpp>
#include <algorithm>
#include <utility>
namespace vofelo::editor
{
namespace
{
constexpr auto kClass = L"VOFELO.Native.Editor.Properties";
constexpr int kFirst = 900;
using controls::Icon;
constexpr Icon toolsIcons[] = {Icon::Cursor,       Icon::Pen,          Icon::RectangleLandscape,
                               Icon::Circle,       Icon::Line,         Icon::ArrowUpRight,
                               Icon::TextFont,     Icon::NumberSymbol, Icon::Blur,
                               Icon::SquareFilled, Icon::Crop};
constexpr int widths[] = {1, 2, 3, 5, 8, 12};
constexpr const wchar_t* tools[] = {L"点击选择", L"画笔", L"矩形",   L"椭圆",     L"直线", L"箭头",
                                    L"文字",     L"标号", L"马赛克", L"纯色遮挡", L"裁剪"};
static_assert(std::size(tools) == int(annotation::Tool::Crop) + 1);
} // namespace
const wchar_t* Editor::ToolLabel() const
{
    return tools[int(style_.tool)];
}
void Editor::Dismiss()
{
    if (auto h = std::exchange(properties_, nullptr))
        DestroyWindow(h);
}
void Editor::ShowProperties(int command, bool shapes)
{
    bool same = properties_ && shapes_ == shapes;
    Dismiss();
    if (same)
        return;
    WNDCLASS wc{};
    wc.lpszClassName = kClass;
    wc.hInstance = GetModuleHandle(nullptr);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpfnWndProc = Properties;
    if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        throw E_FAIL;
    RECT anchor{};
    GetWindowRect(GetDlgItem(Buttons(), command), &anchor);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfo(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &monitor);
    auto work = monitor.rcWork;
    auto px = [&](int value) { return MulDiv(value, GetDpiForWindow(Buttons()), 96); };
    shapes_ = shapes;
    int columns = shapes ? 4 : 3;
    int count = shapes ? int(std::size(tools)) : int(std::size(widths));
    int pad = px(5), cell = px(shapes ? 44 : 70), row = px(44);
    int width = columns * cell + pad, height = ((count + columns - 1) / columns) * row + pad;
    auto left = std::clamp<LONG>(anchor.left, work.left, std::max(work.left, work.right - width));
    auto top =
        anchor.bottom + height <= work.bottom ? anchor.bottom : std::max(work.top, anchor.top - height);
    auto title = actions_.text(shapes ? L"形状" : L"线条粗细");
    auto popup =
        CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, title.c_str(), WS_POPUP | WS_CLIPCHILDREN,
                       left, top, width, height, window_, nullptr, wc.hInstance, this);
    if (!popup)
        throw E_FAIL;
    properties_ = popup;
    index_ = 0;
    for (int i = 0; i < count; ++i)
    {
        auto name = shapes ? actions_.text(tools[i]) : std::to_wstring(widths[i]) + L" px";
        auto item = CreateWindow(L"BUTTON", name.c_str(),
                                 WS_VISIBLE | WS_CHILD | BS_CHECKBOX | BS_PUSHLIKE | BS_MULTILINE,
                                 pad + (i % columns) * cell, pad + (i / columns) * row, cell - pad, row - pad,
                                 popup, reinterpret_cast<HMENU>(INT_PTR(kFirst + i)), wc.hInstance, nullptr);
        if (!item)
        {
            Dismiss();
            throw E_FAIL;
        }
        controls::ToolButton(item, shapes ? toolsIcons[i] : Icon::Text);
        SendMessage(item, WM_SETFONT, SendDlgItemMessage(Buttons(), command, WM_GETFONT, 0, 0), FALSE);
        if (shapes ? int(style_.tool) == i : style_.width == widths[i])
        {
            index_ = i;
            SendMessage(item, BM_SETCHECK, BST_CHECKED, 0);
        }
    }
    controls::ThemeWindow(popup);
    controls::Toolbar(popup, true);
    ShowWindow(popup, SW_SHOWNOACTIVATE);
}
bool Editor::PropertiesKey(WPARAM key)
{
    if (!properties_)
        return false;
    int count = shapes_ ? int(std::size(tools)) : int(std::size(widths));
    if (key == VK_ESCAPE)
    {
        Dismiss();
        return true;
    }
    if (key == VK_RETURN || key == VK_SPACE)
    {
        SendMessage(properties_, WM_COMMAND, kFirst + index_, 0);
        return true;
    }
    int columns = shapes_ ? 4 : 3;
    int step = key == VK_LEFT    ? -1
               : key == VK_RIGHT ? 1
               : key == VK_DOWN  ? columns
               : key == VK_UP    ? -columns
                                 : 0;
    if (!step)
        return false;
    SendDlgItemMessage(properties_, kFirst + index_, BM_SETSTATE, FALSE, 0);
    index_ = (index_ + count + step) % count;
    SendDlgItemMessage(properties_, kFirst + index_, BM_SETSTATE, TRUE, 0);
    return true;
}
LRESULT CALLBACK Editor::Properties(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_NCCREATE)
        SetWindowLongPtr(hwnd, GWLP_USERDATA,
                         reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams));
    auto self = reinterpret_cast<Editor*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (!self)
        return DefWindowProc(hwnd, msg, w, l);
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (msg == WM_NCDESTROY && self->properties_ == hwnd)
        self->properties_ = nullptr;
    if (msg == WM_COMMAND && HIWORD(w) == BN_CLICKED && !self->drawing_)
    {
        int index = LOWORD(w) - kFirst;
        if (index < 0 || index >= (self->shapes_ ? int(std::size(tools)) : int(std::size(widths))))
            return 0;
        if (self->shapes_)
            self->style_.tool = annotation::Tool(index);
        else
            self->style_.width = widths[index];
        self->Dismiss();
        try
        {
            self->Refresh();
        }
        catch (...)
        {
            MessageBox(self->window_, self->actions_.text(L"操作失败").c_str(), L"VOFELO", MB_ICONERROR);
        }
        SetFocus(self->canvas_);
        return 0;
    }
    return DefWindowProc(hwnd, msg, w, l);
}
} // namespace vofelo::editor
