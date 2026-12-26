#pragma once
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>
#include <stop_token>
namespace vofelo::extensions
{
using winrt::Windows::Data::Json::JsonObject;
namespace fs = std::filesystem;
struct Field
{
    std::wstring key, label, type;
    bool required = false;
    std::vector<std::pair<std::wstring, std::wstring>> options;
};
struct Runtime
{
    std::wstring id, version, range;
    fs::path root;
    std::map<std::wstring, std::wstring> files;
    size_t bytes = 0;
    bool installed = false;
};
struct Plugin
{
    fs::path root, entry;
    std::wstring id, version, name, kind, runtime;
    std::vector<Field> fields;
    std::vector<std::wstring> origins, dependencies;
    std::vector<Runtime> shared;
    std::wstring bindings = L"{}", manifestDigest, archiveDigest;
};
struct Instance
{
    Plugin plugin;
    std::wstring key, name, config = L"{}";
    bool enabled = false, bundled = false;
    // Lite cannot run bundled services. Keep the Standard preference across unrelated saves.
    std::optional<bool> deferredEnabled = std::nullopt;
    bool retained = false;
};
std::string Read(const fs::path&, size_t limit = 1048576);
JsonObject Parse(std::string_view bytes);
Plugin Inspect(const fs::path& root);
std::wstring Origin(const std::wstring& url);
Plugin Install(const fs::path& file, const fs::path& base,
               const std::function<bool(const Plugin&, size_t)>& approve, fs::path bundle = {},
               const std::function<void(const Plugin&)>& publish = {});
// The UI serializes catalog edits. Hold a package from scheduling until completion of a request.
std::shared_ptr<const void> Hold(const Plugin& plugin);
bool CanRetain(const std::vector<Instance>& list, size_t index);
bool Remove(const fs::path& base, std::vector<Instance>& list, size_t index, bool retain = false);
size_t Publish(const fs::path& base, std::vector<Instance>& list, const Plugin& plugin, std::wstring newKey);
void SwitchVersion(const fs::path& base, std::vector<Instance>& list, size_t from, size_t to);
size_t CleanRuntimes(const fs::path& base, const std::function<bool(size_t)>& approve, fs::path bundle = {});
std::vector<Instance> Load(const fs::path& base, fs::path bundle = {});
void Save(const fs::path& base, const std::vector<Instance>& items);
std::wstring Protect(const std::wstring& value, bool encrypt, bool utf8 = false);
using Send = std::function<JsonObject(const JsonObject&)>;
JsonObject MapRequest(const Instance&, const JsonObject& input, const Send& send);
struct Picture
{
    HANDLE mapping = nullptr;
    int width = 0, height = 0;
    ~Picture()
    {
        if (mapping)
            CloseHandle(mapping);
    }
    Picture() = default;
    Picture(const Picture&) = delete;
    Picture& operator=(const Picture&) = delete;
};
JsonObject RunWorker(const Instance&, const JsonObject&, const Send&, std::stop_token, const Picture*,
                     bool probe = false);
struct Proxy
{
    std::wstring mode = L"System", address, user, password;
    std::wstring Server() const;
};
Proxy ReadProxy(const std::wstring& settings);
JsonObject Invoke(const Instance&, const JsonObject& input, std::stop_token stop,
                  const Picture* picture = nullptr, const Proxy& proxy = {});
} // namespace vofelo::extensions
