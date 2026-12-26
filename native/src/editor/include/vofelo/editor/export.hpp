#pragma once
#include <vofelo/imaging/image.hpp>
#include <filesystem>
namespace vofelo::editor
{
bool Save(HBITMAP pixels, const std::filesystem::path& file);
bool SaveAs(HWND owner, HBITMAP pixels);
} // namespace vofelo::editor
