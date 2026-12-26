#pragma once
#include <vofelo/long_capture/pacing.hpp>
#include <optional>
namespace vofelo::long_capture
{
class Session
{
  public:
    Session() = default;
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    bool Start(RECT area, imaging::Text text, std::function<void(imaging::Bitmap)> done);
    bool Filter(const MSG& message);
    bool Active() const
    {
        return window_ != nullptr;
    }

  private:
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Message(HWND, UINT, WPARAM, LPARAM);
    void Tick(bool final = false);
    bool TargetVisible() const;
    void StopAutomatic(const wchar_t* status);
    void Show(const wchar_t* status);
    HWND window_ = nullptr, target_ = nullptr;
    RECT bounds_{};
    POINT anchor_{};
    DWORD targetProcess_ = 0;
    std::optional<Stitch> stitch_;
    Frame pending_;
    imaging::Bitmap preview_{nullptr, DeleteObject};
    imaging::Text text_;
    std::function<void(imaging::Bitmap)> done_;
    Axis automatic_ = Axis::Auto;
    bool paused_ = false, processed_ = false;
    Pacing pacing_;
    Result lastResult_ = Result::Repeated;
};
} // namespace vofelo::long_capture
