#pragma once
#include <vofelo/editor/window.hpp>
namespace vofelo::pin
{
class Windows
{
  public:
    Windows() = default;
    ~Windows();
    Windows(const Windows&) = delete;
    Windows& operator=(const Windows&) = delete;
    bool Open(imaging::Image image, imaging::Text text, std::function<void(imaging::Image)> recognize);
    bool Filter(MSG& message)
    {
        return editor_.Filter(message);
    }

  private:
    struct Pin;
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    void Edit(HWND hwnd, Pin& pin, bool inPlace = false);
    void Restore();
    std::vector<HWND> windows_;
    HWND editing_ = nullptr;
    editor::Editor editor_;
};
} // namespace vofelo::pin
