#pragma once
#include <windows.h>
#include <span>
namespace vofelo::editor
{
// Image coordinates, with exclusive right and bottom edges. The document is untouched until Apply.
class CropFrame
{
  public:
    void Reset(RECT limits);
    RECT Bounds() const
    {
        return box_;
    }
    bool Recommend(POINT cursor, std::span<const RECT> windows);
    void Begin(POINT point, LONG toleranceX, LONG toleranceY);
    void Drag(POINT point);
    void End();
    void CancelDrag();
    void Paint(HDC dc, RECT image, RECT frame, UINT dpi) const;

  private:
    RECT limits_{}, box_{}, original_{};
    POINT anchor_{};
    enum Edge
    {
        New = 0,
        Left = 1,
        Right = 2,
        Top = 4,
        Bottom = 8,
        Move = 16
    };
    int edges_ = New;
    bool locked_ = false;
};
} // namespace vofelo::editor
