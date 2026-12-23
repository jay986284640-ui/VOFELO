#pragma once
#include <vofelo/shortcuts/bindings.hpp>
#include <filesystem>
#include <string>
namespace vofelo::settings
{
struct Preferences
{
    shortcuts::Bindings bindings = shortcuts::Defaults();
    int delaySeconds = 3;
    std::wstring language = L"zh-CN";
    std::wstring theme = L"System";
    bool history = true;
    std::wstring source = L"defaults";
    std::wstring retained = L"{}";
};
struct Paths
{
    std::filesystem::path user;
    std::filesystem::path bundle;
    std::filesystem::path File() const
    {
        return user / L"native-v1" / L"settings.json";
    }
};
// Requires an initialized Windows Runtime apartment. Throws on invalid or unsupported files.
Preferences Load(const Paths& paths);
void Save(const Paths& paths, const Preferences& value);
} // namespace vofelo::settings
