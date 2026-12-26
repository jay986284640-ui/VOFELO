#include <vofelo/translation/window.hpp>
#include <commctrl.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <fstream>
#include <iostream>
#include <source_location>
using namespace vofelo;
using namespace vofelo::extensions;
namespace
{
void Check(bool condition, std::source_location at = std::source_location::current())
{
    if (!condition)
        throw std::runtime_error("assertion at line " + std::to_string(at.line()));
}
// This executable also acts as the isolated service. It has no network client and uses only synthetic data.
int Worker()
{
    std::ofstream("started", std::ios::app) << 'x';
    std::string line;
    std::getline(std::cin, line);
    auto id = Parse(line).GetNamedObject(L"params").GetNamedString(L"id");
    const bool ocr = id == L"org.test.ocr";
    const bool speech = id == L"org.test.speech";
    const auto kind = ocr ? "recognize" : speech ? "tts" : "collection";
    std::cout << R"({"jsonrpc":"2.0","id":1,"result":{"apiVersion":1,"arch":"win-x64","id":")"
              << winrt::to_string(id) << R"(","capabilities":[")" << kind << R"("]}})" << std::endl;
    std::getline(std::cin, line);
    auto params = Parse(line).GetNamedObject(L"params");
    if (speech)
    {
        auto value = params.GetNamedString(L"text");
        Check(value == L"image25" || value == L"image25!");
        std::ofstream("spoken", std::ios::app) << (value == L"image25" ? 's' : 't');
        // Half a second of mono, 8 kHz, 16-bit silence.
        constexpr BYTE header[] =
            "RIFF\x64\x1f\x00\x00WAVEfmt "
            "\x10\x00\x00\x00\x01\x00\x01\x00\x40\x1f\x00\x00\x80\x3e\x00\x00\x02\x00\x10\x00"
            "data\x40\x1f\x00\x00";
        std::vector<BYTE> wave(8044);
        memcpy(wave.data(), header, 44);
        using winrt::Windows::Security::Cryptography::CryptographicBuffer;
        auto encoded =
            CryptographicBuffer::EncodeToBase64String(CryptographicBuffer::CreateFromByteArray(wave));
        std::cout << R"({"jsonrpc":"2.0","id":2,"result":{"audio":")" << winrt::to_string(encoded) << R"("}})"
                  << std::endl;
    }
    else if (ocr)
    {
        auto width = int(params.GetNamedObject(L"image").GetNamedNumber(L"width"));
        Check(params.GetNamedString(L"language") == L"ja" &&
              params.GetNamedString(L"model") == L"fixture-v1");
        std::ofstream("requests", std::ios::app) << width << ',';
        if (width == 24)
            Sleep(1500);
        std::cout << R"({"jsonrpc":"2.0","id":2,"result":{"text":"image)" << width << R"("}})" << std::endl;
    }
    else
    {
        Check(params.GetNamedString(L"source") == L"image25");
        auto target = params.GetNamedString(L"target");
        if (target.empty() || target == L"image25?")
        {
            std::ofstream("duplicates", std::ios::app) << (target.empty() ? 'o' : 't');
            std::cout << R"({"jsonrpc":"2.0","id":2,"result":{"saved":false,"duplicate":true}})" << std::endl;
            return 0;
        }
        Check(target == L"image25!");
        Check(params.GetNamedString(L"to") == L"zh-CN");
        bool retry = fs::exists("attempts");
        std::ofstream("attempts", std::ios::app) << 'x';
        std::cout << R"({"jsonrpc":"2.0","id":2,"result":{"saved":)" << (retry ? "true" : "false") << "}}"
                  << std::endl;
    }
    return 0;
}
fs::path profile;
fs::path Fixture(const fs::path& exe, std::vector<Instance>& services, std::string id, std::string kind)
{
    auto root = profile / "plugins" / id / "1.0.0";
    auto bin = root / L"bin/win-x64";
    fs::create_directories(bin);
    bool js = kind == "translate";
    if (js)
        std::ofstream(root / "main.js") << "export function translate(ctx,input){return {text:input.text+'"
                                        << (id == "org.test.other" ? "?" : "!") << "'}}";
    else
        fs::copy_file(exe, bin / "worker.exe");
    std::ofstream(root / "plugin.json")
        << R"({"schemaVersion":1,"apiVersion":1,"id":")" << id
        << R"(","version":"1.0.0","name":"Fixture","kind":")" << kind << R"(",)"
        << (id == "org.test.unconfigured"
                ? R"("settings":[{"key":"deck","label":"Deck","type":"text","required":true}],)"
                : "")
        << R"("permissions":{"origins":["https://ocr.invalid"]},"runtime":")" << (js ? "js" : "native")
        << R"(","entry":")" << (js ? "main.js" : "bin/win-x64/worker.exe") << R"("})";
    auto plugin = Inspect(root);
    services.push_back({plugin, plugin.id, L"Isolated", L"{}", true});
    return bin;
}
HWND Dialog(int control)
{
    HWND hwnd = nullptr;
    while ((hwnd = FindWindowEx(nullptr, hwnd, L"#32770", nullptr)) != nullptr)
        if (GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId() && GetDlgItem(hwnd, control))
            return hwnd;
    return nullptr;
}
std::wstring Text(HWND hwnd, int id)
{
    wchar_t label[512]{};
    GetDlgItemText(hwnd, id, label, 512);
    return label;
}
template <typename Predicate> void Wait(Predicate ready)
{
    auto end = GetTickCount64() + 6000;
    while (!ready())
    {
        Check(GetTickCount64() < end);
        MSG msg{};
        if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
            DispatchMessage(&msg);
        else
            Sleep(10);
    }
}
void Capture(translation::Window& window, int width)
{
    imaging::Image image(CreateBitmap(width, 10, 1, 32, nullptr), DeleteObject);
    Check(bool(image));
    window.Open(profile, [](const wchar_t* key) { return std::wstring(key); }, L"", std::move(image));
}
int answer = IDNO, prompts = 0;
ULONGLONG deadline = 0;
translation::Window* replaceDuringPrompt = nullptr;
void CALLBACK Respond(HWND, UINT, UINT_PTR, DWORD)
{
    if (GetTickCount64() > deadline)
        ExitProcess(3);
    auto dialog = Dialog(512);
    auto prompt = Dialog(IDYES);
    if (!dialog || !prompt || GetWindow(prompt, GW_OWNER) != dialog || !IsWindowVisible(prompt))
        return;
    auto label = FindWindowEx(prompt, nullptr, L"Static", nullptr);
    wchar_t message[512]{};
    GetWindowText(label, message, 512);
    if (!wcsstr(message, L"Isolated") || !wcsstr(message, L"https://ocr.invalid") ||
        LOWORD(SendMessage(prompt, DM_GETDEFID, 0, 0)) != IDNO)
        ExitProcess(4);
    ++prompts;
    if (auto window = replaceDuringPrompt)
    {
        replaceDuringPrompt = nullptr;
        Capture(*window, 23);
        // The user rejects the new picture, then accepts the now obsolete prompt.
        SendMessage(prompt, WM_COMMAND, IDYES, 0);
        return;
    }
    SendMessage(prompt, WM_COMMAND, answer, 0);
}
void Run(const fs::path& exe, bool play)
{
    std::vector<Instance> services;
    auto ocr = Fixture(exe, services, "org.test.ocr", "recognize");
    auto invalid = Fixture(exe, services, "org.test.unconfigured", "collection");
    auto notes = Fixture(exe, services, "org.test.notes", "collection");
    Fixture(exe, services, "org.test.translate", "translate");
    Fixture(exe, services, "org.test.same", "translate");
    Fixture(exe, services, "org.test.other", "translate");
    fs::path speech;
    if (play)
        speech = Fixture(exe, services, "org.test.speech", "tts");
    Save(profile, services);
    translation::Window window;
    deadline = GetTickCount64() + 25000;
    auto timer = SetTimer(nullptr, 0, 40, Respond);
    Check(timer != 0);
    Capture(window, 21);
    auto dialog = Dialog(512);
    Check(dialog && prompts == 1 && !IsWindowEnabled(GetDlgItem(dialog, 517)));
    Check(Text(dialog, 513) == L"已取消识别，图片未发送。");
    replaceDuringPrompt = &window;
    Capture(window, 22);
    Check(prompts == 3 && Text(dialog, 513) == L"已取消识别，图片未发送。");
    Check(!fs::exists(ocr / "started"));
    SetDlgItemText(dialog, 501, L"ja");
    SetDlgItemText(dialog, 519, L"fixture-v1");
    SendMessage(dialog, WM_COMMAND, 511, 0);
    Check(prompts == 4 && !fs::exists(ocr / "started"));
    SendMessage(dialog, WM_CLOSE, 0, 0);
    answer = IDYES;
    Capture(window, 24);
    dialog = Dialog(512);
    Check(dialog && Text(dialog, 501) == L"日语" && Text(dialog, 519) == L"fixture-v1");
    Check(Parse(Read(profile / L"service-view.json")).GetNamedString(L"language") == L"ja");
    Check(IsWindowVisible(GetDlgItem(dialog, 512)) != FALSE);
    Wait([&] { return fs::exists(ocr / "requests") && fs::file_size(ocr / "requests") > 0; });
    Capture(window, 25);
    Wait([&] { return Text(dialog, 513) == L"image25"; });
    Check(prompts == 6 && Read(ocr / "started") == "xx" && Read(ocr / "requests") == "24,25,");
    Check(IsWindowEnabled(GetDlgItem(dialog, 517)) != FALSE);
    SendMessage(dialog, WM_COMMAND, 516, 0);
    Check(Text(dialog, 518) == L"Isolated · 服务配置无效" && !fs::exists(invalid / "started") &&
          !fs::exists(notes / "started"));
    services[1].enabled = false;
    Save(profile, services);
    SendMessage(dialog, WM_COMMAND, 516, 0);
    Wait([&] { return Text(dialog, 516) == L"已存在"; });
    Check(!IsWindowEnabled(GetDlgItem(dialog, 516)) && Text(dialog, 518) == L"单词本中已有此词条。");
    SendMessage(dialog, WM_COMMAND, 516, 0);
    Check(Read(notes / "duplicates") == "o");
    SendMessage(dialog, WM_COMMAND, 517, 0);
    dialog = Dialog(512);
    Check(dialog && Text(dialog, 506) == L"image25");
    auto cards = GetDlgItem(dialog, 520);
    Wait([&] {
        return Text(cards, 1004) == L"image25!" && Text(cards, 1009) == L"image25!" &&
               Text(cards, 1014) == L"image25?";
    });
    Check(Text(dialog, 501) == L"自动检测" && Text(dialog, 503) == L"简体中文");
    Check(Parse(Read(profile / L"service-view.json")).GetNamedString(L"target") == L"zh-CN");
    auto reveal = [&](int id) {
        auto control = GetDlgItem(cards, id);
        SetFocus(control);
        RECT viewport{}, item{};
        Check(GetFocus() == control && GetClientRect(cards, &viewport) && GetWindowRect(control, &item));
        MapWindowPoints(nullptr, cards, reinterpret_cast<POINT*>(&item), 2);
        Check(item.top >= 0 && item.bottom <= viewport.bottom);
    };
    reveal(1014);
    reveal(1000);
    SendDlgItemMessage(cards, 1000, BM_CLICK, 0, 0);
    Check(!IsWindowVisible(GetDlgItem(cards, 1004)) && IsWindowVisible(GetDlgItem(cards, 1009)));
    SendDlgItemMessage(cards, 1000, BM_CLICK, 0, 0);
    Check(IsWindowVisible(GetDlgItem(cards, 1004)));
    SetDlgItemText(dialog, 503, L"en");
    if (play)
    {
        auto speaking = [&] { return Text(dialog, 518) == L"正在朗读…"; };
        SendMessage(dialog, WM_COMMAND, 509, 0);
        Wait(speaking);
        SendMessage(cards, WM_COMMAND, 1002, 0);
        Check(Text(dialog, 518).empty());
        Wait(speaking);
        Wait([&] { return Text(dialog, 518).empty(); });
        Check(Read(speech / "spoken") == "st");
        std::puts("PASS source to translation playback switch and automatic status reset");
    }
    auto collect = [&] { SendMessage(cards, WM_COMMAND, 1003, 0); };
    collect();
    Check(!IsWindowEnabled(GetDlgItem(cards, 1003)) && !IsWindowEnabled(GetDlgItem(cards, 1013)));
    SendMessage(cards, WM_COMMAND, 1013, 0);
    collect();
    Wait([&] { return IsWindowEnabled(GetDlgItem(cards, 1003)); });
    Check(Text(dialog, 518) == L"收藏未确认。请检查单词本后重试。" && Text(cards, 1003) == L"重试收藏" &&
          Read(notes / "started") == "xx");
    collect();
    Wait([&] { return Text(dialog, 518) == L"已添加到单词本"; });
    Check(Read(notes / "attempts") == "xx");
    Check(Text(cards, 1003) == L"已收藏" && Text(cards, 1008) == L"已收藏" &&
          !IsWindowEnabled(GetDlgItem(cards, 1003)) && !IsWindowEnabled(GetDlgItem(cards, 1008)) &&
          IsWindowEnabled(GetDlgItem(cards, 1013)));
    collect();
    SendMessage(cards, WM_COMMAND, 1008, 0);
    SendMessage(cards, WM_COMMAND, 1013, 0);
    Wait([&] { return Text(cards, 1013) == L"已存在"; });
    Check(!IsWindowEnabled(GetDlgItem(cards, 1013)) && Text(cards, 1003) == L"已收藏" &&
          Text(dialog, 518) == L"单词本中已有此词条。" && Read(notes / "duplicates") == "ot" &&
          Read(notes / "started") == "xxxx" && Read(notes / "attempts") == "xx");
    SendMessage(dialog, WM_COMMAND, 511, 0);
    cards = GetDlgItem(dialog, 520);
    Wait([&] { return Text(cards, 1004) == L"image25!"; });
    Check(Text(cards, 1003) == L"添加到单词本" && IsWindowEnabled(GetDlgItem(cards, 1003)));

    if (play)
    {
        SendMessage(dialog, WM_COMMAND, 509, 0);
        Wait([&] { return Text(dialog, 518) == L"正在朗读…"; });
    }
    SendDlgItemMessage(dialog, 506, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"edit"));
    Check(!GetDlgItem(dialog, 520) && Text(dialog, 513).empty() && Text(dialog, 518).empty());
    SetDlgItemText(dialog, 501, L"ja");
    SendMessage(dialog, WM_COMMAND, 502, 0);
    Check(Text(dialog, 501) == L"en" && Text(dialog, 503) == L"ja");
    MSG enter{GetDlgItem(dialog, 506), WM_KEYDOWN, VK_RETURN};
    Check(window.Filter(enter) && GetDlgItem(dialog, 520));
    SendMessage(dialog, WM_COMMAND, 510, 0);
    Check(Text(dialog, 506).empty() && !GetDlgItem(dialog, 520));
    SendMessage(dialog, WM_CLOSE, 0, 0);
    Check(!Dialog(512));
    KillTimer(nullptr, timer);
}
} // namespace
int wmain(int argc, wchar_t** argv)
{
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    try
    {
        if (argc == 1 && fs::path(argv[0]).filename() == L"worker.exe")
            return Worker();
        bool play = argc == 2 && std::wstring_view(argv[1]) == L"--play";
        Check(play || (argc == 2 && std::wstring_view(argv[1]) == L"--test"));
        InitCommonControls();
        profile = fs::current_path() / (L"translation-ui-" + std::to_wstring(GetTickCount64()));
        Check(fs::create_directory(profile));
        Run(fs::absolute(argv[0]), play);
        fs::remove_all(profile);
        std::puts("PASS OCR consent, stale prompts, image replacement, translation, vocabulary routing, "
                  "duplicates, retry and "
                  "edit cancellation");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL %s, prompts=%d\n", error.what(), prompts);
    }
    catch (...)
    {
        std::fprintf(stderr, "FAIL translation UI, prompts=%d\n", prompts);
    }
    return 1;
}
