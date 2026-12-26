#include <vofelo/controls/appearance.hpp>
#include <vofelo/controls/toolbar.hpp>
#include <vofelo/editor/toolbar.hpp>
#include <vofelo/imaging/image.hpp>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <uxtheme.h>

namespace
{
using namespace vofelo;
using controls::Icon;
void Require(bool ok, const char* why)
{
    if (!ok)
        throw std::runtime_error(why);
}
void CheckLayout(UINT dpi, SIZE available, bool floating)
{
    auto layout = editor::ArrangeToolbar(available, dpi, floating);
    auto size = layout.size;
    int maxSide = MulDiv(40, dpi, 96);
    Require(size.cx <= available.cx &&
                size.cy <= (floating ? available.cy : available.cy / 2 - MulDiv(6, dpi, 96)),
            "toolbar outside available space");
    for (size_t i = 0; i < layout.buttons.size(); ++i)
    {
        auto r = layout.buttons[i];
        int side = r.right - r.left;
        Require(side >= 40 && side <= maxSide && r.bottom - r.top == side, "button size");
        Require(r.left >= (floating ? MulDiv(24, dpi, 96) : 0) && r.top >= 0 && r.right <= size.cx &&
                    r.bottom <= size.cy,
                "button bounds");
        if (available.cx >= MulDiv(708, dpi, 96))
            Require(side == maxSide && r.top == layout.buttons[0].top, "unnecessary wrapping or scaling");
        for (size_t j = 0; j < i; ++j)
        {
            RECT overlap{};
            Require(!IntersectRect(&overlap, &r, &layout.buttons[j]), "button overlap");
        }
    }
}
struct Fixture
{
    HWND host = CreateWindow(L"STATIC", L"", WS_POPUP, 0, 0, 120, 120, nullptr, nullptr,
                             GetModuleHandle(nullptr), nullptr);
    HWND button = host ? CreateWindow(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 40, 40,
                                      host, nullptr, GetModuleHandle(nullptr), nullptr)
                       : nullptr;
    ~Fixture()
    {
        if (host)
            DestroyWindow(host);
    }
};
void CheckIcons(HWND button, UINT dpi, bool contrast)
{
    int side = MulDiv(40, dpi, 96);
    Require(MoveWindow(button, 0, 0, side, side, FALSE) != FALSE, "resize");
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = side;
    header.biHeight = -side;
    header.biPlanes = 1;
    header.biBitCount = 32;
    void* bits = nullptr;
    imaging::Bitmap bitmap(CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0), DeleteObject);
    imaging::View view(bitmap.get());
    auto dc = view.get();
    auto pixels = static_cast<DWORD*>(bits);
    Require(dc && pixels, "memory surface");
    auto sample = [&](int x, int y) {
        auto value = pixels[y * side + x];
        return RGB(GetBValue(value), GetGValue(value), GetRValue(value));
    };
    auto draw = [&](Icon icon, bool selected) {
        controls::ToolButton(button, icon, selected);
        std::fill_n(pixels, side * side, 0xff00ffu);
        SendMessage(button, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT | PRF_ERASEBKGND);
        GdiFlush();
        auto face = sample(side / 6, side / 2);
        int artwork = 0;
        for (int y = side / 4; y < side * 3 / 4; y++)
            for (int x = side / 4; x < side * 3 / 4; x++)
                if (sample(x, y) != face)
                    ++artwork;
        if (artwork < side / 2)
            std::fprintf(stderr, "icon %d at %u DPI, contrast %d, pixels %d\n", int(icon), dpi, contrast,
                         artwork);
        Require(artwork >= side / 2, "missing icon");
        return face;
    };
    for (int i = int(Icon::Swap); i <= int(Icon::TextFontSize); ++i)
        draw(Icon(i), false);
    auto normal = draw(Icon::Pen, false);
    auto active = draw(Icon::Pen, true);
    Require(normal != active, "selection invisible");
    if (contrast)
        Require(normal == GetSysColor(COLOR_BTNFACE) && active == GetSysColor(COLOR_HIGHLIGHT),
                "system colors");
    EnableWindow(button, FALSE);
    draw(Icon::ArrowUndo, false);
    EnableWindow(button, TRUE);
}
} // namespace
void CheckScale()
{
    Fixture fixture;
    Require(fixture.button != nullptr, "hidden controls");
    controls::ThemeWindow(fixture.host);
    controls::Toolbar(fixture.host);
    for (UINT dpi : {96u, 120u, 144u, 192u, 240u, 288u})
    {
        for (SIZE size :
             {SIZE{640, 340}, SIZE{700, 450}, SIZE{1280, 720}, SIZE{1920, 1080}, SIZE{3840, 2160}})
            for (bool floating : {false, true})
                CheckLayout(dpi, size, floating);
        for (int mode : {0, 1, 2})
        {
            bool contrast = mode == 2;
            controls::SetTheme(mode == 0 ? L"Light" : L"Dark", {contrast, false});
            if (contrast)
                SetWindowTheme(fixture.button, L"", L"");
            CheckIcons(fixture.button, dpi, contrast);
        }
        std::printf("PASS %u DPI, layout and icon rendering in light, dark and simulated high contrast\n",
                    dpi);
    }
}
