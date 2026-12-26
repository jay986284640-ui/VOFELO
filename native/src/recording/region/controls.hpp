#pragma once
#include <vofelo/annotation/document.hpp>
namespace vofelo::recording
{
enum Id
{
    Format = 701,
    Rate,
    StartStop,
    Pause,
    Cursor,
    Draw,
    UndoInk,
    RedoInk,
    ClearInk,
    Pen,
    Line,
    Arrow,
    Box,
    Oval,
    Label,
    Number,
    Red,
    Blue,
    Green,
    Yellow,
    Thin,
    Medium,
    Thick,
    TextInput,
    AddText,
    CancelText
};
inline constexpr annotation::Tool kTools[] = {
    annotation::Tool::Pen,     annotation::Tool::Line, annotation::Tool::Arrow, annotation::Tool::Rectangle,
    annotation::Tool::Ellipse, annotation::Tool::Text, annotation::Tool::Number};
inline constexpr COLORREF kColors[] = {RGB(236, 55, 34), RGB(32, 108, 244), RGB(10, 163, 83),
                                       RGB(255, 200, 0)};
inline constexpr int kWidths[] = {2, 4, 8};
inline constexpr int kTextSizes[] = {16, 24, 36};
} // namespace vofelo::recording
