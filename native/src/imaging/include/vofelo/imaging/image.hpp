#pragma once
#include <windows.h>
#include <memory>
#include <functional>
#include <string>
namespace vofelo::imaging
{
using Bitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)>;
using Image = std::shared_ptr<std::remove_pointer_t<HBITMAP>>;
using Text = std::function<std::wstring(const wchar_t*)>;
class View
{
  public:
    explicit View(HBITMAP bitmap)
        : dc_(CreateCompatibleDC(nullptr)), old_(dc_ && bitmap ? SelectObject(dc_, bitmap) : nullptr)
    {
    }
    ~View()
    {
        if (old_)
            SelectObject(dc_, old_);
        if (dc_)
            DeleteDC(dc_);
    }
    View(const View&) = delete;
    View& operator=(const View&) = delete;
    HDC get() const
    {
        return old_ ? dc_ : nullptr;
    }

  private:
    HDC dc_;
    HGDIOBJ old_;
};
Bitmap CopyRegion(HDC image, RECT region);
// Borrows the bitmap for this call. Publish a flattened, opaque DIB only after all rows are available.
bool Copy(HWND owner, const Bitmap& pixels);
} // namespace vofelo::imaging
