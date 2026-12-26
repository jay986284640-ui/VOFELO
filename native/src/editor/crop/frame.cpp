#include <vofelo/editor/crop.hpp>
#include <algorithm>
#include <cstdlib>
namespace vofelo::editor
{
void CropFrame::Reset(RECT limits)
{
    locked_ = false;
    original_ = box_ = limits_ = limits;
    edges_ = New;
}
bool CropFrame::Recommend(POINT cursor, std::span<const RECT> windows)
{
    if (locked_ || !PtInRect(&limits_, cursor))
        return false;
    RECT next = limits_;
    for (auto frame : windows)
    {
        RECT visible{};
        if (PtInRect(&frame, cursor) && IntersectRect(&visible, &limits_, &frame) &&
            visible.right - visible.left >= 2 && visible.bottom - visible.top >= 2)
        {
            next = visible;
            break;
        }
    }
    if (EqualRect(&next, &box_))
        return false;
    box_ = next;
    return true;
}
void CropFrame::Begin(POINT p, LONG dx, LONG dy)
{
    locked_ = true;
    anchor_ = p;
    original_ = box_;
    edges_ = New;
    RECT hit = box_;
    InflateRect(&hit, dx + 1, dy + 1);
    if (!PtInRect(&hit, p))
        return;
    auto left = std::abs(p.x - box_.left), right = std::abs(p.x - box_.right);
    auto top = std::abs(p.y - box_.top), bottom = std::abs(p.y - box_.bottom);
    if (std::min(left, right) <= dx)
        edges_ |= left < right ? Left : Right;
    if (std::min(top, bottom) <= dy)
        edges_ |= top < bottom ? Top : Bottom;
    if (edges_ == New && PtInRect(&box_, p) && !EqualRect(&box_, &limits_))
        edges_ = Move;
}
void CropFrame::Drag(POINT p)
{
    p.x = std::clamp(p.x, limits_.left, limits_.right);
    p.y = std::clamp(p.y, limits_.top, limits_.bottom);
    auto dx = p.x - anchor_.x, dy = p.y - anchor_.y;
    box_ = original_;
    if (edges_ == New)
    {
        box_ = {std::min(p.x, anchor_.x), std::min(p.y, anchor_.y), std::max(p.x, anchor_.x),
                std::max(p.y, anchor_.y)};
        return;
    }
    if (edges_ == Move)
    {
        OffsetRect(&box_, std::clamp(dx, limits_.left - box_.left, limits_.right - box_.right),
                   std::clamp(dy, limits_.top - box_.top, limits_.bottom - box_.bottom));
        return;
    }
    if (edges_ & Left)
        box_.left = std::clamp(box_.left + dx, limits_.left, box_.right - 2);
    if (edges_ & Right)
        box_.right = std::clamp(box_.right + dx, box_.left + 2, limits_.right);
    if (edges_ & Top)
        box_.top = std::clamp(box_.top + dy, limits_.top, box_.bottom - 2);
    if (edges_ & Bottom)
        box_.bottom = std::clamp(box_.bottom + dy, box_.top + 2, limits_.bottom);
}
void CropFrame::CancelDrag()
{
    box_ = original_;
}
void CropFrame::End()
{
    if (box_.right - box_.left < 2 || box_.bottom - box_.top < 2)
        CancelDrag();
}
void CropFrame::Paint(HDC dc, RECT image, RECT frame, UINT dpi) const
{
    if (IsRectEmpty(&frame))
        return;
    int saved = SaveDC(dc);
    if (!saved)
        return;
    ExcludeClipRect(dc, frame.left, frame.top, frame.right, frame.bottom);
    HDC shade = CreateCompatibleDC(dc);
    auto pixel = CreateCompatibleBitmap(dc, 1, 1);
    auto previous = shade && pixel ? SelectObject(shade, pixel) : nullptr;
    if (previous)
    {
        SetPixelV(shade, 0, 0, RGB(68, 68, 68));
        AlphaBlend(dc, image.left, image.top, image.right - image.left, image.bottom - image.top, shade, 0, 0,
                   1, 1, BLENDFUNCTION{AC_SRC_OVER, 0, 145, 0});
        SelectObject(shade, previous);
    }
    if (pixel)
        DeleteObject(pixel);
    if (shade)
        DeleteDC(shade);
    RestoreDC(dc, saved);
    auto accent = CreateSolidBrush(RGB(255, 140, 0));
    if (!accent)
        return;
    FrameRect(dc, &frame, accent);
    int radius = MulDiv(4, dpi, 96);
    for (auto x : {frame.left, (frame.left + frame.right) / 2, frame.right})
        for (auto y : {frame.top, (frame.top + frame.bottom) / 2, frame.bottom})
        {
            if (x != frame.left && x != frame.right && y != frame.top && y != frame.bottom)
                continue;
            RECT grip{x - radius, y - radius, x + radius + 1, y + radius + 1};
            FillRect(dc, &grip, accent);
            FrameRect(dc, &grip, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        }
    DeleteObject(accent);
}
} // namespace vofelo::editor
