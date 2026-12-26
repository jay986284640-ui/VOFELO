#include <vofelo/screen_frames/frame.hpp>
namespace vofelo::screen_frames
{
namespace
{
BITMAPINFO Info(int w, int h)
{
    BITMAPINFO info{};
    auto& b = info.bmiHeader;
    b.biSize = sizeof(b);
    b.biWidth = w;
    b.biHeight = -h;
    b.biPlanes = 1;
    b.biBitCount = 32;
    b.biCompression = BI_RGB;
    return info;
}
} // namespace
imaging::Bitmap Frame::Bitmap() const
{
    if (width <= 0 || height <= 0 || size_t(width) * height != pixels.size())
        return {nullptr, DeleteObject};
    auto info = Info(width, height);
    void* data = nullptr;
    imaging::Bitmap bitmap(CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &data, nullptr, 0), DeleteObject);
    if (bitmap)
        memcpy(data, pixels.data(), pixels.size() * 4);
    return bitmap;
}
Frame Capture(RECT bounds, bool cursor)
{
    int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
    if (w <= 0 || h <= 0 || size_t(w) * h > 32000000)
        return {};
    auto info = Info(w, h);
    void* data = nullptr;
    imaging::Bitmap bitmap(CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &data, nullptr, 0), DeleteObject);
    imaging::View view(bitmap.get());
    if (!view.get())
        return {};
    HDC screen = GetDC(nullptr);
    if (!screen)
        return {};
    bool ok = BitBlt(view.get(), 0, 0, w, h, screen, bounds.left, bounds.top, SRCCOPY | CAPTUREBLT) != FALSE;
    ReleaseDC(nullptr, screen);
    if (!ok)
        return {};
    CURSORINFO p{sizeof(p)};
    ICONINFO icon{};
    if (cursor && GetCursorInfo(&p) && (p.flags & CURSOR_SHOWING) && GetIconInfo(p.hCursor, &icon))
    {
        DrawIconEx(view.get(), p.ptScreenPos.x - bounds.left - int(icon.xHotspot),
                   p.ptScreenPos.y - bounds.top - int(icon.yHotspot), p.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
        if (icon.hbmColor)
            DeleteObject(icon.hbmColor);
        if (icon.hbmMask)
            DeleteObject(icon.hbmMask);
    }
    GdiFlush();
    auto first = static_cast<uint32_t*>(data);
    Frame result{w, h, {first, first + size_t(w) * h}};
    for (auto& pixel : result.pixels)
        pixel &= 0xffffff;
    return result;
}
} // namespace vofelo::screen_frames
