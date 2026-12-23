#include <vofelo/settings/preferences.hpp>
#include <vofelo/settings/language.hpp>
#include <roapi.h>
#include <fstream>
#include <iostream>

namespace
{
namespace fs = std::filesystem;
using namespace vofelo::settings;
void Check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
template <class F> void Reject(F action)
{
    try
    {
        action();
    }
    catch (...)
    {
        return;
    }
    throw std::runtime_error("Expected failure");
}
std::string Bytes(const fs::path& file)
{
    std::ifstream input(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}
void Test(const fs::path& root)
{
    Paths paths{root / L"user", root / L"bundle"};
    fs::create_directories(paths.user);
    fs::create_directories(paths.bundle);
    auto defaults = Load(paths);
    Check(defaults.bindings[1].enabled && defaults.bindings[3].enabled && defaults.delaySeconds == 3,
          "standard");
    std::ofstream(paths.bundle / L"settings.defaults.json")
        << "\xef\xbb\xbf"
           R"({"ShortcutEnabled":{"选中文字翻译":false,"截图 OCR":false}})";
    auto lite = Load(paths);
    Check(lite.bindings[0].enabled && !lite.bindings[1].enabled && !lite.bindings[2].enabled &&
              lite.bindings[3].enabled,
          "lite");
    Check(!fs::exists(paths.File()), "No writes for defaults");
    auto portable = paths.bundle / L"settings.json";
    std::ofstream(portable) << R"({"ThemeMode":"Dark","DelayedCaptureSeconds":10})";
    auto old = paths.user / L"settings.json";
    std::ofstream(old)
        << R"({"ThemeMode":"Other","UiLanguage":"ar","HistoryEnabled":false,"ProxyMode":"Custom","OcrModels":{"x":"small"},"DelayedCaptureSeconds":7,"CaptureHotkey":"","ExtraHotkeys":{"延时截图":"Win+F9"},"ShortcutEnabled":{"延时截图":false}})";
    auto original = Bytes(old);
    auto migrated = Load(paths);
    Check(original == Bytes(old) && migrated.source == L"legacy-user", "read-only migration");
    Check(!migrated.history && migrated.theme == L"System" && migrated.delaySeconds == 3 &&
              migrated.language == L"ar",
          "preferences");
    Check(migrated.bindings[0].name.empty() && !migrated.bindings[3].enabled &&
              migrated.bindings[3].name == L"Win+F9",
          "hotkeys");
    migrated.delaySeconds = 5;
    migrated.theme = L"Light";
    Save(paths, migrated);
    std::ofstream(old) << "{}";
    auto again = Load(paths);
    Check(again.delaySeconds == 5 && again.theme == L"Light" &&
              again.retained.find(L"small") != std::wstring::npos,
          "round trip");
    for (auto invalid : {"{", R"({"schemaVersion":2})", "[]"})
    {
        std::ofstream(paths.File()) << invalid;
        Reject([&]() { Load(paths); });
        Reject([&]() { Save(paths, again); });
        Check(Bytes(paths.File()) == invalid, "Unknown files remain intact");
    }
    fs::remove(paths.File());
    fs::remove(old);
    Check(Load(paths).delaySeconds == 10 && Load(paths).source == L"legacy-portable", "portable import");
    Language languages(L"zh-CN");
    for (size_t i = 0; i < 9; ++i)
    {
        Language current(languages.Code(i));
        Check(current.Index() == i && current.Rtl() == (i == 7) && wcslen(current(L"快捷键")) > 0, "locale");
    }
}
} // namespace
int main()
{
    if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED)))
        return 1;
    auto root = fs::temp_directory_path() / (L"vofelo-settings-" + std::to_wstring(GetCurrentProcessId()) +
                                             L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(root))
        return 1;
    int result = 0;
    try
    {
        Test(root);
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what();
        result = 1;
    }
    catch (...)
    {
        std::cerr << "Unexpected Windows JSON exception";
        result = 1;
    }
    fs::remove_all(root);
    RoUninitialize();
    return result;
}
