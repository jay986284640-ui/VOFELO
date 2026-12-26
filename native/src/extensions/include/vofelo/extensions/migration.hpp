#pragma once
#include <vofelo/extensions/manage.hpp>
namespace vofelo::extensions
{
struct LegacyPreview
{
    std::wstring report;
    std::vector<Instance> proposed;
    bool changed = false;
};
// Reads only JSON. The caller must obtain confirmation before saving the proposed list.
LegacyPreview PreviewLegacy(const fs::path& base, const std::vector<Instance>& current, const Text& text,
                            fs::path bundle = {});
} // namespace vofelo::extensions
