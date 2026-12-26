#pragma once
#include <vofelo/imaging/image.hpp>
namespace vofelo::capture
{
struct GuidePlacement
{
    RECT panel{}, avoid{};
    bool above = false;
    int rows = 0;
};
GuidePlacement DrawGuide(HDC dc, RECT screen, UINT dpi, POINT pointer, const RECT& region,
                         const std::wstring& hint, const imaging::Text& text, bool history, bool modes);
} // namespace vofelo::capture
