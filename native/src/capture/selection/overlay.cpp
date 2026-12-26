#include <vofelo/controls/toolbar.hpp>
#include <vofelo/controls/appearance.hpp>
#include <vofelo/capture/selection.hpp>
#include <windowsx.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <utility>
namespace vofelo::capture
{
namespace
{
constexpr auto kClass = L"VOFELO.Native.Selection";
}
Overlay::~Overlay()
{
    Cancel();
}
void Overlay::Release()
{
    if (cursor_)
        DestroyCursor(cursor_);
    cursor_ = nullptr;
    cursorVisible_ = false;
    if (image_ && previous_ && previous_ != HGDI_ERROR)
        SelectObject(image_, previous_);
    if (pixels_)
        DeleteObject(pixels_);
    if (image_)
        DeleteDC(image_);
    image_ = nullptr;
    pixels_ = nullptr;
    previous_ = nullptr;
    dragging_ = false;
    draggingGrip_ = false;
    windows_.clear();
    recommended_ = {};
    guideAvoid_ = {};
    guideAbove_ = false;
}
void Overlay::Cancel()
{
    if (window_)
        DestroyWindow(window_);
    Release();
}
bool Overlay::Start(RECT desktop, bool preselect, std::wstring hint, std::wstring error, Completed completed)
{
    failure_ = ERROR_SUCCESS;
    failureStage_ = L"none";
    if (Active())
    {
        failureStage_ = L"already-active";
        failure_ = ERROR_BUSY;
        return false;
    }
    hint_ = std::move(hint);
    error_ = std::move(error);
    completed_ = std::move(completed);
    width_ = desktop.right - desktop.left;
    height_ = desktop.bottom - desktop.top;
    if (width_ <= 0 || height_ <= 0 || static_cast<long long>(width_) * height_ > 128LL * 1024 * 1024)
    {
        failureStage_ = L"bounds";
        failure_ = ERROR_INVALID_PARAMETER;
        return false;
    }
    auto module = GetModuleHandle(nullptr);
    WNDCLASS wc{};
    wc.lpszClassName = kClass;
    wc.hInstance = module;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wc.lpfnWndProc = Proc;
    if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        failureStage_ = L"register-class";
        failure_ = GetLastError();
        return false;
    }
    Snapshot();
    HDC screen = GetDC(nullptr);
    if (!screen)
    {
        failureStage_ = L"screen-dc";
        failure_ = GetLastError();
        return false;
    }
    image_ = CreateCompatibleDC(screen);
    if (!image_)
    {
        failureStage_ = L"memory-dc";
        failure_ = GetLastError();
        ReleaseDC(nullptr, screen);
        return false;
    }
    pixels_ = CreateCompatibleBitmap(screen, width_, height_);
    if (!pixels_)
    {
        failureStage_ = L"bitmap";
        failure_ = GetLastError();
        ReleaseDC(nullptr, screen);
        Release();
        return false;
    }
    previous_ = SelectObject(image_, pixels_);
    if (!previous_ || previous_ == HGDI_ERROR)
    {
        failureStage_ = L"select-bitmap";
        failure_ = GetLastError();
        ReleaseDC(nullptr, screen);
        Release();
        return false;
    }
    SetLastError(ERROR_SUCCESS);
    BOOL ok = BitBlt(image_, 0, 0, width_, height_, screen, desktop.left, desktop.top, SRCCOPY | CAPTUREBLT);
    failure_ = ok ? ERROR_SUCCESS : GetLastError();
    ReleaseDC(nullptr, screen);
    if (!ok)
    {
        failureStage_ = L"capture-blit";
        Release();
        return false;
    }
    CURSORINFO pointer{sizeof(CURSORINFO)};
    ICONINFO icon{};
    if (GetCursorInfo(&pointer) && (pointer.flags & CURSOR_SHOWING) && GetIconInfo(pointer.hCursor, &icon))
    {
        cursor_ = CopyCursor(pointer.hCursor);
        hotspot_ = {pointer.ptScreenPos.x - desktop.left - LONG(icon.xHotspot),
                    pointer.ptScreenPos.y - desktop.top - LONG(icon.yHotspot)};
        if (icon.hbmColor)
            DeleteObject(icon.hbmColor);
        if (icon.hbmMask)
            DeleteObject(icon.hbmMask);
    }
    region_ = preselect ? RECT{0, 0, width_, height_} : RECT{};
    window_ = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, L"VOFELO Capture",
                             WS_POPUP | WS_CLIPCHILDREN, desktop.left, desktop.top, width_, height_, nullptr,
                             nullptr, module, this);
    if (!window_)
    {
        failureStage_ = L"overlay-window";
        failure_ = GetLastError();
        Release();
        return false;
    }
    POINT point{};
    GetCursorPos(&point);
    ScreenToClient(window_, &point);
    recommended_ = WindowAt(point, false);
    Toolbar();
    if (text)
        controls::Toolbar(window_, false,
                          {{801, annotate ? nullptr : L"Enter"},
                           {802, L"Ctrl+C"},
                           {803, L"Esc"},
                           {804, L"L"},
                           {805, L"G"}});
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    SetFocus(window_);
    UpdateWindow(window_);
    return true;
}
LRESULT CALLBACK Overlay::GripProc(HWND grip, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
{
    auto self = reinterpret_cast<Overlay*>(data);
    switch (msg)
    {
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        auto dc = BeginPaint(grip, &paint);
        RECT r{};
        GetClientRect(grip, &r);
        controls::DrawGrip(dc, r, r.right);
        EndPaint(grip, &paint);
        return 0;
    }
    case WM_SETCURSOR:
        SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
        return TRUE;
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:
        SetFocus(self->window_);
        self->gripOrigin_ = {};
        MapWindowPoints(grip, self->window_, &self->gripOrigin_, 1);
        self->gripOffset_ = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        SetCapture(grip);
        self->draggingGrip_ = GetCapture() == grip;
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
        if (self->draggingGrip_)
        {
            POINT p{GET_X_LPARAM(l) - self->gripOffset_.x, GET_Y_LPARAM(l) - self->gripOffset_.y};
            MapWindowPoints(grip, self->window_, &p, 1);
            self->Toolbar(&p);
            if (msg == WM_LBUTTONUP)
            {
                self->draggingGrip_ = false;
                ReleaseCapture();
            }
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (self->draggingGrip_)
        {
            self->draggingGrip_ = false;
            self->Toolbar(&self->gripOrigin_);
        }
        return 0;
    case WM_NCDESTROY:
        RemoveWindowSubclass(grip, GripProc, id);
        break;
    }
    return DefSubclassProc(grip, msg, w, l);
}
void Overlay::Toolbar(const POINT* origin)
{
    if (!text)
        return;
    const wchar_t* labels[] = {annotate ? L"标注"
                               : scroll ? L"编辑"
                                        : L"文字识别",
                               L"复制", L"取消", L"长截图", L"区域录制"};
    int count = scroll && record ? 5 : 3;
    UINT dpi = 96;
    auto monitor = Monitor({region_.right - 1, region_.bottom - 1}, &dpi);
    using controls::Icon;
    const Icon symbols[] = {annotate || scroll ? Icon::Edit : Icon::ScanText, Icon::Copy, Icon::Dismiss,
                            Icon::Camera, Icon::Record};
    int height = MulDiv(40, dpi, 96), width = height;
    int gripWidth = std::min<int>(MulDiv(24, dpi, 96), (monitor.right - monitor.left) / (count + 1));
    width = std::min<int>(width, (monitor.right - monitor.left - gripWidth) / count);
    int total = gripWidth + width * count;
    int x = std::clamp<int>(origin ? origin->x : region_.right - total, monitor.left, monitor.right - total);
    int y = region_.bottom + 10;
    if (y + height > monitor.bottom)
        y = region_.top - height - 10;
    if (y < monitor.top)
        y = monitor.bottom - height - 12;
    height = std::min<int>(height, monitor.bottom - monitor.top);
    y = std::clamp<int>(origin ? origin->y : y, monitor.top, monitor.bottom - height);
    bool show = !dragging_ && !IsRectEmpty(&region_);
    auto grip = GetDlgItem(window_, 806);
    if (!grip)
    {
        grip = CreateWindowEx(0, L"STATIC", text(L"拖动截图工具栏").c_str(), WS_CHILD | SS_NOTIFY, 0, 0, 0, 0,
                              window_, reinterpret_cast<HMENU>(806), GetModuleHandle(nullptr), nullptr);
        SetWindowSubclass(grip, GripProc, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    if (show)
        SetWindowPos(grip, nullptr, x, y, gripWidth, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    else
        ShowWindow(grip, SW_HIDE);
    x += gripWidth;
    for (int i = 0; i < count; ++i)
    {
        auto control = GetDlgItem(window_, 801 + i);
        if (!control)
        {
            control =
                CreateWindowEx(0, L"BUTTON", text(labels[i]).c_str(), WS_CHILD | WS_TABSTOP | BS_MULTILINE, 0,
                               0, width, height, window_, reinterpret_cast<HMENU>(INT_PTR(801 + i)),
                               GetModuleHandle(nullptr), nullptr);
            controls::ToolButton(control, symbols[i]);
            SendMessage(control, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), 0);
        }
        if (show)
            SetWindowPos(control, nullptr, x + i * width, y, width, height,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        else
            ShowWindow(control, SW_HIDE);
    }
}
bool Overlay::Filter(const MSG& message)
{
    if (!window_ || message.message != WM_KEYDOWN || dragging_ || draggingGrip_)
        return false;
    bool canvas = message.hwnd == window_;
    if (!canvas && GetParent(message.hwnd) != window_)
        return false;
    int current = canvas ? 0 : GetDlgCtrlID(message.hwnd) - 800;
    if (!canvas && (current < 1 || current > 5))
        return false;
    if (message.wParam == VK_TAB && !IsRectEmpty(&region_))
    {
        int step = GetKeyState(VK_SHIFT) < 0 ? 5 : 1;
        // The selection and the visible buttons form one cycle. OCR has only three actions.
        for (int i = 0; i < 6; ++i)
        {
            current = (current + step) % 6;
            auto target = current ? GetDlgItem(window_, 800 + current) : window_;
            if (target && IsWindowVisible(target) && IsWindowEnabled(target))
            {
                SetFocus(target);
                break;
            }
        }
        return true;
    }
    if (canvas || message.wParam == VK_SPACE)
        return false;
    if (message.wParam == VK_RETURN)
    {
        if (!(message.lParam & (1L << 30)) && IsWindowVisible(message.hwnd) && IsWindowEnabled(message.hwnd))
            SendMessage(message.hwnd, BM_CLICK, 0, 0);
    }
    else if (message.wParam == VK_ESCAPE)
        SetFocus(window_);
    else
        SendMessage(window_, WM_KEYDOWN, message.wParam, message.lParam);
    return true;
}
void Overlay::CopyAndClose()
{
    auto pixels = Selected();
    if (!imaging::Copy(window_, pixels))
    {
        MessageBox(window_, error_.c_str(), L"VOFELO", MB_ICONWARNING);
        return;
    }
    auto regions = copied ? CropWindows() : std::vector<RECT>{};
    Cancel();
    if (copied)
        copied(std::move(pixels), std::move(regions));
}
void Overlay::Paint()
{
    PAINTSTRUCT paint{};
    auto dc = BeginPaint(window_, &paint);
    BitBlt(dc, 0, 0, width_, height_, image_, 0, 0, SRCCOPY);
    if (cursor_ && cursorVisible_)
        DrawIconEx(dc, hotspot_.x, hotspot_.y, cursor_, 0, 0, 0, nullptr, DI_NORMAL);
    if (IsRectEmpty(&region_) && !dragging_)
        DrawFocusRect(dc, &recommended_);
    if (!IsRectEmpty(&region_))
    {
        auto border = CreateSolidBrush(RGB(0, 175, 200));
        FrameRect(dc, &region_, border);
        for (auto x : {region_.left, (region_.left + region_.right) / 2, region_.right})
            for (auto y : {region_.top, (region_.top + region_.bottom) / 2, region_.bottom})
            {
                if (x != region_.left && x != region_.right && y != region_.top && y != region_.bottom)
                    continue;
                RECT grip{x - 3, y - 3, x + 4, y + 4};
                FillRect(dc, &grip, border);
            }
        DeleteObject(border);
    }
    POINT pointer{};
    GetCursorPos(&pointer);
    ScreenToClient(window_, &pointer);
    Guide(dc, pointer);
    EndPaint(window_, &paint);
}
Bitmap Overlay::Selected() const
{
    auto result = CopyRegion(image_, region_);
    if (result && cursor_ && cursorVisible_)
    {
        HDC dc = CreateCompatibleDC(image_);
        auto old = dc ? SelectObject(dc, result.get()) : nullptr;
        if (!old || !DrawIconEx(dc, hotspot_.x - region_.left, hotspot_.y - region_.top, cursor_, 0, 0, 0,
                                nullptr, DI_NORMAL))
        {
            if (old)
                SelectObject(dc, old);
            if (dc)
                DeleteDC(dc);
            return Bitmap(nullptr, DeleteObject);
        }
        SelectObject(dc, old);
        DeleteDC(dc);
    }
    return result;
}
int Overlay::Edges(POINT p) const
{
    RECT box = region_;
    InflateRect(&box, 5, 5);
    if (IsRectEmpty(&region_) || !PtInRect(&box, p))
        return 0;
    return (abs(p.x - region_.left) <= 4    ? 1
            : abs(p.x - region_.right) <= 4 ? 2
                                            : 0) |
           (abs(p.y - region_.top) <= 4      ? 4
            : abs(p.y - region_.bottom) <= 4 ? 8
                                             : 0);
}
void Overlay::Move(int dx, int dy)
{
    OffsetRect(&region_, std::clamp<LONG>(dx, -region_.left, width_ - region_.right),
               std::clamp<LONG>(dy, -region_.top, height_ - region_.bottom));
}
void Overlay::Snapshot()
{
    // Keep the Z order and visible frame of each window at the instant the desktop freezes.
    windows_.clear();
    EnumWindows(
        [](HWND h, LPARAM data) -> BOOL {
            if (!IsWindowVisible(h) || IsIconic(h))
                return TRUE;
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
                return TRUE;
            RECT rect{};
            if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))) &&
                !GetWindowRect(h, &rect))
                return TRUE;
            if (!IsRectEmpty(&rect))
                reinterpret_cast<Overlay*>(data)->windows_.push_back(rect);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(this));
}
RECT Overlay::Monitor(POINT client, UINT* dpi) const
{
    client.x = std::clamp<LONG>(client.x, 0, width_ - 1);
    client.y = std::clamp<LONG>(client.y, 0, height_ - 1);
    ClientToScreen(window_, &client);
    auto display = MonitorFromPoint(client, MONITOR_DEFAULTTONEAREST);
    if (dpi)
    {
        UINT y = 0;
        if (FAILED(GetDpiForMonitor(display, MDT_EFFECTIVE_DPI, dpi, &y)))
            *dpi = GetDpiForWindow(window_);
    }
    RECT desktop{0, 0, width_, height_}, visible{};
    MONITORINFO info{sizeof(info)};
    if (GetMonitorInfo(display, &info))
    {
        MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&info.rcMonitor), 2);
        if (IntersectRect(&visible, &desktop, &info.rcMonitor))
            return visible;
    }
    return desktop;
}
RECT Overlay::WindowAt(POINT point, bool screen) const
{
    auto monitor = Monitor(point);
    if (!screen)
    {
        ClientToScreen(window_, &point);
        for (auto frame : windows_)
            if (PtInRect(&frame, point))
            {
                MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&frame), 2);
                RECT result{};
                if (IntersectRect(&result, &frame, &monitor))
                    return result;
            }
    }
    return monitor;
}
std::vector<RECT> Overlay::CropWindows() const
{
    std::vector<RECT> regions;
    for (auto frame : windows_)
    {
        MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&frame), 2);
        RECT visible{};
        if (IntersectRect(&visible, &region_, &frame))
        {
            OffsetRect(&visible, -region_.left, -region_.top);
            regions.push_back(visible);
        }
    }
    return regions;
}
void Overlay::Finish(bool inPlace)
{
    if (IsRectEmpty(&region_))
        return;
    auto bitmap = Selected();
    if (bitmap)
    {
        auto regions = CropWindows();
        auto completed = std::move(completed_);
        auto inlineEditor = std::move(annotate);
        auto area = region_;
        MapWindowPoints(window_, nullptr, reinterpret_cast<POINT*>(&area), 2);
        if (window_)
            DestroyWindow(window_);
        if (inPlace && inlineEditor)
            inlineEditor(std::move(bitmap), std::move(regions), area);
        else if (completed)
            completed(std::move(bitmap), std::move(regions));
    }
    else
        MessageBox(window_, error_.c_str(), L"VOFELO", MB_ICONWARNING);
}
LRESULT CALLBACK Overlay::Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_NCCREATE)
    {
        auto self = static_cast<Overlay*>(reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams);
        self->window_ = hwnd;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto self = reinterpret_cast<Overlay*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (!self)
        return DefWindowProc(hwnd, msg, w, l);
    POINT cursor{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        self->Paint();
        return 0;
    case WM_CONTEXTMENU:
        return 0;
    case WM_COMMAND: {
        if (HIWORD(w) != BN_CLICKED)
            return 0;
        SetFocus(hwnd);
        switch (LOWORD(w))
        {
        case 801:
            self->Finish(true);
            break;
        case 802:
            self->CopyAndClose();
            break;
        case 803:
            self->Cancel();
            break;
        case 804:
        case 805:
            SendMessage(hwnd, WM_KEYDOWN, LOWORD(w) == 804 ? 'L' : 'G', 0);
            break;
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (self->draggingGrip_)
        {
            if (w == VK_ESCAPE)
                ReleaseCapture();
            return 0;
        }
        auto before = self->region_;
        if (w != VK_ESCAPE &&
            (GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_SHIFT) < 0 || GetKeyState(VK_MENU) < 0))
        {
            if (w == 'C' && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) >= 0 &&
                GetKeyState(VK_MENU) >= 0 && !self->dragging_ && !IsRectEmpty(&self->region_))
                self->CopyAndClose();
            return 0;
        }
        if (((w == 'L' && self->scroll) || (w == 'G' && self->record)) && !self->dragging_ &&
            !IsRectEmpty(&self->region_))
        {
            RECT area = self->region_;
            MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&area), 2);
            MONITORINFO info{sizeof(info)};
            RECT available{};
            if (!GetMonitorInfo(MonitorFromRect(&area, MONITOR_DEFAULTTONULL), &info) ||
                !IntersectRect(&available, &area, &info.rcMonitor) || !EqualRect(&area, &available))
            {
                MessageBox(hwnd, self->text(L"截长图和录制需要单屏选区").c_str(), L"VOFELO",
                           MB_ICONINFORMATION);
                return 0;
            }
            self->Cancel();
            (w == 'L' ? self->scroll : self->record)(area);
            return 0;
        }
        if (w == VK_ESCAPE && self->dragging_ && !IsRectEmpty(&self->moveOriginal_))
        {
            self->region_ = self->moveOriginal_;
            ReleaseCapture();
        }
        else if (w == VK_ESCAPE)
        {
            self->Cancel();
            return 0;
        }
        else if (self->dragging_)
            return 0;
        else if (w == VK_RETURN)
        {
            self->Finish();
            return 0;
        }
        else if ((w == VK_OEM_COMMA || w == VK_OEM_PERIOD) && self->browse)
        {
            self->browse();
            return 0;
        }
        else if (w == VK_OEM_3)
            self->cursorVisible_ = !self->cursorVisible_;
        else if (w == VK_F11 || w == 'F')
        {
            POINT p{};
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            self->region_ = self->WindowAt(p, true);
        }
        else if (w == 'W' || w == 'A' || w == 'S' || w == 'D')
        {
            POINT p{};
            GetCursorPos(&p);
            MONITORINFO info{sizeof(info)};
            if (GetMonitorInfo(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &info))
                SetCursorPos(
                    std::clamp(p.x + (w == 'D') - (w == 'A'), info.rcMonitor.left, info.rcMonitor.right - 1),
                    std::clamp(p.y + (w == 'S') - (w == 'W'), info.rcMonitor.top, info.rcMonitor.bottom - 1));
        }
        else if (!IsRectEmpty(&self->region_))
            self->Move((w == VK_RIGHT) - (w == VK_LEFT), (w == VK_DOWN) - (w == VK_UP));
        if (!EqualRect(&before, &self->region_))
            self->Toolbar();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_RBUTTONDOWN:
    case WM_CLOSE:
        self->Cancel();
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        self->dragging_ = true;
        self->moveOriginal_ = self->region_;
        self->moveStart_ = cursor;
        self->edges_ = self->Edges(cursor);
        self->moving_ = !self->edges_ && PtInRect(&self->region_, cursor) &&
                        !(self->region_.right - self->region_.left == self->width_ &&
                          self->region_.bottom - self->region_.top == self->height_);
        self->anchor_ = cursor;
        if (!self->moving_ && !self->edges_)
            self->region_ = {};
        self->Toolbar();
        InvalidateRect(hwnd, nullptr, FALSE);
        SetCapture(hwnd);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
        if (self->dragging_)
        {
            auto r = self->moveOriginal_;
            if (self->moving_)
            {
                self->region_ = r;
                self->Move(cursor.x - self->moveStart_.x, cursor.y - self->moveStart_.y);
            }
            else if (self->edges_)
            {
                if (self->edges_ & 1)
                    r.left = cursor.x;
                if (self->edges_ & 2)
                    r.right = cursor.x;
                if (self->edges_ & 4)
                    r.top = cursor.y;
                if (self->edges_ & 8)
                    r.bottom = cursor.y;
                self->region_ = Selection({r.left, r.top}, {r.right, r.bottom}, self->width_, self->height_);
            }
            else if (msg == WM_LBUTTONUP && cursor.x == self->anchor_.x && cursor.y == self->anchor_.y)
                self->region_ = self->WindowAt(cursor, false);
            else
                self->region_ = Selection(self->anchor_, cursor, self->width_, self->height_);
            if (msg == WM_LBUTTONUP)
            {
                self->dragging_ = false;
                self->moving_ = false;
                ReleaseCapture();
                self->Toolbar();
            }
        }
        else if (msg == WM_MOUSEMOVE)
        {
            if (!IsRectEmpty(&self->region_))
                return 0;
            auto next = self->WindowAt(cursor, false);
            if (EqualRect(&next, &self->recommended_) &&
                self->guideAbove_ == (PtInRect(&self->guideAvoid_, cursor) != FALSE))
                return 0;
            self->recommended_ = next;
        }
        if (self->window_)
            InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_CAPTURECHANGED:
        if (self->dragging_)
        {
            self->region_ = self->moveOriginal_;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        self->dragging_ = false;
        self->Toolbar();
        return 0;
    case WM_NCDESTROY:
        self->window_ = nullptr;
        self->Release();
        break;
    }
    return DefWindowProc(hwnd, msg, w, l);
}
} // namespace vofelo::capture
