#pragma once
#include <windows.h>
#include <string_view>

namespace vofelo::controls
{
struct Appearance
{
    bool highContrast;
    bool dark;
    COLORREF background, field, ink;
};
struct SystemTheme
{
    bool highContrast, dark;
};
SystemTheme ReadSystemTheme();
Appearance CurrentAppearance();
Appearance ResolveTheme(std::wstring_view mode, SystemTheme system = ReadSystemTheme());
// Changes only windows explicitly registered on this UI thread.
void SetTheme(std::wstring_view mode, SystemTheme system = ReadSystemTheme());
// Only form dialogs use the UI language direction. Image and annotation windows keep physical coordinates.
void SetDialogRtl(bool rtl);
void DrawCombo(HWND combo, HDC dc, const Appearance& palette, bool rtl);
void ThemeDialog(HWND dialog, int customLabel = 0);
void ThemeWindow(HWND window, int customLabel = 0);
} // namespace vofelo::controls
