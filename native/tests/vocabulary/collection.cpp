#include <vofelo/extensions/catalog.hpp>
#include <vofelo/vocabulary/collection.hpp>
#include <cstdio>
#include <fstream>
#include <source_location>

using namespace vofelo::extensions;
using namespace vofelo::vocabulary;
namespace
{
void Check(bool ok, std::source_location at = std::source_location::current())
{
    if (!ok)
        throw std::runtime_error("check failed at line " + std::to_string(at.line()));
}
void PerRequest()
{
    Collection notes;
    Check(!notes.Begin(L" \t\r\n\u3000"));
    Check(notes.Begin(L"one") && notes.Status(L"one") == State::Saving);
    Check(!notes.Begin(L"one") && !notes.Begin(L"two"));
    notes.Finish(State::Unconfirmed);
    Check(notes.CanSave(L"one") && notes.Status(L"one") == State::Unconfirmed);
    Check(notes.Begin(L"one"));
    notes.Finish(State::Saved);
    Check(!notes.Begin(L"one") && notes.Status(L"one") == State::Saved);
    Check(notes.Begin(L"two"));
    notes.Finish(State::Duplicate);
    Check(!notes.Begin(L"two") && notes.Status(L"two") == State::Duplicate);
    Check(notes.Status(L"one") == State::Saved);
    notes = {};
    Check(notes.CanSave(L"one") && notes.CanSave(L"two"));
}
template <class F> bool Rejected(F invoke)
{
    try
    {
        invoke();
        return false;
    }
    catch (...)
    {
        return true;
    }
}
void Contract(const fs::path& base)
{
    Instance instance;
    instance.enabled = true;
    auto& plugin = instance.plugin;
    plugin.kind = L"collection";
    plugin.runtime = L"http";
    plugin.origins = {L"https://example.invalid"};
    plugin.entry = base / "request.json";
    std::ofstream(plugin.entry)
        << R"({"method":"POST","url":"https://example.invalid/add","json":{"word":"{{input.source}}"},"result":{"saved":"$.saved","duplicate":"$.duplicate"}})";
    auto input = Parse(R"({"source":"fixture","target":"test","from":"en","to":"fr"})");
    int calls = 0;
    auto answer = [&](std::string_view bytes) {
        return MapRequest(instance, input, [&](const JsonObject& payload) {
            ++calls;
            Check(payload.GetNamedObject(L"json").GetNamedString(L"word") == L"fixture");
            return Parse(bytes);
        });
    };
    Check(answer(R"({"saved":false,"duplicate":true})").GetNamedBoolean(L"duplicate"));
    Check(answer(R"({"saved":true,"duplicate":false})").GetNamedBoolean(L"saved"));
    for (auto invalid : {R"({"saved":true,"duplicate":true})", R"({"saved":false,"duplicate":false})",
                         R"({"saved":false,"duplicate":"true"})", R"({"duplicate":true})"})
        Check(Rejected([&] { answer(invalid); }));
    Check(calls == 6);

    auto js = base / "fixture";
    fs::create_directory(js);
    std::ofstream(js / "plugin.json")
        << R"({"schemaVersion":1,"apiVersion":1,"id":"org.test.collection","version":"1.0.0","name":"Fixture","kind":"collection","runtime":"js","entry":"main.js"})";
    std::ofstream(js / "main.js") << "export function collection(ctx,input){ return input; }";
    plugin = Inspect(js);
    auto run = [&](std::string_view result) { return Invoke(instance, Parse(result), {}); };
    Check(run(R"({"saved":true})").GetNamedBoolean(L"saved"));
    Check(run(R"({"saved":false,"duplicate":true})").GetNamedBoolean(L"duplicate"));
    for (auto invalid : {R"({"saved":false})", R"({"saved":true,"duplicate":true})",
                         R"({"saved":true,"duplicate":1})", R"({"saved":"true"})", R"({"duplicate":true})"})
        Check(Rejected([&] { run(invalid); }));
}
} // namespace
int main()
{
    winrt::init_apartment();
    auto base = fs::current_path() / (L"vocabulary-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                      std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(base))
        return 1;
    int result = 0;
    try
    {
        PerRequest();
        Contract(base);
        std::puts("PASS vocabulary state, HTTP and JavaScript contracts");
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        result = 2;
    }
    catch (...)
    {
        std::fprintf(stderr, "FAIL vocabulary response\n");
        result = 3;
    }
    fs::remove_all(base);
    winrt::uninit_apartment();
    return result;
}
