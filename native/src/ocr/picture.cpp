#include <vofelo/ocr/picture.hpp>
namespace vofelo::ocr
{
std::shared_ptr<extensions::Picture> Snapshot(HBITMAP image)
{
    BITMAP info{};
    if (!GetObject(image, sizeof(info), &info) || info.bmWidth <= 0 || info.bmHeight <= 0 ||
        size_t(info.bmWidth) * info.bmHeight > 32000000)
        throw E_INVALIDARG;
    auto picture = std::make_shared<extensions::Picture>();
    picture->width = info.bmWidth;
    picture->height = info.bmHeight;
    DWORD bytes = info.bmWidth * info.bmHeight * 4;
    picture->mapping = CreateFileMapping(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bytes, nullptr);
    winrt::check_bool(picture->mapping != nullptr);
    auto data = static_cast<BYTE*>(MapViewOfFile(picture->mapping, FILE_MAP_WRITE, 0, 0, bytes));
    winrt::check_bool(data != nullptr);
    BITMAPINFO bmi{};
    auto& h = bmi.bmiHeader;
    h.biSize = sizeof(h);
    h.biWidth = info.bmWidth;
    h.biHeight = -info.bmHeight;
    h.biPlanes = 1;
    h.biBitCount = 32;
    auto dc = CreateCompatibleDC(nullptr);
    auto lines = GetDIBits(dc, image, 0, info.bmHeight, data, &bmi, DIB_RGB_COLORS);
    DeleteDC(dc);
    if (lines == info.bmHeight)
        for (DWORD i = 3; i < bytes; i += 4)
            data[i] = 255;
    UnmapViewOfFile(data);
    if (lines != info.bmHeight)
        throw E_FAIL;
    return picture;
}
} // namespace vofelo::ocr
