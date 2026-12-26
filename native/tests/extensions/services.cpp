#include <vofelo/ocr/picture.hpp>
#include <vofelo/extensions/migration.hpp>
#include <wincrypt.h>
#include <fstream>
#include <iostream>
#include <source_location>
using namespace vofelo::extensions;
using namespace winrt::Windows::Data::Json;
namespace
{
void Check(bool value, const std::source_location& here = std::source_location::current())
{
    if (!value)
        throw std::runtime_error("service check failed at line " + std::to_string(here.line()));
}
void CheckOcr(const Instance& item, bool real)
{
    auto dc = CreateCompatibleDC(nullptr);
    auto bitmap = CreateBitmap(640, 130, 1, 1, nullptr);
    auto old = SelectObject(dc, bitmap);
    PatBlt(dc, 0, 0, 640, 130, WHITENESS);
    auto font = CreateFont(76, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, L"Arial");
    auto oldFont = SelectObject(dc, font);
    TextOut(dc, 30, 25, L"HELLO 2026", 10);
    SelectObject(dc, oldFont);
    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);
    auto picture = vofelo::ocr::Snapshot(bitmap);
    DeleteObject(bitmap);
    auto result = Invoke(item, Parse(R"({"language":"en","model":""})"), {}, picture.get());
    std::wstring text(result.GetNamedString(L"text"));
    Check(real ? text.find(L"2026") != text.npos : text == L"MOCK\r\n2026");
}
void CheckMigration(const fs::path& bundle, const fs::path& base, std::vector<Instance> current)
{
    auto text = [](const wchar_t* key) { return std::wstring(key); };
    auto legacy = base.parent_path() / L"plugin-services.json";
    auto portable = bundle / L"plugin-services.json";
    auto settings = base / L"settings.json";
    Check(!PreviewLegacy(base, current, text, bundle).changed);
    std::ofstream(portable)
        << R"({"Services":[{"Name":"Google","Directory":"bundled/plugin.pot-google-translate","Kind":"translate","Enabled":false}]})";
    Check(PreviewLegacy(base, current, text, bundle).changed);
    std::ofstream(settings) << R"({"OcrModels":{"old":"legacy-model"}})";
    std::ofstream(legacy) << R"({"Services":[
      {"Name":"Paddle","Directory":"bundled\\plugin.com.pot-app.paddle","Kind":"recognize","Enabled":false,"LocalOnly":true},
      {"Name":"Secret","Directory":"bundled/plugin.pot-deepseek-custom","Kind":"translate","Enabled":true,"ProtectedConfig":"hidden-old"},
      {"Name":"Google","Directory":"installed/../plugin.pot-google-translate","Kind":"translate","Enabled":false},
      {"Name":"Anki","Directory":"bundled/plugin.pot-anki-google","Kind":"collection","Enabled":true},
      {"Name":"Voice","Directory":"bundled/plugin.com.TechDecryptor.volcengine_tts","Kind":"tts","Enabled":false},
      {"Name":"Google","Directory":"bundled/plugin.pot-google-translate","Kind":"translate","Enabled":true}]})";
    current.at(1).enabled = false;
    current.at(2).config = LR"({"deck":"hidden-native"})";
    auto original = Read(legacy);
    auto before = Read(base / "services.json");
    auto preview = PreviewLegacy(base, current, text, bundle);
    auto& next = preview.proposed;
    Check(preview.changed && next.size() == 5 && next[0].key == L"paddle" && !next[0].enabled &&
          next[1].key == L"deepseek" && !next[1].enabled && next[2].key == L"anki" && next[2].enabled &&
          next[2].config == current[2].config && next[3].key == L"volcengine" && !next[3].enabled &&
          next[4].key == L"google" && next[4].enabled);
    Check(preview.report.contains(L"已跳过加密配置") && preview.report.contains(L"OCR · 跳过 × 1") &&
          !preview.report.contains(L"hidden-") && !preview.report.contains(L"legacy-model"));
    Check(!PreviewLegacy(base, next, text, bundle).changed);
    Check(Read(legacy) == original && Read(base / "services.json") == before);
    std::ofstream(legacy) << R"({"Services":[
       {"Name":"First","Directory":"bundled/plugin.pot-google-translate","Kind":"translate","Enabled":false},
       {"Name":"Second","Directory":"bundled\\plugin.pot-google-translate","Kind":"translate","Enabled":false},
       {"Name":"TTS","Directory":"bundled/plugin.com.TechDecryptor.volcengine_tts","Kind":"tts","LocalOnly":true,"Enabled":false},
       {"Name":"Anki","Directory":"bundled/plugin.pot-anki-google","Kind":"translate","Enabled":true},
       {"Name":"Paddle","Directory":"bundled/plugin.com.pot-app.paddle","Kind":"recognize","Enabled":false}]})";
    auto clone = current.at(4);
    clone.key = L"clone";
    current.push_back(clone);
    Check(!PreviewLegacy(base, current, text, bundle).changed);
    for (auto invalid : {R"({"schemaVersion":2,"Services":[]})", "{", R"({"Services":[{}]})"})
    {
        std::ofstream(legacy) << invalid;
        bool rejected = false;
        try
        {
            PreviewLegacy(base, current, text, bundle);
        }
        catch (...)
        {
            rejected = true;
        }
        Check(rejected && Read(base / "services.json") == before);
    }
    current.pop_back();
    Save(base, current);
    auto lite = Load(base, base.parent_path() / L"lite");
    for (size_t i = 0; i < lite.size(); ++i)
        Check(lite[i].deferredEnabled == current[i].enabled && !lite[i].enabled &&
              lite[i].plugin.entry.empty());
    std::swap(lite.at(0), lite.at(2));
    Save(base, lite);
    auto restored = Load(base, bundle);
    Check(restored.at(0).key == L"anki" && !restored.at(0).enabled &&
          restored.at(0).config == current[2].config && restored.at(2).key == L"google" &&
          restored.at(2).enabled && restored.at(4).enabled);
}
void CheckAdapter(Instance item, JsonObject request)
{
    int calls = 0;
    JsonObject sent;
    auto run = [&](std::string_view reply) {
        calls = 0;
        return RunWorker(
            item, request,
            [&](const JsonObject& http) {
                ++calls;
                sent = http;
                return Parse(reply);
            },
            {}, nullptr);
    };
    auto reject = [&](std::string_view reply, int expected = 1) {
        try
        {
            run(reply);
        }
        catch (...)
        {
            Check(calls == expected);
            return;
        }
        throw std::runtime_error("adapter accepted invalid data");
    };
    if (item.key == L"anki")
    {
        item.config = LR"({"deck":" Cards ","model":"OCR","front":"Word","back":"Meaning"})";
        request = Parse(R"({"source":"a&b\r\n<text>\rOK","target":""})");
        auto result = run(R"({"result":null,"error":"cannot create note because it is a duplicate"})");
        Check(calls == 1 && !result.GetNamedBoolean(L"saved") && result.GetNamedBoolean(L"duplicate"));
        auto note = sent.GetNamedObject(L"json").GetNamedObject(L"params").GetNamedObject(L"note");
        Check(note.GetNamedString(L"deckName") == L"Cards" && note.GetNamedString(L"modelName") == L"OCR" &&
              note.GetNamedObject(L"fields").GetNamedString(L"Word") == L"a&amp;b<br>&lt;text&gt;<br>OK" &&
              note.GetNamedObject(L"fields").GetNamedString(L"Meaning").empty() &&
              !note.GetNamedObject(L"options").GetNamedBoolean(L"allowDuplicate"));
        reject(R"({"result":null,"error":"cannot create note because it is empty"})");
        reject(R"({"result":42,"error":"cannot create note because it is a duplicate"})");
        reject(R"({"result":0,"error":null})");
        reject(R"({"result":42.5,"error":null})");
        item.config = LR"({"back":"front"})";
        reject("{}", 0);
        item.config = L"{}";
        request = Parse(R"({"source":" ","target":"word"})");
        reject("{}", 0);
    }
    else if (item.key == L"deepseek")
    {
        auto config = JsonObject::Parse(item.config);
        config.SetNamedValue(L"model", JsonValue::CreateStringValue(L" custom "));
        item.config = config.Stringify();
        request.SetNamedValue(L"from", JsonValue::CreateStringValue(L"auto"));
        reject(R"({"choices":[{"finish_reason":"length","message":{"content":"truncated"}}]})");
        auto body = sent.GetNamedObject(L"json");
        Check(body.GetNamedString(L"model") == L"custom" &&
              !std::wstring(body.Stringify()).contains(L"fixture") &&
              !std::wstring(body.Stringify()).contains(L"from auto"));
        reject(R"({"choices":[{"message":{"content":"  "}}]})");
        reject(R"({"choices":[]})");
        auto parts = run(
            R"({"choices":[{"message":{"content":[{"type":"text","text":"A"},{"type":"thinking","text":"hidden"},{"type":"text","text":"B"}]}}]})");
        Check(parts.GetNamedString(L"text") == L"AB");
    }
    else if (item.key == L"google")
    {
        reject(R"({"data":[[["partial"],[null]]]})");
        reject(R"({"data":[[]]})");
        reject(R"({"data":[[[" "]]]})");
        std::wstring longInput(666, L'测');
        request.SetNamedValue(L"text", JsonValue::CreateStringValue(longInput + L"\n第二段"));
        auto combined = run(R"({"data":[[["line"]]]})");
        Check(combined.GetNamedString(L"text") == L"line\nline" && calls == 2);
        request.SetNamedValue(L"text", JsonValue::CreateStringValue(std::wstring(12000, L'测')));
        reject("{}", 0);
    }
    else if (item.key == L"volcengine")
    {
        for (auto [text, expected] : {std::pair{L"日本語です", L"jp"},
                                      {L"한국어", L"kr"},
                                      {L"中文", L"zh"},
                                      {L"Привет", L"ru"},
                                      {L"مرحبا", L"ar"}})
        {
            request.SetNamedValue(L"text", JsonValue::CreateStringValue(text));
            request.SetNamedValue(L"language", JsonValue::CreateStringValue(L"auto"));
            run(R"({"audio":{"data":"OK"}})");
            Check(sent.GetNamedObject(L"json").GetNamedString(L"language") == winrt::hstring(expected));
        }
        item.config = LR"({"voice":" Custom "})";
        request.SetNamedValue(L"language", JsonValue::CreateStringValue(L"ja-JP"));
        reject(R"({"audio":{"data":""}})");
        Check(sent.GetNamedObject(L"json").GetNamedString(L"speaker") == L"Custom");
        reject(R"({"audio":{"data":false}})");
    }
    else
        throw std::runtime_error("unexpected adapter");
}
void CheckServices(std::vector<Instance> list)
{
    for (auto& item : list)
    {
        Check(!item.bundled && !item.plugin.entry.empty());
        Check(!item.enabled && item.config == L"{}" && item.plugin.archiveDigest.size() == 64);
        item.enabled = true;
        if (item.plugin.kind == L"recognize")
        {
            CheckOcr(item, true);
            continue;
        }
        JsonObject config;
        config.SetNamedValue(L"apiKey", JsonValue::CreateStringValue(Protect(L"fixture", true)));
        item.config = config.Stringify();
        auto request =
            Parse(R"({"text":"a + b","source":"<a>","target":"b","from":"en","to":"zh-CN","language":"en"})");
        int calls = 0;
        auto mock = [&](const JsonObject& http) {
            ++calls;
            std::wstring url(http.GetNamedString(L"url"));
            Check(Origin(url) == item.plugin.origins.at(0));
            if (item.key == L"google")
            {
                Check(url.ends_with(L"q=a%20%2B%20b") && http.GetNamedString(L"method") == L"GET");
                return Parse(R"({"data":[[["O"],["K"]]]})");
            }
            auto body = http.GetNamedObject(L"json");
            if (item.key == L"deepseek")
            {
                Check(http.GetNamedObject(L"headers").GetNamedString(L"Authorization") == L"Bearer fixture");
                Check(body.GetNamedArray(L"messages").GetAt(1).GetObject().GetNamedString(L"content") ==
                      L"a + b");
                return Parse(R"({"choices":[{"message":{"content":"OK"}}]})");
            }
            if (item.key == L"anki")
            {
                Check(body.GetNamedObject(L"params")
                          .GetNamedObject(L"note")
                          .GetNamedObject(L"fields")
                          .GetNamedString(L"Front") == L"&lt;a&gt;");
                return Parse(R"({"error":null,"result":23})");
            }
            Check(item.key == L"volcengine" && body.GetNamedString(L"language") == L"en");
            return Parse(R"({"audio":{"data":"OK"}})");
        };
        auto result = RunWorker(item, request, mock, {}, nullptr);
        Check(calls == 1);
        CheckAdapter(item, request);
        if (item.key == L"anki")
            Check(result.GetNamedBoolean(L"saved"));
        else
            Check(result.GetNamedString(item.key == L"volcengine" ? L"audio" : L"text") == L"OK");
    }
}
void CheckPackages(const fs::path& base, const fs::path& packages, const fs::path& bundle)
{
    std::vector<Instance> instances;
    for (const auto& file : fs::directory_iterator(packages))
    {
        if (file.path().extension() != L".vofplugin")
            continue;
        Install(
            file.path(), base, [](const Plugin&, size_t) { return true; }, {},
            [&](const Plugin& p) {
                Check(file.path().filename() == p.id + L"-" + p.version + L".vofplugin");
                Publish(base, instances, p, p.id.substr(p.id.rfind(L'.') + 1));
            });
    }
    auto installed = Load(base);
    Check(installed.size() == 5);
    CheckServices(installed);
    for (auto item : installed)
    {
        if (item.plugin.kind != L"recognize")
            continue;
        auto bin = base / L"mock";
        fs::create_directories(bin / L"engine");
        wchar_t path[32768]{};
        Check(GetModuleFileName(nullptr, path, 32768) != 0);
        fs::copy_file(path, bin / L"engine/PaddleOCR-json.exe");
        fs::copy_file(item.plugin.entry, bin / L"worker.exe");
        item.plugin.entry = bin / L"worker.exe";
        item.enabled = true;
        CheckOcr(item, false);
    }
    if (!bundle.empty())
    {
        Check(!fs::exists(bundle / L"plugins"));
        fs::copy(base / L"plugins", bundle / L"plugins", fs::copy_options::recursive);
    }
}
void TestMigration(const fs::path& bundle, const fs::path& base, const fs::path& root)
{
    fs::create_directories(bundle);
    fs::copy_file(root / L"packaging/services.defaults.json", bundle / L"services.defaults.json");
    auto defaults = Parse(Read(bundle / L"services.defaults.json"));
    for (auto row : defaults.GetNamedArray(L"instances"))
    {
        auto obj = row.GetObject();
        auto id = obj.GetNamedString(L"id");
        auto target = bundle / L"plugins" / id.c_str() / obj.GetNamedString(L"version").c_str();
        fs::create_directories(target);
        // Migration needs only the service kind, required fields and network boundary.
        auto manifest =
            Parse(R"({"schemaVersion":1,"apiVersion":1,"name":"Fixture","entry":"main.js","runtime":"js"})");
        manifest.SetNamedValue(L"id", obj.GetNamedValue(L"id"));
        manifest.SetNamedValue(L"version", obj.GetNamedValue(L"version"));
        auto key = obj.GetNamedString(L"key");
        auto kind = key == L"paddle"       ? L"recognize"
                    : key == L"anki"       ? L"collection"
                    : key == L"volcengine" ? L"tts"
                                           : L"translate";
        manifest.SetNamedValue(L"kind", JsonValue::CreateStringValue(kind));
        if (key != L"paddle")
            manifest.SetNamedValue(L"permissions", Parse(R"({"origins":["https://example.org"]})"));
        if (key == L"deepseek")
            manifest.SetNamedValue(
                L"settings",
                JsonArray::Parse(LR"([{"key":"apiKey","label":"Key","type":"secret","required":true}])"));
        if (key == L"paddle")
        {
            auto bin = target / L"bin/win-x64";
            fs::create_directories(bin);
            wchar_t path[32768]{};
            Check(GetModuleFileName(nullptr, path, 32768) != 0);
            fs::copy_file(path, bin / L"worker.exe");
            manifest.SetNamedValue(L"runtime", JsonValue::CreateStringValue(L"native"));
            manifest.SetNamedValue(L"entry", JsonValue::CreateStringValue(L"bin/win-x64/worker.exe"));
        }
        else
            std::ofstream(target / L"main.js") << "// migration fixture";
        std::ofstream(target / L"plugin.json") << winrt::to_string(manifest.Stringify());
    }
    auto list = Load(base, bundle);
    Check(list.size() == 5 && !list[2].enabled && list[4].enabled);
    Save(base, list);
    list = Load(base, bundle);
    CheckMigration(bundle, base, list);
    for (auto& item : list)
        Check(item.bundled && !item.plugin.entry.empty());
    Save(base, {});
    Check(Load(base, bundle).empty());
}
} // namespace
int wmain(int argc, wchar_t** argv)
{
    if (argc == 4 && std::wstring_view(argv[1]) == L"--use_angle_cls=true")
    {
        std::cout << "OCR init completed." << std::endl;
        std::string line;
        if (!std::getline(std::cin, line) || !line.starts_with("{\"image_base64\":\"Qk") ||
            !line.ends_with("\"}"))
            return 2;
        constexpr DWORD offset = sizeof("{\"image_base64\":\"") - 1;
        std::vector<BYTE> decoded(54 + 640 * 130 * 4);
        DWORD size = DWORD(decoded.size());
        if (!CryptStringToBinaryA(line.data() + offset, DWORD(line.size()) - offset - 2, CRYPT_STRING_BASE64,
                                  decoded.data(), &size, nullptr, nullptr) ||
            size != decoded.size() || decoded.back() != 255)
            return 3;
        BITMAPINFOHEADER header{};
        memcpy(&header, decoded.data() + sizeof(BITMAPFILEHEADER), sizeof(header));
        if (header.biWidth != 640 || header.biHeight != -130 || header.biBitCount != 32)
            return 4;
        std::cout << R"({"data":[{"text":"MOCK"},{"text":"2026"}]})" << std::endl;
        return 0;
    }
    winrt::init_apartment();
    auto temp = fs::current_path() / (L"bundled-" + std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(temp))
        return 1;
    int status = 1;
    try
    {
        if ((argc == 3 || argc == 4) && std::wstring_view(argv[1]) == L"--packages")
            CheckPackages(temp, argv[2], argc == 4 ? fs::path(argv[3]) : fs::path{});
        else if (argc == 3 && std::wstring_view(argv[1]) == L"--migration")
            TestMigration(temp / L"app", temp / L"user", argv[2]);
        else if (argc == 2)
            CheckOcr(Load(temp, argv[1]).at(4), true);
        else
            throw 1;
        status = 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << std::endl;
    }
    catch (...)
    {
    }
    std::error_code ec;
    fs::remove_all(temp, ec);
    return status;
}
