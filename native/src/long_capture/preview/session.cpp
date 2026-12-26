#include <vofelo/controls/toolbar.hpp>
#include <vofelo/controls/appearance.hpp>
#include <vofelo/long_capture/session.hpp>
#include <algorithm>
namespace vofelo::long_capture
{
namespace
{
constexpr auto kClass = L"VOFELO.Native.Scroll";
enum Button
{
    Down = 601,
    Right,
    Pause,
    Undo,
    Finish
};
void Layout(HWND bar, RECT target, bool initial)
{
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfo(MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    auto work = monitor.rcWork;
    auto dpi = GetDpiForWindow(bar);
    auto px = [dpi](int dip) { return MulDiv(dip, dpi, 96); };
    RECT frame{0, 0, px(360), px(210)};
    AdjustWindowRectExForDpi(&frame, DWORD(GetWindowLongPtr(bar, GWL_STYLE)), FALSE,
                             DWORD(GetWindowLongPtr(bar, GWL_EXSTYLE)), dpi);
    int width = std::min(frame.right - frame.left, work.right - work.left);
    int height = std::min(frame.bottom - frame.top, work.bottom - work.top);
    POINT position{target.left, target.top};
    if (initial)
    {
        auto gap = px(4);
        position.x =
            target.right + gap + width <= work.right ? target.right + gap : target.left - gap - width;
    }
    int x = std::clamp(position.x, work.left, work.right - width);
    int y = std::clamp(position.y, work.top, work.bottom - height);
    SetWindowPos(bar, nullptr, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
    RECT client{};
    GetClientRect(bar, &client);
    int side = std::min(px(44), int(client.right / 5));
    for (int i = 0; i < 5; ++i)
        MoveWindow(GetDlgItem(bar, Down + i), (client.right - 5 * side) / 2 + side * i, px(4), side, side,
                   TRUE);
}
POINT Center(RECT r)
{
    return {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
}
// The hollow, input-transparent window is owned by the preview and never covers captured pixels.
void Outline(HWND preview, RECT area)
{
    constexpr int edge = 2;
    int width = area.right - area.left + edge * 2, height = area.bottom - area.top + edge * 2;
    WNDCLASS wc{};
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpszClassName = L"VOFELO.Native.Scroll.Outline";
    wc.lpfnWndProc = DefWindowProc;
    wc.hbrBackground = GetSysColorBrush(COLOR_HIGHLIGHT);
    if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return;
    auto frame = CreateWindowEx(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT,
                                wc.lpszClassName, L"", WS_POPUP, area.left - edge, area.top - edge, width,
                                height, preview, nullptr, wc.hInstance, nullptr);
    if (!frame)
        return;
    auto outer = CreateRectRgn(0, 0, width, height);
    auto inner = CreateRectRgn(edge, edge, width - edge, height - edge);
    bool ok = outer && inner && CombineRgn(outer, outer, inner, RGN_DIFF) != ERROR &&
              SetWindowRgn(frame, outer, FALSE);
    if (inner)
        DeleteObject(inner);
    if (!ok)
    {
        if (outer)
            DeleteObject(outer);
        DestroyWindow(frame);
        return;
    }
    SetLayeredWindowAttributes(frame, 0, 255, LWA_ALPHA);
    ShowWindow(frame, SW_SHOWNOACTIVATE);
}
} // namespace
Session::~Session()
{
    if (window_)
        DestroyWindow(window_);
}
bool Session::Start(RECT area, imaging::Text text, std::function<void(imaging::Bitmap)> done)
{
    if (Active())
        return false;
    auto frame = screen_frames::Capture(area, false);
    if (frame.pixels.empty())
        return false;
    bounds_ = area;
    anchor_ = Center(area);
    target_ = WindowFromPoint(anchor_);
    targetProcess_ = 0;
    if (target_)
        GetWindowThreadProcessId(target_, &targetProcess_);
    processed_ = false;
    text_ = std::move(text);
    done_ = std::move(done);
    paused_ = false;
    automatic_ = Axis::Auto;
    pacing_ = {};
    WNDCLASS wc{};
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpfnWndProc = Proc;
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfo(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &mi))
        return false;
    auto r = mi.rcWork;
    if (!CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, text_(L"长截图").c_str(),
                        WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, r.left, r.top, 1, 1, nullptr, nullptr,
                        wc.hInstance, this))
        return false;
    if (!SetWindowDisplayAffinity(window_, WDA_EXCLUDEFROMCAPTURE) || !SetTimer(window_, 1, 160, nullptr))
    {
        DestroyWindow(window_);
        return false;
    }
    stitch_.emplace(std::move(frame));
    const wchar_t* labels[] = {L"纵向滚动", L"横向滚动", L"暂停 / 继续", L"撤销上一段", L"完成"};
    for (int i = 0; i < 5; ++i)
    {
        auto style = WS_VISIBLE | WS_CHILD | WS_TABSTOP | BS_MULTILINE;
        if (Down + i <= Pause)
            style |= BS_CHECKBOX | BS_PUSHLIKE;
        if (!CreateWindow(L"BUTTON", text_(labels[i]).c_str(), style, 0, 0, 1, 1, window_,
                          reinterpret_cast<HMENU>(UINT_PTR(Down + i)), wc.hInstance, nullptr))
        {
            DestroyWindow(window_);
            return false;
        }
    }
    Layout(window_, area, true);
    Show(L"向下或向右滚动");
    controls::ThemeWindow(window_);
    controls::Toolbar(window_, true, {{Undo, L"Ctrl+Z"}});
    controls::ToolButton(GetDlgItem(window_, Down), controls::Icon::Down);
    controls::ToolButton(GetDlgItem(window_, Right), controls::Icon::Right);
    controls::ToolButton(GetDlgItem(window_, Undo), controls::Icon::ArrowUndo);
    controls::ToolButton(GetDlgItem(window_, Finish), controls::Icon::Checkmark);
    ShowWindow(window_, SW_SHOW);
    Outline(window_, area);
    // A fullscreen selection can leave the floating controls over the middle of the target.
    RECT preview{};
    if (GetWindowRect(window_, &preview) && PtInRect(&preview, anchor_))
    {
        for (POINT point : {POINT{area.right - 1, anchor_.y}, POINT{anchor_.x, area.bottom - 1},
                            POINT{area.left, anchor_.y}, POINT{anchor_.x, area.top}})
            if (WindowFromPoint(point) == target_)
            {
                anchor_ = point;
                break;
            }
    }
    return true;
}
bool Session::Filter(const MSG& message)
{
    if (!window_ || message.message != WM_KEYDOWN ||
        (message.hwnd != window_ && GetParent(message.hwnd) != window_))
        return false;
    if (message.wParam == 'Z' && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) >= 0)
    {
        if (!(message.lParam & (1L << 30)) && IsWindowEnabled(GetDlgItem(window_, Undo)))
            SendDlgItemMessage(window_, Undo, BM_CLICK, 0, 0);
        return true;
    }
    return controls::ToolbarKey(window_, message);
}
void Session::Show(const wchar_t* status)
{
    CheckDlgButton(window_, Down, automatic_ == Axis::Down ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(window_, Right, automatic_ == Axis::Right ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(window_, Pause, paused_ ? BST_CHECKED : BST_UNCHECKED);
    // A successful append fixes the axis until the last segment is undone.
    const auto axis = stitch_->Direction();
    auto enable = [&](int id, bool available) {
        auto button = GetDlgItem(window_, id);
        if (!available && GetFocus() == button)
            SetFocus(GetDlgItem(window_, Pause));
        EnableWindow(button, available);
    };
    enable(Down, axis != Axis::Right);
    enable(Right, axis != Axis::Down);
    enable(Undo, axis != Axis::Auto);
    controls::ToolButton(GetDlgItem(window_, Pause), paused_ ? controls::Icon::Play : controls::Icon::Pause);
    const auto& frame = stitch_->Output();
    auto title =
        text_(status) + L" · " + std::to_wstring(frame.width) + L" × " + std::to_wstring(frame.height);
    SetWindowText(window_, title.c_str());
    if (!preview_)
        preview_ = frame.Bitmap();
    InvalidateRect(window_, nullptr, TRUE);
}
bool Session::TargetVisible() const
{
    // WindowFromPoint may look through a static or disabled window. Check top-level occlusion too.
    auto top = ChildWindowFromPointEx(GetDesktopWindow(), anchor_, CWP_SKIPINVISIBLE | CWP_SKIPTRANSPARENT);
    DWORD process = 0;
    return targetProcess_ && top == GetAncestor(target_, GA_ROOT) && IsWindowVisible(target_) &&
           IsWindowEnabled(target_) && GetWindowThreadProcessId(target_, &process) &&
           targetProcess_ == process && WindowFromPoint(anchor_) == target_;
}
void Session::StopAutomatic(const wchar_t* status)
{
    automatic_ = Axis::Auto;
    pacing_ = {};
    Show(status);
}
void Session::Tick(bool final)
{
    if (paused_)
        return;
    if (automatic_ != Axis::Auto && !TargetVisible())
    {
        paused_ = true;
        StopAutomatic(L"未找到滚动窗口，已暂停。请恢复窗口后继续");
        return;
    }
    auto next = screen_frames::Capture(bounds_, false);
    if (next.pixels.empty())
    {
        paused_ = true;
        automatic_ = Axis::Auto;
        Show(L"截图失败");
        return;
    }
    const bool changed = next != pending_;
    if (changed)
    {
        pending_ = std::move(next);
        processed_ = false;
    }
    std::optional<Result> sample;
    if (!changed || final)
    {
        if (!processed_)
        {
            processed_ = true;
            lastResult_ = stitch_->Append(pending_, automatic_);
            if (lastResult_ == Result::Added)
            {
                preview_.reset();
                Show(automatic_ == Axis::Down    ? L"正在自动向下滚动"
                     : automatic_ == Axis::Right ? L"正在自动向右滚动"
                                                 : L"长截图");
            }
            else if (lastResult_ == Result::Limit)
            {
                paused_ = true;
                StopAutomatic(L"已到达图像大小上限，可完成当前长图");
                return;
            }
            else if (lastResult_ == Result::Unmatched && automatic_ == Axis::Auto)
                Show(L"请滚回预览末段附近，再沿原方向滚动");
        }
        sample = lastResult_;
        if (lastResult_ == Result::Added)
            lastResult_ = Result::Repeated;
    }
    if (automatic_ == Axis::Auto || final)
        return;
    switch (pacing_.Observe(sample, GetTickCount64()))
    {
    case Action::Wait:
        return;
    case Action::Align:
        Show(L"等待滚动画面稳定");
        return;
    case Action::Lost:
        StopAutomatic(L"请滚回预览末段附近，再沿原方向滚动");
        return;
    case Action::Edge:
        StopAutomatic(L"自动滚动已停止，已到边缘或页面未响应，可手动滚动");
        return;
    case Action::Wheel:
        break;
    }
    if (!TargetVisible() || !PostMessage(target_, automatic_ == Axis::Down ? WM_MOUSEWHEEL : WM_MOUSEHWHEEL,
                                         MAKEWPARAM(0, automatic_ == Axis::Down ? -WHEEL_DELTA : WHEEL_DELTA),
                                         MAKELPARAM(anchor_.x, anchor_.y)))
    {
        paused_ = true;
        StopAutomatic(L"未找到滚动窗口，已暂停。请恢复窗口后继续");
    }
}
LRESULT CALLBACK Session::Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_NCCREATE)
    {
        auto self = static_cast<Session*>(reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams);
        self->window_ = hwnd;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto self = reinterpret_cast<Session*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    try
    {
        return self ? self->Message(hwnd, msg, w, l) : DefWindowProc(hwnd, msg, w, l);
    }
    catch (...)
    {
        DestroyWindow(hwnd);
        MessageBox(nullptr, self->text_(L"截图失败").c_str(), L"VOFELO", MB_ICONWARNING);
        return 0;
    }
}
LRESULT Session::Message(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg)
    {
    case WM_DPICHANGED: {
        auto target = reinterpret_cast<RECT*>(l);
        Layout(hwnd, *target, false);
        return 0;
    }
    case WM_TIMER:
        if (stitch_)
            Tick();
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(hwnd, &ps);
        if (preview_ && stitch_)
        {
            auto& frame = stitch_->Output();
            RECT client{};
            GetClientRect(hwnd, &client);
            int top = MulDiv(53, GetDpiForWindow(hwnd), 96);
            double s =
                std::min((client.right - 10.) / frame.width, (client.bottom - top - 5.) / frame.height);
            int width = std::max(1, int(s * frame.width)), height = std::max(1, int(s * frame.height));
            imaging::View view(preview_.get());
            SetStretchBltMode(dc, HALFTONE);
            StretchBlt(dc, (client.right - width) / 2, top, width, height, view.get(), 0, 0, frame.width,
                       frame.height, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (HIWORD(w) != BN_CLICKED || !IsWindowEnabled(GetDlgItem(hwnd, LOWORD(w))))
            return 0;
        switch (LOWORD(w))
        {
        case Down:
        case Right: {
            auto axis = LOWORD(w) == Down ? Axis::Down : Axis::Right;
            if (axis == automatic_)
            {
                StopAutomatic(L"向下或向右滚动");
                return 0;
            }
            if (stitch_->Direction() != Axis::Auto && axis != stitch_->Direction())
                return 0;
            paused_ = false;
            pending_ = {};
            automatic_ = axis;
            pacing_ = {};
            Show(axis == Axis::Right ? L"正在自动向右滚动" : L"正在自动向下滚动");
            break;
        }
        case Pause:
            pending_ = {};
            paused_ = !paused_;
            automatic_ = Axis::Auto;
            Show(paused_ ? L"已暂停" : L"向下或向右滚动");
            break;
        case Undo:
            if (stitch_->Undo())
            {
                automatic_ = Axis::Auto;
                // Ignore the still-visible discarded viewport until the page moves.
                processed_ = true;
                preview_.reset();
                Show(L"已回撤，滚动到与预览末段重叠即可续接");
            }
            break;
        case Finish: {
            // A click can arrive before the next sampling timer. Never send input while finishing.
            Tick(true);
            if (!preview_)
            {
                Show(L"截图失败");
                return 0;
            }
            auto complete = std::move(done_);
            auto output = std::move(preview_);
            DestroyWindow(hwnd);
            complete(std::move(output));
            break;
        }
        }
        return 0;
    case WM_DISPLAYCHANGE:
        DestroyWindow(hwnd);
        return 0;
    case WM_NCDESTROY:
        KillTimer(hwnd, 1);
        window_ = nullptr;
        stitch_.reset();
        preview_.reset();
        pending_ = {};
        done_ = {};
        break;
    }
    return DefWindowProc(hwnd, msg, w, l);
}
} // namespace vofelo::long_capture
