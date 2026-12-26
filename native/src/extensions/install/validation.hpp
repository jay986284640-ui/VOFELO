#pragma once
#include <vofelo/extensions/catalog.hpp>
namespace vofelo::extensions::validation
{
bool Safe(std::wstring_view name);
bool Identifier(const std::wstring& s);
bool Version(const std::wstring& s);
void Require(bool ok);
fs::path Bundle();
void NoLinks(const fs::path& path);
void CheckPackagePath(const fs::path& root);
std::wstring ArchiveDigest(std::string_view data);
std::wstring Digest(const fs::path& file);
} // namespace vofelo::extensions::validation
