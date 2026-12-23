#pragma once
#include <windows.h>
#include <algorithm>
#include <memory>
#include <string>
namespace vofelo::capture
{
using Bitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)>;
// Caller provides a memory DC containing the frozen image, without selection adornments.
Bitmap CopyRegion(HDC image, RECT region);
inline RECT Selection(POINT first, POINT last, int width, int height)
{
    return {std::clamp(std::min(first.x, last.x), 0L, static_cast<LONG>(width)),
            std::clamp(std::min(first.y, last.y), 0L, static_cast<LONG>(height)),
            std::clamp(std::max(first.x, last.x), 0L, static_cast<LONG>(width)),
            std::clamp(std::max(first.y, last.y), 0L, static_cast<LONG>(height))};
}
class Overlay
{
  public:
    Overlay() = default;
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;
    ~Overlay();
    bool Active() const
    {
        return window_ != nullptr;
    }
    void Cancel();
    // UI thread only. Freezes the supplied physical desktop bounds before displaying the window.
    bool Start(RECT desktop, bool preselect, std::wstring hint, std::wstring error);

  private:
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    void Paint() const;
    void Finish();
    bool Copy() const;
    void Release();
    HWND window_ = nullptr;
    HDC image_ = nullptr;
    HBITMAP pixels_ = nullptr;
    HGDIOBJ previous_ = nullptr;
    int width_ = 0, height_ = 0;
    POINT anchor_{};
    RECT region_{};
    bool dragging_ = false;
    std::wstring hint_, error_;
};
} // namespace vofelo::capture
