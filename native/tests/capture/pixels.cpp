#include <vofelo/capture/selection.hpp>
#include <cstdio>

int main()
{
    using namespace vofelo::capture;
    auto dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return 1;
    Bitmap source(CreateBitmap(12, 8, 1, 32, nullptr), DeleteObject);
    auto previous = SelectObject(dc, source.get());
    constexpr auto first = RGB(240, 160, 30);
    constexpr auto last = RGB(33, 99, 222);
    SetPixel(dc, 2, 1, first);
    SetPixel(dc, 9, 5, last);
    auto pixels = CopyRegion(dc, Selection({10, 6}, {2, 1}, 12, 8));
    bool ok = !CopyRegion(dc, {}) && pixels;
    if (ok)
    {
        SelectObject(dc, pixels.get());
        BITMAP info{};
        ok = GetObject(pixels.get(), sizeof(info), &info) && info.bmWidth == 8 && info.bmHeight == 5 &&
             GetPixel(dc, 0, 0) == first && GetPixel(dc, 7, 4) == last;
    }
    SelectObject(dc, previous);
    DeleteDC(dc);
    if (!ok)
        std::fprintf(stderr, "Selected bitmap had incorrect bounds or corner pixels\n");
    return ok ? 0 : 1;
}
