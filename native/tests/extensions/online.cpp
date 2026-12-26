#include <vofelo/extensions/catalog.hpp>
#include <vofelo/speech/playback.hpp>
#include <algorithm>
#include <cstdio>
#include <future>

using namespace vofelo::extensions;
using namespace winrt::Windows::Data::Json;
namespace
{
void Check(bool condition)
{
    if (!condition)
        throw std::runtime_error("unexpected response");
}
Instance Prepare(const fs::path& packages, const fs::path& profile, std::wstring id, std::wstring origin)
{
    auto plugin = Install(packages / (id + L"-1.0.0.vofplugin"), profile, [&](const Plugin& p, size_t) {
        return p.id == id && p.runtime == L"js" && p.origins == std::vector<std::wstring>{origin};
    });
    Check(!plugin.entry.empty());
    return {plugin, id, id, L"{}", true};
}
void Translate(const Instance& plugin, const Proxy& proxy)
{
    auto translate = [&](std::wstring text, const wchar_t* from, const wchar_t* to) {
        JsonObject request;
        request.SetNamedValue(L"text", JsonValue::CreateStringValue(text));
        request.SetNamedValue(L"from", JsonValue::CreateStringValue(from));
        request.SetNamedValue(L"to", JsonValue::CreateStringValue(to));
        return std::wstring(Invoke(plugin, request, {}, nullptr, proxy).GetNamedString(L"text"));
    };
    const auto zh = translate(L"Hello world! 42 + 7 = 49", L"auto", L"zh-CN");
    Check(zh.contains(L"世界") && zh.contains(L"42") && zh.contains(L"49"));
    std::puts("PASS Google auto to Chinese, numbers and punctuation");
    auto en = translate(L"早上好，今天是星期一。", L"zh-CN", L"en");
    Check(en.contains(L"Monday"));
    std::puts("PASS Google Chinese to English");
    std::wstring paragraph;
    for (int i = 1; i <= 20; ++i)
        paragraph += L"The weather is good today. Test " + std::to_wstring(i) + L".\n";
    auto result = translate(paragraph + L"End 2026.", L"en", L"zh-CN");
    Check(result.contains(L"天气") && result.contains(L"2026"));
    std::puts("PASS Google multiline translation, first and last markers");
}
void Speech(const Instance& plugin, const Proxy& proxy)
{
    for (auto sample :
         {R"({"text":"Hello world","language":"en"})", R"({"text":"你好，世界。","language":"auto"})"})
    {
        auto result = Invoke(plugin, Parse(sample), {}, nullptr, proxy);
        auto pcm = vofelo::speech::Decode(std::wstring(result.GetNamedString(L"audio")));
        Check(pcm.size() > 44 && !memcmp(pcm.data(), "RIFF", 4));
        DWORD bytesPerSecond = 0;
        memcpy(&bytesPerSecond, pcm.data() + 28, sizeof(bytesPerSecond));
        Check(bytesPerSecond && pcm.size() - 44 > bytesPerSecond / 10 &&
              std::any_of(pcm.begin() + 44, pcm.end(), [](BYTE b) { return b != 0; }));
        std::printf("PASS Volcengine decoded non-silent PCM, %zu ms\n",
                    (pcm.size() - 44) * 1000 / bytesPerSecond);
    }
}
bool Run(const char* name, void (*test)(const Instance&, const Proxy&), Instance item, Proxy proxy)
{
    winrt::init_apartment();
    bool passed = false;
    try
    {
        test(item, proxy);
        passed = true;
    }
    catch (...)
    {
        std::printf("FAIL %s\n", name);
    }
    winrt::uninit_apartment();
    return passed;
}
} // namespace
int wmain(int argc, wchar_t** argv)
{
    if (argc != 3 || std::wstring_view(argv[1]) != L"--live")
        return 2;
    winrt::init_apartment();
    auto profile = fs::current_path() / (L"online-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                         std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(profile))
        return 2;
    int status = 1;
    try
    {
        const auto packages = fs::absolute(argv[2]);
        auto google = Prepare(packages, profile, L"org.vofelo.google", L"https://translate.google.com");
        auto voice =
            Prepare(packages, profile, L"org.vofelo.volcengine", L"https://translate.volcengine.com");
        auto translation = std::async(std::launch::async, Run, "Google", Translate, google, Proxy{});
        auto speech = std::async(std::launch::async, Run, "Volcengine", Speech, voice, Proxy{});
        const bool translated = translation.get(), spoken = speech.get();
        status = translated && spoken ? 0 : 1;
    }
    catch (...)
    {
        std::puts("FAIL live fixture setup");
    }
    std::error_code ec;
    fs::remove_all(profile, ec);
    return status;
}
