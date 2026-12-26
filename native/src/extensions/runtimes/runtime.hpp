#pragma once
#include <vofelo/extensions/catalog.hpp>
namespace vofelo::extensions
{
// Resolve on import before confirmation. A reload must honor the exact saved versions and hashes.
size_t Resolve(Plugin& plugin, const fs::path& base, const fs::path& bundle, bool installing);
void InstallRuntimes(const Plugin& plugin, const fs::path& bundle, const fs::path& staging,
                     std::vector<fs::path>& created);
void CheckRuntimes(const Plugin& plugin);
bool InUse(const fs::path& root);
} // namespace vofelo::extensions
