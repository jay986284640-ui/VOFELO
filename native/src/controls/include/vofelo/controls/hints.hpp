#pragma once
#include <windows.h>
#include <initializer_list>
namespace vofelo::controls
{
struct KeyHint
{
    int id;
    const wchar_t* keys; // String literal retained by the tooltip control.
};
// The owner and its direct button children must belong to the calling UI thread.
HWND ButtonHints(HWND owner, bool excludeFromCapture, std::initializer_list<KeyHint> shortcuts = {});
} // namespace vofelo::controls
