#include <vofelo/pin/window.hpp>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include "shadow.hpp"
namespace vofelo::pin
{
namespace
{
constexpr auto kClass = L"VOFELO.Native.Pin";
} // namespace
struct Windows::Pin
{
    Windows& owner;
    imaging::Image pixels;
    imaging::Text text;
    std::function<void(imaging::Image)> recognize;
    int width, height;
    double scale = 1;
    BYTE alpha = 255;
    bool border = true, top = true, badge = false;
    POINT drag{};
    Shadow shadow{};
    POINT Center(HWND hwnd)
    {
        RECT r{};
        GetWindowRect(hwnd, &r);
        return {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    }
    void Zoom(HWND hwnd, POINT p, double next)
    {
        RECT rect{};
        GetWindowRect(hwnd, &rect);
        if (IsRectEmpty(&rect))
            return;
        double maximum = std::min(8., 32000. / std::max(width, height));
        double minimum = std::min({scale, 1., std::max(40. / width, 40. / height), maximum});
        if ((next < 1 && scale > 1) || (next > 1 && scale < 1))
            next = 1;
        next = std::clamp(next, minimum, maximum);
        int w = std::max(1, int(std::round(width * next))), h = std::max(1, int(std::round(height * next)));
        int x = p.x - MulDiv(p.x - rect.left, w, rect.right - rect.left),
            y = p.y - MulDiv(p.y - rect.top, h, rect.bottom - rect.top);
        SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER);
        scale = next;
        badge = SetTimer(hwnd, 1, 850, nullptr) != 0;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    void Menu(HWND hwnd, POINT point)
    {
        auto menu = CreatePopupMenu();
        AppendMenu(menu, MF_STRING, 5, (text(L"复制图片") + L"\tCtrl+C").c_str());
        AppendMenu(menu, MF_STRING | (top ? MF_CHECKED : 0), 6, text(L"保持置顶").c_str());
        AppendMenu(menu, MF_STRING, 1, text(L"编辑").c_str());
        AppendMenu(menu, MF_STRING, 2, (text(L"恢复原始大小") + L"\tCtrl+0").c_str());
        AppendMenu(menu, MF_STRING | (border ? MF_CHECKED : 0), 3, text(L"显示边框和阴影").c_str());
        auto opacity = CreatePopupMenu();
        for (int i : {25, 50, 75, 100})
            AppendMenu(opacity, MF_STRING | (alpha == 255 * i / 100 ? MF_CHECKED : 0), i,
                       (std::to_wstring(i) + L"%").c_str());
        AppendMenu(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(opacity), text(L"透明度").c_str());
        AppendMenu(menu, MF_STRING, 4, (text(L"关闭") + L"\tEsc").c_str());
        int id = TrackPopupMenu(menu, TPM_RETURNCMD, point.x, point.y, 0, hwnd, nullptr);
        DestroyMenu(menu);
        if (id && IsWindow(hwnd))
            SendMessage(hwnd, WM_COMMAND, id, MAKELPARAM(point.x, point.y));
    }
    void Command(HWND hwnd, int id, POINT point)
    {
        if (id == 1)
            owner.Edit(hwnd, *this);
        if (id == 5)
        {
            imaging::Bitmap copy(
                static_cast<HBITMAP>(CopyImage(pixels.get(), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION)),
                DeleteObject);
            if (!copy || !imaging::Copy(hwnd, copy))
                MessageBox(hwnd, text(L"无法复制图像").c_str(), L"VOFELO", MB_ICONWARNING);
        }
        if (id == 6)
        {
            top = !top;
            SetWindowPos(hwnd, top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        if (id == 2)
            Zoom(hwnd, point, 1);
        if (id == 3)
        {
            border = !border;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (id == 4)
            PostMessage(hwnd, WM_CLOSE, 0, 0);
        if (id >= 25 && id <= 100 && id % 25 == 0)
        {
            alpha = BYTE(255 * id / 100);
            SetLayeredWindowAttributes(hwnd, 0, alpha, LWA_ALPHA);
        }
        if (id == 3 || id == 6 || id >= 25)
            shadow.Sync(hwnd, border, alpha);
    }
    LRESULT Message(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
    {
        switch (msg)
        {
        case WM_COMMAND:
            Command(hwnd, LOWORD(w), l ? POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)} : Center(hwnd));
            return 0;
        case WM_GETMINMAXINFO:
            reinterpret_cast<MINMAXINFO*>(l)->ptMaxTrackSize = {32000, 32000};
            return 0;
        case WM_WINDOWPOSCHANGED:
            shadow.Sync(hwnd, border, alpha);
            break;
        case WM_TIMER:
            KillTimer(hwnd, 1);
            badge = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT r{};
            GetClientRect(hwnd, &r);
            imaging::View view(pixels.get());
            SetStretchBltMode(dc, HALFTONE);
            StretchBlt(dc, 0, 0, r.right, r.bottom, view.get(), 0, 0, width, height, SRCCOPY);
            if (border)
                DrawEdge(dc, &r, EDGE_RAISED, BF_RECT);
            if (badge)
            {
                auto percent = std::to_wstring(int(std::round(100 * scale))) + L"%";
                SetTextColor(dc, RGB(255, 255, 255));
                SetBkColor(dc, RGB(30, 30, 30));
                TextOut(dc, 5, 5, percent.c_str(), int(percent.size()));
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDBLCLK:
            owner.Edit(hwnd, *this, true);
            return 0;
        case WM_LBUTTONDOWN:
            drag = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            SetCapture(hwnd);
            return 0;
        case WM_MOUSEMOVE:
            if (GetCapture() == hwnd)
            {
                POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                ClientToScreen(hwnd, &p);
                SetWindowPos(hwnd, nullptr, p.x - drag.x, p.y - drag.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            }
            return 0;
        case WM_LBUTTONUP:
        case WM_CANCELMODE:
            if (GetCapture() == hwnd)
                ReleaseCapture();
            return 0;
        case WM_CONTEXTMENU:
            Menu(hwnd, l == -1 ? Center(hwnd) : POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            return 0;
        case WM_RBUTTONUP: {
            POINT p{};
            GetCursorPos(&p);
            Menu(hwnd, p);
            return 0;
        }
        case WM_MOUSEWHEEL:
            Zoom(hwnd, {GET_X_LPARAM(l), GET_Y_LPARAM(l)},
                 scale * std::pow(1.1, double(GET_WHEEL_DELTA_WPARAM(w)) / WHEEL_DELTA));
            return 0;
        case WM_KEYDOWN: {
            if ((GetKeyState(VK_CONTROL) & 0x8000) && (w == '0' || w == 'C'))
            {
                Command(hwnd, w == '0' ? 2 : 5, Center(hwnd));
                return 0;
            }
            if (w == VK_ESCAPE)
            {
                PostMessage(hwnd, WM_CLOSE, 0, 0);
                return 0;
            }
            if (w < VK_LEFT || w > VK_DOWN)
                break;
            RECT r{};
            GetWindowRect(hwnd, &r);
            SetWindowPos(hwnd, nullptr, r.left + (w == VK_RIGHT) - (w == VK_LEFT),
                         r.top + (w == VK_DOWN) - (w == VK_UP), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
            return 0;
        }
        }
        return DefWindowProc(hwnd, msg, w, l);
    }
};
Windows::~Windows()
{
    editing_ = nullptr;
    while (!windows_.empty())
    {
        auto hwnd = windows_.back();
        windows_.pop_back();
        DestroyWindow(hwnd);
    }
}
void Windows::Restore()
{
    if (editing_)
    {
        auto hwnd = editing_;
        editing_ = nullptr;
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
    }
}
void Windows::Edit(HWND hwnd, Pin& pin, bool inPlace)
{
    if (editor_.Active())
    {
        MessageBox(hwnd, pin.text(L"请先完成当前贴图编辑").c_str(), L"VOFELO", MB_ICONWARNING);
        return;
    }
    auto update = [this](imaging::Image result) {
        if (!editing_)
            return;
        auto current = reinterpret_cast<Pin*>(GetWindowLongPtr(editing_, GWLP_USERDATA));
        BITMAP info{};
        if (!current || !GetObject(result.get(), sizeof(info), &info))
            return;
        current->pixels = std::move(result);
        current->width = info.bmWidth;
        current->height = info.bmHeight;
        current->Zoom(editing_, current->Center(editing_), current->scale);
    };
    RECT anchor{};
    if (inPlace)
    {
        GetWindowRect(hwnd, &anchor);
        MONITORINFO info{sizeof(info)};
        RECT visible{};
        if (!GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info) ||
            !IntersectRect(&visible, &info.rcMonitor, &anchor) || !EqualRect(&visible, &anchor))
            anchor = {};
    }
    if (!editor_.Open(std::make_shared<annotation::Document>(pin.pixels),
                      {pin.text, update, {}, pin.recognize, [this] { Restore(); }}, anchor))
    {
        MessageBox(hwnd, pin.text(L"贴图操作失败").c_str(), L"VOFELO", MB_ICONWARNING);
        return;
    }
    editing_ = hwnd;
    ShowWindow(hwnd, SW_HIDE);
}
LRESULT CALLBACK Windows::Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    auto pin = reinterpret_cast<Pin*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (msg == WM_NCDESTROY)
    {
        SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
        if (pin)
        {
            if (pin->owner.editing_ == hwnd)
                pin->owner.editing_ = nullptr;
            std::erase(pin->owner.windows_, hwnd);
            delete pin;
        }
        pin = nullptr;
    }
    try
    {
        return pin ? pin->Message(hwnd, msg, w, l) : DefWindowProc(hwnd, msg, w, l);
    }
    catch (...)
    {
        MessageBox(hwnd, L"VOFELO", L"VOFELO", MB_ICONWARNING);
        return 0;
    }
}
bool Windows::Open(imaging::Image image, imaging::Text text, std::function<void(imaging::Image)> recognize)
{
    BITMAP b{};
    if (!GetObject(image.get(), sizeof(b), &b))
        return false;
    WNDCLASS wc{};
    wc.style = CS_DBLCLKS;
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpfnWndProc = Proc;
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursor(nullptr, IDC_SIZEALL);
    if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    POINT p{};
    GetCursorPos(&p);
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfo(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi))
        return false;
    auto r = mi.rcWork;
    double scale =
        std::min({1., .75 * (r.right - r.left) / b.bmWidth, .75 * (r.bottom - r.top) / b.bmHeight});
    windows_.reserve(windows_.size() + 1);
    std::unique_ptr<Pin> pin(new Pin{*this, image, text, std::move(recognize), b.bmWidth, b.bmHeight, scale});
    int w = std::max(1, int(scale * b.bmWidth)), h = std::max(1, int(scale * b.bmHeight));
    HWND hwnd = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, kClass,
                               text(L"贴图置顶").c_str(), WS_POPUP, (r.left + r.right - w) / 2,
                               (r.top + r.bottom - h) / 2, w, h, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd)
        return false;
    windows_.push_back(hwnd);
    SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pin.release()));
    SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    ShowWindow(hwnd, SW_SHOW);
    return true;
}
} // namespace vofelo::pin
