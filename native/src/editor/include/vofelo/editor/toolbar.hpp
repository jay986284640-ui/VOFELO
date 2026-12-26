#pragma once
#include <windows.h>
#include <array>

namespace vofelo::editor
{
// Physical client pixels. The standalone editor reserves the lower half for the canvas.
struct ToolbarLayout
{
    SIZE size{};
    std::array<RECT, 17> buttons{};
};
ToolbarLayout ArrangeToolbar(SIZE available, UINT dpi, bool floating);
} // namespace vofelo::editor
