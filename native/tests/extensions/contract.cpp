#include <vofelo/extensions/catalog.hpp>
#include <miniz.h>
#include <fstream>
#include <cstdio>
#include <thread>
using namespace vofelo::extensions;
namespace
{
void Zip(const fs::path& file, const std::string& manifest, const std::string& entry, const std::string& body)
{
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 0) ||
        !mz_zip_writer_add_mem(&zip, "plugin.json", manifest.data(), manifest.size(), MZ_BEST_SPEED) ||
        !mz_zip_writer_add_mem(&zip, entry.c_str(), body.data(), body.size(), MZ_BEST_SPEED))
        throw 1;
    void* data = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &data, &size))
        throw 2;
    mz_zip_writer_end(&zip);
    std::ofstream(file, std::ios::binary).write(static_cast<char*>(data), std::streamsize(size));
    mz_free(data);
}
int CheckGuide(const fs::path& base, const fs::path& archive)
{
    fs::create_directories(base);
    auto plugin = Install(archive, base, [](auto&, size_t) { return true; });
    if (plugin.id != L"org.example.translate" || plugin.version != L"1.0.0" || plugin.runtime != L"http")
        return 31;
    JsonObject config;
    config.SetNamedValue(L"apiKey",
                         winrt::Windows::Data::Json::JsonValue::CreateStringValue(Protect(L"mock", true)));
    Save(base, {Instance{plugin, L"guide", L"Guide", std::wstring(config.Stringify()), true}});
    auto input = Parse(R"({"text":"hello","from":"auto","to":"zh-CN"})");
    int calls = 0;
    auto result = MapRequest(Load(base).at(0), input, [&](const JsonObject& doc) {
        ++calls;
        auto json = doc.GetNamedObject(L"json");
        if (doc.GetNamedString(L"method") != L"POST" ||
            doc.GetNamedString(L"url") != L"https://api.example.org/translate" ||
            doc.GetNamedObject(L"headers").GetNamedString(L"Authorization") != L"Bearer mock" ||
            json.GetNamedString(L"text") != L"hello" || json.GetNamedString(L"target") != L"zh-CN")
            throw 32;
        return Parse(R"({"translation":"你好"})");
    });
    return calls == 1 && result.GetNamedString(L"text") == L"你好" ? 0 : 33;
}
int Check(const fs::path& base)
{
    fs::create_directories(base);
    auto proxy = ReadProxy(LR"({"ProxyMode":"Custom","ProxyUrl":"http://localhost:3128"})");
    if (proxy.Server() != L"localhost:3128")
        return 9;
    for (auto address : {L"http://user@localhost", L"http://host/path", L"https://host", L"http://host:0",
                         L"http://host?a=b"})
    {
        proxy.address = address;
        try
        {
            proxy.Server();
            return 10;
        }
        catch (...)
        {
        }
    }
    if (Protect(Protect(L"fixture-代理", true, true), false, true) != L"fixture-代理")
        return 11;
    auto file = base / L"test.vofplugin";
    auto approve = [](auto&, size_t) { return true; };
    std::string manifest =
        R"({"schemaVersion":1,"apiVersion":1,"id":"org.example.http","version":"1.0.0","name":"Test","kind":"translate","runtime":"http","entry":"request.json","permissions":{"origins":["https://api.example.org"]},"settings":[{"key":"apiKey","type":"secret","required":true,"label":"API Key"}]})";
    auto request =
        R"({"method":"POST","url":"https://api.example.org/translate","headers":{"Authorization":"Bearer {{secret.apiKey}}"},"json":{"source":"{{input.text}}"},"result":{"text":"$.data[0].translation"}})";
    Zip(file, manifest, "../request.json", request);
    try
    {
        Install(file, base, approve);
        return 1;
    }
    catch (...)
    {
    }
    Zip(file, manifest, "request.json", request);
    auto declined = Install(file, base, [](auto&, size_t) { return false; });
    if (!declined.id.empty() || fs::exists(base / L"plugins"))
        return 2;
    auto plugin = Install(file, base, approve);
    Instance item{plugin, L"one", L"Test", L"{}", true};
    auto input = Parse(R"({"text":"a\n\"你好"})");
    int calls = 0;
    auto send = [&](const JsonObject& doc) {
        ++calls;
        if (doc.GetNamedObject(L"json").GetNamedString(L"source") != input.GetNamedString(L"text") ||
            doc.GetNamedObject(L"headers").GetNamedString(L"Authorization") != L"Bearer mock")
            throw 3;
        return Parse(R"({"data":[{"translation":"OK"}]})");
    };
    try
    {
        MapRequest(item, input, send);
        return 3;
    }
    catch (...)
    {
    }
    JsonObject config;
    config.SetNamedValue(L"apiKey",
                         winrt::Windows::Data::Json::JsonValue::CreateStringValue(Protect(L"mock", true)));
    item.config = config.Stringify();
    Save(base, {item});
    // Simulate a transport outage, then retry with the same persisted instance.
    auto saved = Load(base).at(0);
    int attempts = 0;
    try
    {
        MapRequest(saved, input, [&](const JsonObject&) -> JsonObject {
            ++attempts;
            throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_NETWORK_UNREACHABLE));
        });
        return 17;
    }
    catch (const winrt::hresult_error& error)
    {
        if (error.code() != HRESULT_FROM_WIN32(ERROR_NETWORK_UNREACHABLE) || attempts != 1)
            return 18;
    }
    if (MapRequest(saved, input, send).GetNamedString(L"text") != L"OK" || calls != 1)
        return 4;
    item.plugin.origins.clear();
    try
    {
        MapRequest(item, input, send);
        return 5;
    }
    catch (...)
    {
    }
    if (calls != 1)
        return 6;
    Zip(file,
        R"({"schemaVersion":1,"apiVersion":1,"id":"org.example.js","version":"1.0.0","name":"JS","kind":"translate","runtime":"js","entry":"main.js"})",
        "main.js", "export async function translate(ctx,input){return {text:input.text+'!'}}");
    item.plugin = Install(file, base, approve);
    if (Invoke(item, input, {}).GetNamedString(L"text") != L"a\n\"你好!")
        return 7;
    auto fail = [&] {
        try
        {
            Invoke(item, input, {});
            return false;
        }
        catch (...)
        {
            return true;
        }
    };
    std::ofstream(item.plugin.entry) << "export function translate(){throw Error('failed')}";
    if (!fail())
        return 12;
    std::ofstream(item.plugin.entry) << "export async function translate(ctx){return await "
                                        "ctx.http.json({url:'https://example.org',method:'GET'})}";
    if (!fail())
        return 13;
    std::ofstream(item.plugin.entry) << "export function translate(){while(true){}}";
    std::stop_source cancel;
    std::jthread timer([&] {
        Sleep(120);
        cancel.request_stop();
    });
    auto start = GetTickCount64();
    try
    {
        Invoke(item, input, cancel.get_token());
        return 14;
    }
    catch (...)
    {
    }
    if (!cancel.stop_requested() || GetTickCount64() - start > 5000)
        return 15;
    std::ofstream(item.plugin.entry) << "export function translate(){return {text:'restarted'}}";
    if (Invoke(item, input, {}).GetNamedString(L"text") != L"restarted")
        return 16;
    return 0;
}
} // namespace
int wmain(int argc, wchar_t** argv)
{
    winrt::init_apartment();
    auto base = fs::current_path() / (L"contract-" + std::to_wstring(GetCurrentProcessId()));
    int result = 8;
    try
    {
        if (argc == 1)
            result = Check(base);
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--guide")
            result = CheckGuide(base, argv[2]);
    }
    catch (const winrt::hresult_error& e)
    {
        std::fprintf(stderr, "HRESULT %08x %ls\n", unsigned(e.code().value), e.message().c_str());
    }
    catch (int e)
    {
        std::fprintf(stderr, "mock failure %d\n", e);
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "%s\n", e.what());
    }
    catch (...)
    {
    }
    if (result)
        std::fprintf(stderr, "contract step %d\n", result);
    fs::remove_all(base);
    return result;
}
