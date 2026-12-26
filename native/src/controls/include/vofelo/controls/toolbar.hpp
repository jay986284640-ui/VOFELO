#pragma once
#include <vofelo/controls/hints.hpp>
namespace vofelo::controls
{
enum class Icon : unsigned char
{
    Text,
    Swap,
    Bookmark,
    CopyPlain,
    PlugConnected,
    Speaker2,
    Translate,
    StrokeWidth,
    Apply,
    Down,
    Right,
    ArrowClockwise,
    ArrowDownload,
    ArrowRedo,
    ArrowUndo,
    ArrowUpRight,
    Blur,
    Camera,
    Checkmark,
    Circle,
    Color,
    Copy,
    Crop,
    Cursor,
    Delete,
    Dismiss,
    Edit,
    Grid,
    Line,
    NumberSymbol,
    PaintBucket,
    Pause,
    Pen,
    Pin,
    Play,
    Record,
    RectangleLandscape,
    Save,
    ScanText,
    SquareFilled,
    Stop,
    TextEffects,
    TextFont,
    TextFontSize
};
void DrawGrip(HDC dc, RECT bounds, int width);
// Attach after creating the direct button children. Native captions remain accessible names.
void Toolbar(HWND owner, bool excludeHints = false, std::initializer_list<KeyHint> shortcuts = {});
// Shared by floating toolbars that use native dialog tab order.
bool ToolbarKey(HWND owner, const MSG& message, HWND companion = nullptr);
void HeaderButton(HWND button, Icon icon);
void ToolButton(HWND button, Icon icon, bool selected = false);
} // namespace vofelo::controls
