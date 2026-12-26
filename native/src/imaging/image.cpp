#include <vofelo/imaging/image.hpp>
#include <limits>
namespace vofelo::imaging
{
Bitmap CopyRegion(HDC image, RECT region)
{
    int w = region.right - region.left, h = region.bottom - region.top;
    if (!image || w <= 0 || h <= 0)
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

bool Copy(HWND owner, const Bitmap& pixels)
{
    BITMAP image{};
    if (!owner || !pixels || !GetObject(pixels.get(), sizeof(image), &image) || image.bmWidth <= 0 ||
        image.bmHeight <= 0)
        return false;
    // Share a packed DIB. A DIB section passed as CF_BITMAP can become unreadable in another process.
    const auto count = size_t(image.bmWidth) * size_t(image.bmHeight);
    if (count > std::numeric_limits<DWORD>::max() / 4)
        return false;
    const auto bytes = DWORD(count * 4);
    std::unique_ptr<void, decltype(&GlobalFree)> data(
        GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + bytes), GlobalFree);
    if (!data)
        return false;
    auto memory = static_cast<BYTE*>(GlobalLock(data.get()));
    if (!memory)
        return false;
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = image.bmWidth;
    header.biHeight = image.bmHeight;
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    auto color = memory + sizeof(header);
    auto dc = CreateCompatibleDC(nullptr);
    int lines = dc ? GetDIBits(dc, pixels.get(), 0, image.bmHeight, color, &info, DIB_RGB_COLORS) : 0;
    if (dc)
        DeleteDC(dc);
    if (lines == image.bmHeight)
    {
        header.biSizeImage = bytes;
        memcpy(memory, &header, sizeof(header));
        for (size_t i = 3; i < bytes; i += 4)
            color[i] = 255;
    }
    GlobalUnlock(data.get());
    if (lines != image.bmHeight || !OpenClipboard(owner))
        return false;
    bool ok = EmptyClipboard() && SetClipboardData(CF_DIB, data.get());
    CloseClipboard();
    if (ok)
        data.release();
    return ok;
}
} // namespace vofelo::imaging
