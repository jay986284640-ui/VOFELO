#include <vofelo/capture/selection.hpp>
#include <windowsx.h>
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
    if (image_ && previous_)
        SelectObject(image_, previous_);
    if (pixels_)
        DeleteObject(pixels_);
    if (image_)
        DeleteDC(image_);
    image_ = nullptr;
    pixels_ = nullptr;
    previous_ = nullptr;
    dragging_ = false;
}
void Overlay::Cancel()
{
    if (window_)
        DestroyWindow(window_);
    Release();
}
bool Overlay::Start(RECT desktop, bool preselect, std::wstring hint, std::wstring error)
{
    if (Active())
        return false;
    hint_ = std::move(hint);
    error_ = std::move(error);
    width_ = desktop.right - desktop.left;
    height_ = desktop.bottom - desktop.top;
    if (width_ <= 0 || height_ <= 0 || static_cast<long long>(width_) * height_ > 128LL * 1024 * 1024)
        return false;
    auto module = GetModuleHandle(nullptr);
    WNDCLASS wc{};
    wc.lpszClassName = kClass;
    wc.hInstance = module;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wc.lpfnWndProc = Proc;
    if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    HDC screen = GetDC(nullptr);
    if (!screen)
        return false;
    image_ = CreateCompatibleDC(screen);
    pixels_ = CreateCompatibleBitmap(screen, width_, height_);
    if (image_ && pixels_)
        previous_ = SelectObject(image_, pixels_);
    BOOL ok = previous_ &&
              BitBlt(image_, 0, 0, width_, height_, screen, desktop.left, desktop.top, SRCCOPY | CAPTUREBLT);
    ReleaseDC(nullptr, screen);
    if (!ok)
    {
        Release();
        return false;
    }
    region_ = preselect ? RECT{0, 0, width_, height_} : RECT{};
    window_ = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, L"VOFELO Capture", WS_POPUP,
                             desktop.left, desktop.top, width_, height_, nullptr, nullptr, module, this);
    if (!window_)
    {
        Release();
        return false;
    }
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    SetFocus(window_);
    UpdateWindow(window_);
    return true;
}
void Overlay::Paint() const
{
    PAINTSTRUCT paint{};
    auto dc = BeginPaint(window_, &paint);
    BitBlt(dc, 0, 0, width_, height_, image_, 0, 0, SRCCOPY);
    if (!IsRectEmpty(&region_))
    {
        auto border = CreateSolidBrush(RGB(0, 175, 200));
        FrameRect(dc, &region_, border);
        DeleteObject(border);
    }
    POINT pointer{};
    GetCursorPos(&pointer);
    ScreenToClient(window_, &pointer);
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkColor(dc, RGB(0, 91, 105));
    SIZE extent{};
    GetTextExtentPoint32(dc, hint_.c_str(), static_cast<int>(hint_.size()), &extent);
    int x = std::clamp(static_cast<int>(pointer.x) + 14, 0,
                       std::max(0, width_ - static_cast<int>(extent.cx) - 15));
    int y = pointer.y + 44 < height_ ? pointer.y + 20 : pointer.y - 40;
    RECT box{x, y, x + extent.cx + 14, y + extent.cy + 8};
    ExtTextOut(dc, x + 7, y + 4, ETO_OPAQUE, &box, hint_.c_str(), static_cast<UINT>(hint_.size()), nullptr);
    EndPaint(window_, &paint);
}
Bitmap CopyRegion(HDC image, RECT region)
{
    int w = region.right - region.left, h = region.bottom - region.top;
    if (w <= 0 || h <= 0)
        return Bitmap(nullptr, DeleteObject);
    Bitmap bitmap(CreateCompatibleBitmap(image, w, h), DeleteObject);
    auto dest = CreateCompatibleDC(image);
    auto old = bitmap && dest ? SelectObject(dest, bitmap.get()) : nullptr;
    bool ok = old && BitBlt(dest, 0, 0, w, h, image, region.left, region.top, SRCCOPY);
    if (old)
        SelectObject(dest, old);
    if (dest)
        DeleteDC(dest);
    if (!ok)
        bitmap.reset();
    return bitmap;
}
bool Overlay::Copy() const
{
    auto bitmap = CopyRegion(image_, region_);
    if (bitmap && OpenClipboard(window_))
    {
        bool done = EmptyClipboard() && SetClipboardData(CF_BITMAP, bitmap.get());
        CloseClipboard();
        if (done)
        {
            bitmap.release();
            return true;
        }
    }
    return false;
}
void Overlay::Finish()
{
    if (IsRectEmpty(&region_))
        return;
    if (Copy())
        Cancel();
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
    case WM_KEYDOWN:
        if (w == VK_ESCAPE)
            self->Cancel();
        else if (w == VK_RETURN)
            self->Finish();
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_RBUTTONDOWN:
    case WM_CLOSE:
        self->Cancel();
        return 0;
    case WM_LBUTTONDOWN:
        self->dragging_ = true;
        self->anchor_ = cursor;
        SetCapture(hwnd);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
        if (self->dragging_)
        {
            self->region_ = Selection(self->anchor_, cursor, self->width_, self->height_);
            if (msg == WM_LBUTTONUP)
            {
                self->dragging_ = false;
                ReleaseCapture();
                self->Finish();
            }
        }
        if (self->window_)
            InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_CAPTURECHANGED:
        self->dragging_ = false;
        return 0;
    case WM_NCDESTROY:
        self->window_ = nullptr;
        self->Release();
        break;
    }
    return DefWindowProc(hwnd, msg, w, l);
}
} // namespace vofelo::capture
