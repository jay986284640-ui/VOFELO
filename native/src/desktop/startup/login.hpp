#pragma once
#include <string>
namespace vofelo::desktop
{
std::wstring Executable();
std::wstring LoginPath();
void SetLoginPath(const std::wstring& command);
} // namespace vofelo::desktop
