#include <vofelo/settings/preferences.hpp>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace vofelo::settings
{
namespace
{
namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;
constexpr const wchar_t* kLegacy[] = {L"区域截图", L"选中文字翻译", L"截图 OCR", L"延时截图"};
constexpr const wchar_t* kNames[] = {L"capture", L"translate", L"ocr", L"delay"};
constexpr const wchar_t* kKeys[] = {L"CaptureHotkey", L"TranslateHotkey", L"OcrHotkey"};
JsonObject Read(const fs::path& path)
{
    auto length = fs::file_size(path);
    if (length > 1024 * 1024)
        throw std::runtime_error("Settings too large");
    std::string bytes(static_cast<size_t>(length), '\0');
    std::ifstream input(path, std::ios::binary);
    if (!input.read(bytes.data(), static_cast<std::streamsize>(length)))
        throw std::runtime_error("Settings read failed");
    if (bytes.starts_with("\xef\xbb\xbf"))
        bytes.erase(0, 3);
    return JsonObject::Parse(winrt::to_hstring(bytes));
}
void Validate(const JsonObject& doc)
{
    if (doc.HasKey(L"schemaVersion") && doc.GetNamedNumber(L"schemaVersion") != 1)
        throw std::runtime_error("Unsupported settings version");
}
Preferences Decode(const JsonObject& doc)
{
    Validate(doc);
    Preferences p;
    bool native = doc.HasKey(L"schemaVersion");
    auto flags = doc.GetNamedObject(L"ShortcutEnabled", JsonObject{});
    auto extra = doc.GetNamedObject(L"ExtraHotkeys", JsonObject{});
    auto actions = doc.GetNamedObject(L"bindings", JsonObject{});
    for (size_t i = 0; i < shortcuts::kCount; ++i)
    {
        auto& b = p.bindings[i];
        if (native)
        {
            auto item = actions.GetNamedObject(kNames[i], JsonObject{});
            b.name = item.GetNamedString(L"key", winrt::hstring(b.name));
            b.enabled = item.GetNamedBoolean(L"enabled", true);
        }
        else
        {
            b.enabled = flags.GetNamedBoolean(kLegacy[i], true);
            b.name = i == 3 ? extra.GetNamedString(kLegacy[i], winrt::hstring(b.name))
                            : doc.GetNamedString(kKeys[i], winrt::hstring(b.name));
        }
    }
    const double seconds = doc.GetNamedNumber(L"DelayedCaptureSeconds", 3);
    if (seconds == 5 || seconds == 10)
        p.delaySeconds = static_cast<int>(seconds);
    p.language = doc.GetNamedString(L"UiLanguage", L"zh-CN");
    auto theme = doc.GetNamedString(L"ThemeMode", L"System");
    if (theme == L"Light" || theme == L"Dark")
        p.theme = theme;
    p.history = doc.GetNamedBoolean(L"HistoryEnabled", true);
    if (native)
        p.source = doc.GetNamedString(L"source", L"native");
    JsonObject retained;
    for (auto field : {L"ProxyMode", L"ProxyUrl", L"ProxyUsername", L"ProtectedProxyPassword",
                       L"TranslationTarget", L"OcrServiceKey", L"OcrModels"})
    {
        if (doc.HasKey(field))
            retained.SetNamedValue(field, doc.GetNamedValue(field));
    }
    p.retained = retained.Stringify();
    return p;
}
} // namespace

void Save(const Paths& paths, const Preferences& value)
{
    auto path = paths.File();
    if (fs::exists(path))
        Validate(Read(path));
    auto doc = JsonObject::Parse(winrt::hstring(value.retained));
    doc.SetNamedValue(L"schemaVersion", JsonValue::CreateNumberValue(1));
    doc.SetNamedValue(L"source", JsonValue::CreateStringValue(value.source));
    doc.SetNamedValue(L"UiLanguage", JsonValue::CreateStringValue(value.language));
    doc.SetNamedValue(L"ThemeMode", JsonValue::CreateStringValue(value.theme));
    doc.SetNamedValue(L"DelayedCaptureSeconds", JsonValue::CreateNumberValue(value.delaySeconds));
    doc.SetNamedValue(L"HistoryEnabled", JsonValue::CreateBooleanValue(value.history));
    JsonObject bindings;
    for (size_t i = 0; i < shortcuts::kCount; ++i)
    {
        JsonObject item;
        item.SetNamedValue(L"key", JsonValue::CreateStringValue(value.bindings[i].name));
        item.SetNamedValue(L"enabled", JsonValue::CreateBooleanValue(value.bindings[i].enabled));
        bindings.SetNamedValue(kNames[i], item);
    }
    doc.SetNamedValue(L"bindings", bindings);
    auto bytes = winrt::to_string(doc.Stringify());
    fs::create_directories(path.parent_path());
    auto temp = path;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    try
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        Validate(Read(temp));
        if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
    }
    catch (...)
    {
        DeleteFileW(temp.c_str());
        throw;
    }
}

Preferences Load(const Paths& paths)
{
    if (fs::exists(paths.File()))
        return Decode(Read(paths.File()));
    for (auto path : {paths.user / L"settings.json", paths.bundle / L"settings.json"})
    {
        if (!fs::exists(path))
            continue;
        auto settings = Decode(Read(path));
        settings.source = path.parent_path() == paths.user ? L"legacy-user" : L"legacy-portable";
        Save(paths, settings);
        return settings;
    }
    auto defaults = paths.bundle / L"settings.defaults.json";
    return fs::exists(defaults) ? Decode(Read(defaults)) : Preferences{};
}
} // namespace vofelo::settings
