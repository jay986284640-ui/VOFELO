#pragma once
#include <windows.h>
namespace vofelo::pin
{
class Shadow
{
  public:
    Shadow() = default;
    ~Shadow();
    Shadow(const Shadow&) = delete;
    Shadow& operator=(const Shadow&) = delete;
    void Sync(HWND pin, bool visible, BYTE opacity);

  private:
    HWND window_ = nullptr;
    SIZE size_{};
    BYTE alpha_ = 0;
};
} // namespace vofelo::pin
