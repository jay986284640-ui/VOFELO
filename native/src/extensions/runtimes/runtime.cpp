#include "runtime.hpp"
#include "../install/validation.hpp"
#include <algorithm>
#include <array>
#include <set>
namespace vofelo::extensions
{
using namespace validation;
using namespace winrt::Windows::Data::Json;
namespace
{
using Number = std::array<unsigned, 3>;
Number ParseVersion(const std::wstring& value)
{
    Require(Version(value));
    Number parts{};
    size_t start = 0;
    for (auto& part : parts)
    {
        auto end = value.find(L'.', start);
        auto digits = value.substr(start, end - start);
        Require(digits.size() <= 9 && (digits.size() == 1 || digits.front() != L'0'));
        part = std::stoul(digits);
        start = end + 1;
    }
    return parts;
}
bool Compatible(const Number& version, const std::wstring& range)
{
    bool caret = range.starts_with(L'^');
    auto low = ParseVersion(range.substr(caret ? 1 : 0));
    if (!caret || (!low[0] && !low[1]))
        return version == low;
    return version >= low && version[0] == low[0] && (low[0] || version[1] == low[1]);
}
fs::path Directory(const fs::path& root, const Runtime& component)
{
    auto path = root;
    NoLinks(path);
    for (const auto& part : {component.id, component.version, std::wstring(L"win-x64")})
    {
        path /= part;
        NoLinks(path);
    }
    return path;
}
size_t Verify(const Runtime& component, const fs::path& root, bool hashes)
{
    size_t bytes = 0, count = 0;
    for (auto& entry : fs::directory_iterator(root))
    {
        NoLinks(entry.path());
        auto it = component.files.find(entry.path().filename().wstring());
        Require(it != component.files.end() && entry.is_regular_file());
        if (hashes)
            Require(Digest(entry.path()) == it->second);
        bytes += entry.file_size();
        ++count;
    }
    Require(count == component.files.size());
    return bytes;
}
std::vector<Runtime> Catalog(const fs::path& base, const fs::path& bundle)
{
    std::vector<Runtime> catalog;
    auto path = bundle / L"runtime-catalog.json";
    if (!fs::exists(path))
        return catalog;
    NoLinks(path);
    auto doc = Parse(Read(path));
    Require(doc.GetNamedNumber(L"schemaVersion") == 1);
    std::set<fs::path> seen;
    for (auto value : doc.GetNamedArray(L"components"))
    {
        auto row = value.GetObject();
        Runtime component;
        component.id = row.GetNamedString(L"id");
        component.version = row.GetNamedString(L"version");
        Require(Identifier(component.id) && row.GetNamedString(L"arch") == L"win-x64");
        ParseVersion(component.version);
        component.root = Directory(base / L"runtimes", component);
        Require(seen.insert(component.root).second);
        component.installed = fs::exists(component.root);
        std::set<std::wstring> names;
        for (auto file : row.GetNamedObject(L"files"))
        {
            std::wstring name(file.Key()), hash(file.Value().GetString());
            Require(Safe(name) && name.find(L'/') == name.npos && hash.size() == 64 &&
                    hash.find_first_not_of(L"0123456789abcdef") == hash.npos);
            component.files.emplace(name, hash);
            for (auto& ch : name)
                ch = wchar_t(towlower(ch));
            Require(names.insert(name).second);
        }
        Require(!component.files.empty());
        catalog.push_back(std::move(component));
    }
    return catalog;
}
JsonObject Lock(const Runtime& component)
{
    // Stable, sorted file names and digests pin the content as well as the ABI.
    JsonObject value, files;
    value.SetNamedValue(L"version", JsonValue::CreateStringValue(component.version));
    value.SetNamedValue(L"arch", JsonValue::CreateStringValue(L"win-x64"));
    for (auto& [name, hash] : component.files)
        files.SetNamedValue(name, JsonValue::CreateStringValue(hash));
    value.SetNamedValue(L"files", files);
    return value;
}
bool Matches(const Runtime& component, const JsonObject& value)
{
    if (value.GetNamedString(L"version") != winrt::hstring(component.version) ||
        value.GetNamedString(L"arch") != L"win-x64")
        return false;
    auto files = value.GetNamedObject(L"files");
    return files.Size() == component.files.size() &&
           std::ranges::all_of(component.files, [&](const auto& pair) {
               return files.GetNamedString(pair.first) == winrt::hstring(pair.second);
           });
}
} // namespace
size_t Resolve(Plugin& plugin, const fs::path& base, const fs::path& bundle, bool installing)
{
    auto bindings = JsonObject::Parse(plugin.bindings);
    Require(installing || bindings.Size() == plugin.shared.size());
    if (plugin.shared.empty())
        return 0;
    auto catalog = Catalog(base, bundle);
    size_t bytes = 0;
    for (auto& dep : plugin.shared)
    {
        const Runtime* best = nullptr;
        for (auto& candidate : catalog)
        {
            if (candidate.id != dep.id || !Compatible(ParseVersion(candidate.version), dep.range))
                continue;
            if (!installing && (!candidate.installed || !Matches(candidate, bindings.GetNamedObject(dep.id))))
                continue;
            if (!best || (candidate.installed != best->installed
                              ? candidate.installed
                              : ParseVersion(candidate.version) > ParseVersion(best->version)))
                best = &candidate;
        }
        Require(best != nullptr);
        auto range = std::move(dep.range);
        dep = *best;
        dep.range = std::move(range);
        auto root = dep.installed ? dep.root : Directory(bundle / L"runtime-packages", dep);
        dep.bytes = Verify(dep, root, installing);
        if (!dep.installed)
            bytes += dep.bytes;
        bindings.SetNamedValue(dep.id, Lock(dep));
    }
    plugin.bindings = bindings.Stringify();
    return bytes;
}
void CheckRuntimes(const Plugin& plugin)
{
    for (auto& dep : plugin.shared)
    {
        auto root = dep.root.parent_path().parent_path().parent_path();
        Require(Directory(root, dep) == dep.root);
        Verify(dep, dep.root, true);
    }
}
void InstallRuntimes(const Plugin& plugin, const fs::path& bundle, const fs::path& staging,
                     std::vector<fs::path>& created)
{
    for (const auto& dep : plugin.shared)
    {
        if (dep.installed)
            continue;
        auto source = Directory(bundle / L"runtime-packages", dep);
        auto temp = staging;
        temp += L"-component";
        auto target = dep.root;
        Require(fs::create_directory(temp));
        try
        {
            for (auto& file : dep.files)
            {
                NoLinks(source / file.first);
                fs::copy_file(source / file.first, temp / file.first);
            }
            Verify(dep, temp, true);
            fs::create_directories(target.parent_path());
            fs::rename(temp, target);
            created.push_back(std::move(target));
        }
        catch (...)
        {
            std::error_code error;
            fs::remove_all(temp, error);
            throw;
        }
    }
}
size_t CleanRuntimes(const fs::path& base, const std::function<bool(size_t)>& approve, fs::path bundle)
{
    if (bundle.empty())
        bundle = Bundle();
    auto available = Catalog(base, bundle);
    auto unused = [&](const Runtime& runtime, const std::vector<Instance>& instances) {
        for (auto& item : instances)
        {
            if (item.retained)
                continue;
            if (item.plugin.entry.empty())
                return false;
            for (auto& dep : item.plugin.shared)
                if (dep.root == runtime.root)
                    return false;
        }
        return !InUse(runtime.root);
    };
    auto instances = Load(base, bundle);
    size_t total = 0;
    std::vector<Runtime> removable;
    for (auto& component : available)
        if (component.installed && unused(component, instances))
        {
            component.bytes = Verify(component, component.root, true);
            total += component.bytes;
            removable.push_back(component);
        }
    if (removable.empty() || !approve(total))
        return 0;
    instances = Load(base, bundle);
    size_t released = 0;
    for (const auto& component : removable)
    {
        auto target = Directory(base / L"runtimes", component);
        if (!unused(component, instances))
            continue;
        Verify(component, target, true);
        for (const auto& file : component.files)
            fs::remove(target / file.first);
        fs::remove(target);
        released += component.bytes;
    }
    return released;
}
} // namespace vofelo::extensions
