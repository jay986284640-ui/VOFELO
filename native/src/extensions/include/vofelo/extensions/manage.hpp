#pragma once
#include <vofelo/extensions/catalog.hpp>
namespace vofelo::extensions
{
using Text = std::function<std::wstring(const wchar_t*)>;
void EditProxy(HWND owner, std::wstring& retained, Text text);
void Manage(HWND owner, const fs::path& base, Text text);
} // namespace vofelo::extensions
