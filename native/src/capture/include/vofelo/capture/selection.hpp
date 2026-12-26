#pragma once
#include <windows.h>
#include <algorithm>
#include <memory>
#include <vector>
#include <string>
#include <functional>
#include <vofelo/imaging/image.hpp>
namespace vofelo::capture
{
using imaging::Bitmap;
using imaging::CopyRegion;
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
    // Only rectangles relative to the output bitmap leave the overlay. No live HWNDs or window titles.
    using Completed = std::function<void(Bitmap, std::vector<RECT>)>;
    Overlay() = default;
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;
    ~Overlay();
    bool Active() const
    {
        return window_ != nullptr;
    }
    DWORD Failure() const
    {
        return failure_;
    }
    const wchar_t* FailureStage() const
    {
        return failureStage_;
    }
    void Cancel();
    bool Filter(const MSG& message);
    using Scroll = std::function<void(RECT)>;
    Scroll scroll, record;
    // Successful clipboard copy transfers the original pixels to the session history.
    Completed copied;
    std::function<void(Bitmap, std::vector<RECT>, RECT)> annotate;
    std::function<void()> browse;
    imaging::Text text;
    // UI thread only. Freezes the supplied physical desktop bounds before displaying the window.
    bool Start(RECT desktop, bool preselect, std::wstring hint, std::wstring error, Completed completed);

  private:
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    void Paint();
    void Toolbar(const POINT* origin = nullptr);
    static LRESULT CALLBACK GripProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    POINT gripOrigin_{}, gripOffset_{};
    bool draggingGrip_ = false;
    void CopyAndClose();
    void Finish(bool inPlace = false);
    void Snapshot();
    std::vector<RECT> CropWindows() const;
    RECT Monitor(POINT client, UINT* dpi = nullptr) const;
    void Guide(HDC dc, POINT client);
    RECT guideAvoid_{};
    bool guideAbove_ = false;
    std::vector<RECT> windows_;
    RECT recommended_{};
    void Release();
    HWND window_ = nullptr;
    HDC image_ = nullptr;
    HBITMAP pixels_ = nullptr;
    HGDIOBJ previous_ = nullptr;
    int width_ = 0, height_ = 0;
    POINT anchor_{};
    RECT region_{};
    bool dragging_ = false;
    bool moving_ = false;
    int edges_ = 0;
    int Edges(POINT point) const;
    void Move(int dx, int dy);
    RECT WindowAt(POINT point, bool screen) const;
    bool cursorVisible_ = false;
    HCURSOR cursor_ = nullptr;
    POINT hotspot_{};
    Bitmap Selected() const;
    POINT moveStart_{};
    RECT moveOriginal_{};
    std::wstring hint_, error_;
    Completed completed_;
    DWORD failure_ = ERROR_SUCCESS;
    const wchar_t* failureStage_ = L"none";
};
} // namespace vofelo::capture
