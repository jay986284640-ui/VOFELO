#include <vofelo/extensions/catalog.hpp>
#include <miniz.h>
#include <fstream>
#include <iostream>
using namespace vofelo::extensions;
using namespace winrt::Windows::Data::Json;
namespace
{
void Check(bool value, const char* what)
{
    if (!value)
        throw std::runtime_error(what);
}
template <class F> void Reject(F operation, const char* what)
{
    try
    {
        operation();
    }
    catch (...)
    {
        return;
    }
    throw std::runtime_error(what);
}
void Package(const fs::path& file, const std::string& id, const std::string& version,
             const std::string& range, const std::string& body)
{
    bool native = !range.empty();
    auto runtime = native ? "native" : "js";
    auto entry = native ? "bin/win-x64/worker.exe" : "main.js";
    std::string manifest = R"({"schemaVersion":1,"apiVersion":1,"kind":"translate","name":"Test","id":")" +
                           id + R"(","version":")" + version + R"(","runtime":")" + runtime +
                           R"(","entry":")" + entry +
                           R"(","dependencies":{"private":["private.dat"],"shared":{)";
    if (native)
        manifest += R"("org.test.engine":")" + range + "\"";
    manifest += "}}}";
    mz_zip_archive zip{};
    Check(mz_zip_writer_init_heap(&zip, 0, 0) != 0, "archive");
    auto add = [&](const char* name, const std::string& bytes) {
        Check(mz_zip_writer_add_mem(&zip, name, bytes.data(), bytes.size(), MZ_NO_COMPRESSION) != 0,
              "archive file");
    };
    add("plugin.json", manifest);
    add("private.dat", id);
    add(entry, body);
    void* data = nullptr;
    size_t size = 0;
    Check(mz_zip_writer_finalize_heap_archive(&zip, &data, &size) != 0, "archive end");
    mz_zip_writer_end(&zip);
    std::ofstream(file, std::ios::binary).write(static_cast<char*>(data), std::streamsize(size));
    mz_free(data);
}
void Catalog(const fs::path& bundle)
{
    std::string catalog = R"({"schemaVersion":1,"components":[)";
    for (std::string version : {"1.2.0", "1.10.0", "2.0.0"})
    {
        auto path = bundle / L"runtime-packages/org.test.engine" / version / L"win-x64";
        fs::create_directories(path);
        std::ofstream(path / L"asset.dat", std::ios::binary) << "abc";
        if (version != "1.2.0")
            catalog += ",";
        catalog +=
            R"({"id":"org.test.engine","arch":"win-x64","version":")" + version +
            R"(","files":{"asset.dat":"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}})";
    }
    std::ofstream(bundle / L"runtime-catalog.json") << catalog << "]}";
}
int Worker()
{
    std::string line;
    std::getline(std::cin, line);
    auto init = Parse(line).GetNamedObject(L"params");
    auto info = init.GetNamedObject(L"shared").GetNamedObject(L"org.test.engine");
    fs::path root(info.GetNamedString(L"path").c_str());
    Check(root.is_absolute() && Read(root / L"asset.dat") == "abc" &&
              root.parent_path().filename() == info.GetNamedString(L"version").c_str(),
          "resolved runtime");
    auto hello = Parse(
        R"({"jsonrpc":"2.0","id":1,"result":{"apiVersion":1,"arch":"win-x64","capabilities":["translate"]}})");
    hello.GetNamedObject(L"result").SetNamedValue(L"id", init.GetNamedValue(L"id"));
    std::cout << winrt::to_string(hello.Stringify()) << std::endl;
    if (std::getline(std::cin, line))
        std::cout << R"({"jsonrpc":"2.0","id":2,"result":{"text":"ready"}})" << std::endl;
    return 0;
}
void Versions(const fs::path& base, const fs::path& file)
{
    std::vector<Instance> list;
    int i = 0;
    for (auto body : {"export function translate(){return {text:'old'}}",
                      "export function translate(){return {text:'new'}}", "export function broken(){}"})
    {
        ++i;
        Package(file, "org.test.js", std::to_string(i) + ".0.0", "", body);
        auto plugin = Install(file, base, [](auto&, size_t) { return true; });
        list.push_back({plugin, std::to_wstring(i), L"js", i == 1 ? LR"({"private":"old"})" : L"{}", i == 1});
    }
    Save(base, list);
    auto original = Read(base / L"services.json");
    Reject([&] { SwitchVersion(base, list, 0, 2); }, "missing JS export");
    Check(Read(base / L"services.json") == original && list[0].enabled && !list[2].enabled,
          "failed probe rollback");
    HANDLE locked = CreateFile((base / L"services.json").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, 0, nullptr);
    Check(locked != INVALID_HANDLE_VALUE, "lock");
    Reject([&] { SwitchVersion(base, list, 0, 1); }, "failed save");
    CloseHandle(locked);
    Check(Read(base / L"services.json") == original && !fs::exists(base / L"services.tmp") &&
              list[0].key == L"1",
          "failed commit rollback");
    SwitchVersion(base, list, 0, 1);
    list = Load(base);
    Check(list[0].key == L"2" && list[0].enabled && !list[1].enabled && list[0].config == L"{}" &&
              Invoke(list[0], JsonObject{}, {}).GetNamedString(L"text") == L"new",
          "switch");
    SwitchVersion(base, list, 0, 1);
    Check(Read(base / L"services.json") == original &&
              Invoke(list[0], JsonObject{}, {}).GetNamedString(L"text") == L"old",
          "rollback");
}
void Retention(const fs::path& base, const fs::path& file)
{
    const auto original = base.parent_path() / L"original.VOFPLUGIN";
    Package(original, "org.test.retention", "1.0.0", "", "export function translate(){}");
    std::vector<Instance> list;
    auto import = [&](const fs::path& path) {
        Install(
            path, base, [](auto&, size_t) { return true; }, {},
            [&](const Plugin& plugin) { Publish(base, list, plugin, L"fresh"); });
        list = Load(base);
    };
    import(original);
    JsonObject config;
    config.SetNamedValue(L"key", JsonValue::CreateStringValue(Protect(L"test-only", true)));
    list[0].config = config.Stringify();
    list[0].enabled = true;
    list[0].key = L"previous";
    list[0].name = L"custom";
    Save(base, list);
    list = Load(base);
    const auto path = list[0].plugin.root;
    Check(CanRetain(list, 0) && Remove(base, list, 0, true) && !fs::exists(path), "uninstall with settings");
    list = Load(base);
    Check(list[0].retained && list[0].plugin.root.empty() && !list[0].enabled &&
              Read(base / L"services.json").find("test-only") == std::string::npos,
          "dormant settings");
    Package(file, "org.test.retention", "1.0.0", "", "export function translate(){throw 1}");
    import(file);
    Check(list.size() == 2 && list[0].retained && list[0].plugin.entry.empty() && list[1].config == L"{}" &&
              !list[1].enabled,
          "changed code, identical manifest");
    Check(Remove(base, list, 1) && !fs::exists(path), "uninstall different archive");
    import(original);
    Check(list.size() == 1 && !list[0].retained && !list[0].enabled && list[0].key == L"previous" &&
              list[0].name == L"custom" &&
              Protect(std::wstring(JsonObject::Parse(list[0].config).GetNamedString(L"key")), false) ==
                  L"test-only",
          "exact archive restores credentials disabled");
    Check(Remove(base, list, 0, true) && Remove(base, list, 0) && Load(base).empty(), "forget config");
}
void Test(const fs::path& root)
{
    auto base = root / L"profile", bundle = root / L"app", file = root / L"test.vofplugin";
    Catalog(bundle);
    wchar_t exe[32768]{};
    Check(GetModuleFileName(nullptr, exe, 32768) != 0, "path");
    auto body = Read(exe, 32 * 1024 * 1024);
    auto approve = [](const auto&, size_t) { return true; };
    auto runtime = base / L"runtimes/org.test.engine";
    Package(file, "org.test.a", "1.0.0", "^3.0.0", body);
    Reject([&] { Install(file, base, approve, bundle); }, "missing runtime");
    Package(file, "org.test.a", "1.0.0", "^1.0.0", body);
    bool shown = false;
    Install(
        file, base,
        [&](const Plugin& p, size_t size) {
            shown = p.shared.at(0).version == L"1.10.0" && size > body.size() && p.shared.at(0).bytes == 3;
            return false;
        },
        bundle);
    Check(shown && !fs::exists(runtime), "numeric version and cancel");
    Reject([&] { Install(file, base, approve, bundle, [](auto&) { throw E_FAIL; }); }, "commit rejection");
    Check(!fs::exists(runtime / L"1.10.0/win-x64") && !fs::exists(base / L"plugins/org.test.a/1.0.0"),
          "install rollback");
    Package(file, "org.test.a", "1.0.0", "1.2.0", body);
    auto a = Install(file, base, approve, bundle);
    Package(file, "org.test.b", "1.0.0", "^1.0.0", body);
    auto b = Install(file, base, approve, bundle);
    Package(file, "org.test.c", "1.0.0", "^2.0.0", body);
    auto c = Install(file, base, approve, bundle);
    Check(b.shared.at(0).installed && a.shared.at(0).root == b.shared.at(0).root &&
              c.shared.at(0).root != a.shared.at(0).root &&
              Read(a.root / L"private.dat") != Read(b.root / L"private.dat"),
          "reuse and private isolation");
    std::vector<Instance> list{{a, L"a", L"a", L"{}", true}, {b, L"b", L"b"}, {c, L"c", L"c", L"{}", true}};
    Save(base, list);
    list = Load(base, bundle);
    Check(list[0].enabled && list[2].enabled &&
              Invoke(list[0], JsonObject{}, {}).GetNamedString(L"text") == L"ready",
          "initialize paths");
    auto manifest = a.root / L"plugin.json";
    auto initial = Parse(Read(manifest));
    auto original = Read(manifest);
    initial.SetNamedValue(L"permissions", Parse(R"({"origins":["https://example.org"]})"));
    std::ofstream(manifest, std::ios::binary) << winrt::to_string(initial.Stringify());
    auto isolated = Load(base, bundle);
    Check(!isolated[0].enabled && isolated[0].plugin.entry.empty() && isolated[2].enabled,
          "permission change isolated");
    std::ofstream(manifest, std::ios::binary) << original;
    auto asset = a.shared.at(0).root / L"asset.dat";
    auto saved = Read(base / L"services.json");
    auto changed = Parse(saved);
    auto shared = changed.GetNamedArray(L"instances").GetObjectAt(0).GetNamedObject(L"shared");
    shared.GetNamedObject(L"org.test.engine")
        .SetNamedValue(L"version", JsonValue::CreateStringValue(L"2.0.0"));
    std::ofstream(base / L"services.json", std::ios::binary) << winrt::to_string(changed.Stringify());
    auto broken = Load(base, bundle);
    Check(!broken[0].enabled && broken[0].plugin.entry.empty() && broken[2].enabled, "bad lock isolated");
    std::ofstream(base / L"services.json", std::ios::binary) << saved;
    std::ofstream(asset) << "bad";
    Reject([&] { Invoke(list[0], JsonObject{}, {}); }, "tampered runtime");
    std::ofstream(asset) << "abc";
    auto clone = list[0];
    clone.key = L"clone";
    list.push_back(clone);
    Save(base, list);
    Check(!CanRetain(list, 3), "other instance still installed");
    Check(Remove(base, list, 3) && fs::exists(a.root), "multiple instances share one package");
    auto token = Hold(a);
    Check(!Remove(base, list, 0) && list.size() == 3, "busy removal");
    token.reset();
    Check(Remove(base, list, 0) && !fs::exists(a.root) && fs::exists(b.root) &&
              CleanRuntimes(
                  base, [](size_t) { return true; }, bundle) == 0,
          "disabled reference");
    Check(Remove(base, list, 0, true), "last reference with settings retained");
    Check(CleanRuntimes(
              base, [](size_t) { return false; }, bundle) == 0 &&
              fs::exists(asset),
          "cancel cleanup");
    Check(CleanRuntimes(
              base, [](size_t bytes) { return bytes == 3; }, bundle) == 3 &&
              !fs::exists(asset) && fs::exists(c.shared.at(0).root / L"asset.dat"),
          "clean one ABI");
    Retention(root / L"retention", file);
    Versions(root / L"versions", file);
}
} // namespace
int main(int argc, char**)
{
    winrt::init_apartment();
    auto root = fs::current_path() / (L"plugin-lifecycle-" + std::to_wstring(GetTickCount64()));
    try
    {
        if (argc == 1)
            return Worker();
        Check(fs::create_directory(root), "test directory");
        Test(root);
        fs::remove_all(root);
        std::puts("PASS pinned runtimes, worker, shared cleanup, busy uninstall, retained settings, switch "
                  "and rollback");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
    }
    catch (const winrt::hresult_error& e)
    {
        std::cerr << winrt::to_string(e.message()) << std::endl;
    }
    catch (...)
    {
        std::cerr << "Lifecycle check failed" << std::endl;
    }
    return 1;
}
