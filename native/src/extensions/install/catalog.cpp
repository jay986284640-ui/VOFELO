#include <vofelo/extensions/catalog.hpp>
#include "validation.hpp"
#include "../runtimes/runtime.hpp"
#include <miniz.h>
#include <objbase.h>
#include <fstream>
#include <set>
#include <algorithm>
#include <wincrypt.h>
namespace vofelo::extensions
{
using namespace winrt::Windows::Data::Json;

namespace validation
{
bool Safe(std::wstring_view name)
{
    if (name.empty() || name.size() > 220 || name.front() == L'/' || name.back() == L'/')
        return false;
    for (wchar_t c : name)
        if (c < 32 || c > 126 || wcschr(L"\\:*?\"<>|", c))
            return false;
    for (auto& part : fs::path(name))
    {
        auto segment = part.wstring();
        if (segment.empty() || segment.back() == L'.' || segment.back() == L' ')
            return false;
        segment.resize(std::min(segment.size(), segment.find(L'.')));
        for (auto& c : segment)
            c = wchar_t(towupper(c));
        if (segment == L"CON" || segment == L"PRN" || segment == L"AUX" || segment == L"NUL" ||
            (segment.size() == 4 && (segment.starts_with(L"COM") || segment.starts_with(L"LPT")) &&
             iswdigit(segment.back())))
            return false;
    }
    return name.find(L"//") == name.npos;
}
void Require(bool ok)
{
    if (!ok)
        throw std::invalid_argument("Invalid package");
}
bool Identifier(const std::wstring& s)
{
    return Safe(s) && s.size() <= 120 && s.find('.') != s.npos && !s.starts_with(L".") &&
           s.find(L"..") == s.npos &&
           s.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789.-") == s.npos;
}
bool Version(const std::wstring& s)
{
    return Safe(s) && s.size() < 40 && std::count(s.begin(), s.end(), L'.') == 2 && !s.starts_with(L".") &&
           s.find(L"..") == s.npos && s.find_first_not_of(L"0123456789.") == s.npos;
}
fs::path Bundle()
{
    wchar_t module[32768]{};
    auto n = GetModuleFileName(nullptr, module, 32768);
    Require(n && n < 32768);
    return fs::path(module).parent_path();
}
} // namespace validation
using namespace validation;
namespace
{
struct Archive
{
    mz_zip_archive zip{};
    ~Archive()
    {
        if (zip.m_pState)
            mz_zip_reader_end(&zip);
    }
};
void Write(const fs::path& path, const std::string& data)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream.exceptions(std::ios::failbit | std::ios::badbit);
    stream.write(data.data(), std::streamsize(data.size()));
    stream.close();
}
} // namespace
std::string Read(const fs::path& path, size_t limit)
{
    auto size = fs::file_size(path);
    Require(size <= limit);
    std::string data(size_t(size), '\0');
    std::ifstream file(path, std::ios::binary);
    Require(bool(file.read(data.data(), std::streamsize(size))));
    return data;
}
JsonObject Parse(std::string_view bytes)
{
    if (bytes.starts_with("\xef\xbb\xbf"))
        bytes.remove_prefix(3);
    return JsonObject::Parse(winrt::to_hstring(bytes));
}
Plugin Inspect(const fs::path& root)
{
    Plugin p{};
    p.root = root;
    auto doc = Parse(Read(root / L"plugin.json"));
    Require(doc.GetNamedNumber(L"schemaVersion") == 1 && doc.GetNamedNumber(L"apiVersion") == 1);
    p.id = doc.GetNamedString(L"id");
    p.version = doc.GetNamedString(L"version");
    p.name = doc.GetNamedString(L"name");
    p.kind = doc.GetNamedString(L"kind");
    p.runtime = doc.GetNamedString(L"runtime");
    Require(Identifier(p.id) && Version(p.version) && !p.name.empty() && p.name.size() < 128 &&
            p.name.find_first_of(L"\n\r") == p.name.npos);
    Require(p.kind == L"translate" || p.kind == L"recognize" || p.kind == L"tts" || p.kind == L"collection");
    auto entry = doc.GetNamedString(L"entry");
    Require((p.runtime == L"http" && entry == L"request.json") ||
            (p.runtime == L"js" && entry == L"main.js") ||
            (p.runtime == L"native" && entry == L"bin/win-x64/worker.exe"));
    p.entry = root / entry.c_str();
    Require(fs::is_regular_file(p.entry));
    for (auto name : {L"request.json", L"main.js", L"bin/win-x64/worker.exe"})
        Require((entry == name) == fs::exists(root / name));
    for (auto origin :
         doc.GetNamedObject(L"permissions", JsonObject{}).GetNamedArray(L"origins", JsonArray{}))
    {
        std::wstring value(origin.GetString());
        Require(Origin(value) == value);
        p.origins.push_back(value);
    }
    auto deps = doc.GetNamedObject(L"dependencies", JsonObject{});
    for (auto pair : deps.GetNamedObject(L"shared", JsonObject{}))
    {
        Runtime runtime;
        runtime.id = pair.Key();
        runtime.range = pair.Value().GetString();
        Require(p.runtime == L"native" && Identifier(runtime.id) && p.shared.size() < 32);
        p.shared.push_back(std::move(runtime));
    }
    for (auto file : deps.GetNamedArray(L"private", JsonArray{}))
    {
        auto path = file.GetString();
        Require(Safe(path) && fs::is_regular_file(root / path.c_str()));
        p.dependencies.emplace_back(path);
    }
    std::set<std::wstring> keys;
    for (auto item : doc.GetNamedArray(L"settings", JsonArray{}))
    {
        auto field = item.GetObject();
        Field f{};
        f.key = field.GetNamedString(L"key");
        f.label = field.GetNamedString(L"label");
        f.type = field.GetNamedString(L"type");
        f.required = field.GetNamedBoolean(L"required");
        Require(!f.key.empty() &&
                f.key.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
                    f.key.npos &&
                keys.insert(f.key).second);
        Require(f.type == L"secret" || f.type == L"text" || f.type == L"number" || f.type == L"boolean" ||
                f.type == L"enum");
        if (f.type == L"enum")
        {
            for (auto opt : field.GetNamedArray(L"options"))
                f.options.emplace_back(opt.GetObject().GetNamedString(L"label"),
                                       opt.GetObject().GetNamedString(L"value"));
            Require(!f.options.empty());
        }
        p.fields.push_back(std::move(f));
    }
    Require(p.kind != L"recognize" || p.runtime == L"native");
    if (p.runtime == L"http")
    {
        auto request = Parse(Read(p.entry));
        auto origin = Origin(std::wstring(request.GetNamedString(L"url")));
        Require(std::ranges::find(p.origins, origin) != p.origins.end() &&
                request.GetNamedString(L"method") == L"POST");
        request.GetNamedObject(L"result");
        request.GetNamedObject(L"json");
    }
    else if (p.runtime == L"native")
    {
        DWORD type = 0;
        Require(GetBinaryType(p.entry.c_str(), &type) && type == SCS_64BIT_BINARY);
        std::ifstream binary(p.entry, std::ios::binary);
        IMAGE_DOS_HEADER dos{};
        IMAGE_FILE_HEADER pe{};
        DWORD signature = 0;
        Require(binary.read(reinterpret_cast<char*>(&dos), sizeof(dos)) &&
                dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 && binary.seekg(dos.e_lfanew) &&
                binary.read(reinterpret_cast<char*>(&signature), sizeof(signature)) &&
                signature == IMAGE_NT_SIGNATURE && binary.read(reinterpret_cast<char*>(&pe), sizeof(pe)) &&
                pe.Machine == IMAGE_FILE_MACHINE_AMD64 && !(pe.Characteristics & IMAGE_FILE_DLL));
    }
    else
        Require(!Read(p.entry).empty());
    return p;
}
Plugin Install(const fs::path& file, const fs::path& base,
               const std::function<bool(const Plugin&, size_t)>& approve, fs::path bundle,
               const std::function<void(const Plugin&)>& publish)
{
    if (bundle.empty())
        bundle = Bundle();
    Require(_wcsicmp(file.extension().c_str(), L".vofplugin") == 0);
    auto bytes = Read(file, 256 * 1024 * 1024);
    Archive archive;
    Require(mz_zip_reader_init_mem(&archive.zip, bytes.data(), bytes.size(), 0) != 0);
    auto count = mz_zip_reader_get_num_files(&archive.zip);
    Require(count > 1 && count <= 2048);
    GUID guid{};
    winrt::check_hresult(CoCreateGuid(&guid));
    wchar_t key[40]{};
    StringFromGUID2(guid, key, 40);
    auto staging = base / L"staging" / key;
    NoLinks(staging.parent_path());
    std::vector<fs::path> created;
    Require(fs::create_directories(staging));
    try
    {
        std::set<std::wstring> names;
        size_t total = 0;
        for (unsigned i = 0; i < count; ++i)
        {
            mz_zip_archive_file_stat info{};
            Require(mz_zip_reader_file_stat(&archive.zip, i, &info) && !info.m_is_encrypted &&
                    info.m_is_supported && ((info.m_external_attr >> 16) & 0170000) != 0120000 &&
                    (info.m_external_attr & FILE_ATTRIBUTE_REPARSE_POINT) == 0);
            auto length = mz_zip_reader_get_filename(&archive.zip, i, nullptr, 0);
            Require(length == strlen(info.m_filename) + 1);
            std::wstring name(winrt::to_hstring(info.m_filename));
            if (info.m_is_directory && name.ends_with(L"/"))
                name.pop_back();
            Require(Safe(name));
            auto canonical = name;
            for (auto& c : canonical)
                c = wchar_t(towlower(c));
            Require(names.insert(canonical).second);
            if (info.m_is_directory)
                continue;
            Require(info.m_uncomp_size <= 256 * 1024 * 1024 &&
                    (total += size_t(info.m_uncomp_size)) <= 512 * 1024 * 1024);
            std::string data(size_t(info.m_uncomp_size), '\0');
            Require(mz_zip_reader_extract_to_mem(&archive.zip, i, data.data(), data.size(), 0) != 0);
            Write(staging / name, data);
        }
        auto p = Inspect(staging);
        p.archiveDigest = ArchiveDigest(bytes);
        p.manifestDigest = Digest(staging / L"plugin.json");
        total += Resolve(p, base, bundle, true);
        auto target = base / L"plugins" / p.id / p.version;
        CheckPackagePath(target);
        Require(!fs::exists(target));
        if (!approve(p, total))
        {
            fs::remove_all(staging);
            return {};
        }
        created.reserve(p.shared.size() + 1);
        Require(Digest(staging / L"plugin.json") == p.manifestDigest);
        InstallRuntimes(p, bundle, staging, created);
        CheckPackagePath(target);
        fs::create_directories(target.parent_path());
        p.root = target;
        p.entry = target / p.entry.lexically_relative(staging);
        fs::rename(staging, target);
        created.push_back(std::move(target));
        if (publish)
            publish(p);
        return p;
    }
    catch (...)
    {
        std::error_code ec;
        fs::remove_all(staging, ec);
        for (const auto& path : created)
            fs::remove_all(path, ec);
        throw;
    }
}
std::wstring Protect(const std::wstring& value, bool encrypt, bool utf8)
{
    if (value.empty())
        return {};
    std::vector<BYTE> bytes;
    DATA_BLOB input{}, output{};
    if (encrypt)
    {
        input = {DWORD(value.size() * sizeof(wchar_t)),
                 reinterpret_cast<BYTE*>(const_cast<wchar_t*>(value.data()))};
        if (utf8)
        {
            auto encoded = winrt::to_string(value);
            bytes.assign(encoded.begin(), encoded.end());
            input = {DWORD(bytes.size()), bytes.data()};
        }
        winrt::check_bool(
            CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output));
    }
    else
    {
        DWORD size = 0;
        winrt::check_bool(
            CryptStringToBinary(value.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &size, nullptr, nullptr));
        bytes.resize(size);
        winrt::check_bool(CryptStringToBinary(value.c_str(), 0, CRYPT_STRING_BASE64, bytes.data(), &size,
                                              nullptr, nullptr));
        input = {size, bytes.data()};
        winrt::check_bool(CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
                                             CRYPTPROTECT_UI_FORBIDDEN, &output));
    }
    std::unique_ptr<void, decltype(&LocalFree)> guard(output.pbData, LocalFree);
    if (!encrypt && utf8)
        return std::wstring(
            winrt::to_hstring(std::string_view(reinterpret_cast<const char*>(output.pbData), output.cbData)));
    if (!encrypt && output.cbData % sizeof(wchar_t))
        throw E_INVALIDARG;
    if (!encrypt)
        return std::wstring(reinterpret_cast<const wchar_t*>(output.pbData), output.cbData / sizeof(wchar_t));
    DWORD size = 0;
    auto flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    winrt::check_bool(CryptBinaryToString(output.pbData, output.cbData, flags, nullptr, &size));
    std::wstring encoded(size, 0);
    winrt::check_bool(CryptBinaryToString(output.pbData, output.cbData, flags, encoded.data(), &size));
    encoded.resize(size);
    return encoded;
}
std::vector<Instance> Load(const fs::path& base, fs::path bundle)
{
    std::vector<Instance> items;
    if (bundle.empty())
        bundle = Bundle();
    const bool hasBundle = fs::exists(bundle / L"services.defaults.json");
    auto catalog = base / L"services.json";
    if (!fs::exists(catalog))
        catalog = bundle / L"services.defaults.json";
    if (!fs::exists(catalog))
        return items;
    auto doc = Parse(Read(catalog));
    Require(doc.GetNamedNumber(L"schemaVersion") == 1);
    for (auto value : doc.GetNamedArray(L"instances"))
    {
        auto item = value.GetObject();
        std::wstring id(item.GetNamedString(L"id")), version(item.GetNamedString(L"version"));
        Require(Identifier(id) && Version(version));
        Instance entry{};
        entry.bundled = item.GetNamedBoolean(L"bundled", false);
        entry.retained = item.GetNamedBoolean(L"retained", false);
        std::wstring bindings = L"{}", digest;
        auto root = (entry.bundled ? bundle : base) / L"plugins" / id / version;
        const bool requested = item.GetNamedBoolean(L"enabled");
        try
        {
            bindings = item.GetNamedObject(L"shared", JsonObject{}).Stringify();
            digest = item.GetNamedString(L"manifestSha256", L"");
            if (entry.retained)
                bindings = L"{}";
            else if (entry.bundled && !hasBundle)
                entry.deferredEnabled = requested;
            else
            {
                CheckPackagePath(root);
                Require(digest.empty() || Digest(root / L"plugin.json") == digest);
                auto plugin = Inspect(root);
                Require(plugin.id == id && plugin.version == version);
                plugin.bindings = bindings;
                Resolve(plugin, base, bundle, false);
                entry.plugin = std::move(plugin);
                entry.enabled = requested;
            }
        }
        catch (...)
        {
            // An invalid package stays disabled. Only a different edition defers the switch.
            entry.plugin = {};
        }
        if (entry.plugin.entry.empty())
        {
            entry.plugin.id = id;
            entry.plugin.version = version;
            if (!entry.retained)
                entry.plugin.root = root;
            entry.plugin.bindings = bindings;
        }
        entry.plugin.archiveDigest = item.GetNamedString(L"archiveSha256", L"");
        Require(!entry.retained || (!entry.bundled && !requested && entry.plugin.archiveDigest.size() == 64));
        entry.plugin.manifestDigest = std::move(digest);
        entry.key = item.GetNamedString(L"key");
        entry.name = item.GetNamedString(L"name");
        entry.config = item.GetNamedString(L"config");
        Require(items.size() < 256);
        items.push_back(std::move(entry));
    }
    return items;
}
void Save(const fs::path& base, const std::vector<Instance>& items)
{
    Require(items.size() <= 256);
    JsonObject doc;
    JsonArray list;
    for (auto& entry : items)
    {
        JsonObject item;
        auto put = [&](auto key, const std::wstring& value) {
            item.SetNamedValue(key, JsonValue::CreateStringValue(value));
        };
        put(L"id", entry.plugin.id);
        put(L"version", entry.plugin.version);
        put(L"key", entry.key);
        put(L"name", entry.name);
        put(L"config", entry.config);
        if (entry.retained)
            item.SetNamedValue(L"retained", JsonValue::CreateBooleanValue(true));
        if (!entry.plugin.archiveDigest.empty())
            put(L"archiveSha256", entry.plugin.archiveDigest);
        if (!entry.plugin.manifestDigest.empty())
            put(L"manifestSha256", entry.plugin.manifestDigest);
        if (entry.plugin.bindings != L"{}")
            item.SetNamedValue(L"shared", JsonObject::Parse(entry.plugin.bindings));
        item.SetNamedValue(L"bundled", JsonValue::CreateBooleanValue(entry.bundled));
        item.SetNamedValue(L"enabled",
                           JsonValue::CreateBooleanValue(entry.deferredEnabled.value_or(entry.enabled)));
        list.Append(item);
    }
    doc.SetNamedValue(L"schemaVersion", JsonValue::CreateNumberValue(1));
    doc.SetNamedValue(L"instances", list);
    fs::create_directories(base);
    auto tmp = base / L"services.tmp";
    auto bytes = winrt::to_string(doc.Stringify());
    Require(bytes.size() <= 1048576);
    try
    {
        Write(tmp, bytes);
        winrt::check_bool(MoveFileEx(tmp.c_str(), (base / L"services.json").c_str(),
                                     MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING));
    }
    catch (...)
    {
        DeleteFile(tmp.c_str());
        throw;
    }
}
} // namespace vofelo::extensions
