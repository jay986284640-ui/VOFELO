#include "shadow.hpp"
#include <vofelo/imaging/image.hpp>
#include <algorithm>
namespace vofelo::pin
{
Shadow::~Shadow()
{
    if (window_)
        DestroyWindow(window_);
}
void Shadow::Sync(HWND pin, bool visible, BYTE opacity)
{
    constexpr int pad = 10;
    RECT rect{};
    GetWindowRect(pin, &rect);
    SIZE size{rect.right - rect.left + 2 * pad, rect.bottom - rect.top + 2 * pad};
    // A decorative surface must not double the memory cost of a very large pin.
    if (!visible || !IsWindowVisible(pin) || size_t(size.cx) * size.cy > 10000000)
    {
        if (window_)
            ShowWindow(window_, SW_HIDE);
        return;
    }
    if (!window_)
        window_ =
            CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_LAYERED, L"STATIC",
                           L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
    if (!window_)
        return;
    POINT pos{rect.left - pad, rect.top - pad};
    if (size.cx != size_.cx || size.cy != size_.cy || alpha_ != opacity)
    {
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), size.cx, -size.cy, 1, 32, BI_RGB};
        void* bits = nullptr;
        imaging::Bitmap surface(CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0),
                                DeleteObject);
        if (!surface)
        {
            ShowWindow(window_, SW_HIDE);
            return;
        }
        auto pixels = static_cast<DWORD*>(bits);
        std::fill_n(pixels, size_t(size.cx) * size.cy, 0u);
        for (int y = 0; y < size.cy; ++y)
        {
            int dy = std::max<int>({0, pad - y, y - int(size.cy) + pad + 1});
            for (int x = 0; x < size.cx; ++x)
            {
                if (!dy && x == pad)
                    x = size.cx - pad;
                int dx = std::max<int>({0, pad - x, x - int(size.cx) + pad + 1});
                int falloff = std::max(0, pad * pad - dx * dx - dy * dy);
                pixels[size_t(y) * size.cx + x] = DWORD(falloff * falloff / 125) << 24;
            }
        }
        imaging::View view(surface.get());
        POINT origin{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA};
        if (!UpdateLayeredWindow(window_, nullptr, &pos, &size, view.get(), &origin, 0, &blend, ULW_ALPHA))
        {
            ShowWindow(window_, SW_HIDE);
            return;
        }
        size_ = size;
        alpha_ = opacity;
    }
    SetWindowPos(window_, pin, pos.x, pos.y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_SHOWWINDOW);
}
} // namespace vofelo::pin
