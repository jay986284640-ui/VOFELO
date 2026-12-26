#include <vofelo/controls/appearance.hpp>
#include <vofelo/controls/toolbar.hpp>
#include <vofelo/translation/window.hpp>
#include <vofelo/ocr/picture.hpp>
#include <windowsx.h>
#include <algorithm>
#include <commctrl.h>
#include <fstream>
namespace vofelo::translation
{
using namespace extensions;
using namespace winrt::Windows::Data::Json;
namespace
{
struct Language
{
    const wchar_t* code;
    const wchar_t* label;
};
constexpr Language languages[] = {{L"auto", L"自动检测"}, {L"zh-CN", L"简体中文"}, {L"zh-TW", L"繁体中文"},
                                  {L"en", L"英语"},       {L"ja", L"日语"},        {L"ko", L"韩语"},
                                  {L"fr", L"法语"},       {L"es", L"西班牙语"},    {L"ar", L"阿拉伯语"},
                                  {L"ru", L"俄语"}};
std::wstring Value(HWND hwnd, int id)
{
    auto edit = GetDlgItem(hwnd, id);
    std::wstring s(size_t(GetWindowTextLength(edit)) + 1, 0);
    s.resize(GetWindowText(edit, s.data(), int(s.size())));
    return s;
}
bool Copy(HWND hwnd, const std::wstring& text)
{
    if (text.empty())
        return false;
    auto bytes = (text.size() + 1) * sizeof(wchar_t);
    auto data = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!data)
        return false;
    if (auto p = GlobalLock(data))
    {
        memcpy(p, text.c_str(), bytes);
        GlobalUnlock(data);
        if (OpenClipboard(hwnd))
        {
            bool ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data);
            CloseClipboard();
            if (ok)
                return true;
        }
    }
    GlobalFree(data);
    return false;
}
} // namespace
Window::~Window()
{
    if (window_)
        DestroyWindow(window_);
    Cancel();
}
void Window::Cancel()
{
    ++epoch_;
    collection_ = {};
    for (auto& job : jobs_)
        job.stop.request_stop();
    StopSpeech();
}
void Window::StopSpeech()
{
    for (auto& job : jobs_)
        if (job.kind == L"tts" || job.kind == L"source")
            job.stop.request_stop();
    playback_.Stop();
    if (window_ && GetDlgItem(window_, 518) && Value(window_, 518) == text_(L"正在朗读…"))
        SetDlgItemText(window_, 518, L"");
}
void Window::Preferences(const std::wstring& settings)
{
    proxy_ = ReadProxy(settings);
    target_ = JsonObject::Parse(settings).GetNamedString(L"TranslationTarget", L"zh-CN");
    if (target_ == L"zh_cn")
        target_ = L"zh-CN";
    if (target_ == L"zh_tw")
        target_ = L"zh-TW";
}
void Window::RestoreChoices()
{
    try
    {
        auto prefs = Parse(Read(root_ / L"service-view.json", 65536));
        ocrKey_ = prefs.GetNamedString(L"service", L"");
        ocrLanguage_ = prefs.GetNamedString(L"language", L"auto");
        model_ = prefs.GetNamedString(L"model", L"");
        target_ = prefs.GetNamedString(L"target", winrt::hstring(target_));
    }
    catch (...)
    {
    }
}
void Window::SaveChoices()
{
    JsonObject doc;
    auto put = [&](const wchar_t* key, const std::wstring& value) {
        doc.SetNamedValue(key, JsonValue::CreateStringValue(value));
    };
    put(L"service", ocrKey_);
    put(L"language", ocrLanguage_);
    put(L"model", model_);
    put(L"target", target_);
    auto bytes = winrt::to_string(doc.Stringify());
    if (bytes.size() > 65536)
        throw E_INVALIDARG;
    fs::create_directories(root_);
    auto temp = root_ / L"service-view.tmp";
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    file.exceptions(std::ios::badbit | std::ios::failbit);
    file.write(bytes.data(), std::streamsize(bytes.size()));
    file.close();
    winrt::check_bool(MoveFileEx(temp.c_str(), (root_ / L"service-view.json").c_str(),
                                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH));
}
void Window::Open(const fs::path& root, imaging::Text text, const std::wstring& source, imaging::Image image)
{
    Cancel();
    root_ = root;
    text_ = std::move(text);
    RestoreChoices();
    if (window_ && bool(image_) != bool(image))
        DestroyWindow(window_);
    image_ = std::move(image);
    if (!window_ && !CreateDialogParam(GetModuleHandle(nullptr), MAKEINTRESOURCE(500), nullptr, Proc,
                                       reinterpret_cast<LPARAM>(this)))
        throw E_FAIL;
    ResetResults();
    SetDlgItemText(window_, 506, source.c_str());
    UpdateInput();
    Position();
    ShowWindow(window_, SW_RESTORE);
    SetForegroundWindow(window_);
    InvalidateRect(window_, nullptr, TRUE);
    if (image_ || !source.empty())
        Start(image_ ? L"recognize" : L"translate");
    else
        SetFocus(GetDlgItem(window_, 506));
}
void Window::UpdateInput()
{
    if (image_)
        return;
    auto input = Value(window_, 506);
    EnableWindow(GetDlgItem(window_, 508), !input.empty());
    EnableWindow(GetDlgItem(window_, 510), !input.empty());
    UpdateScroll(GetDlgItem(window_, 506));
    bool hasWords = input.find_first_not_of(L" \t\r\n") != input.npos;
    for (int id : {509, 511})
        EnableWindow(GetDlgItem(window_, id), hasWords);
}
void Window::CopyResult(bool source)
{
    bool success = false;
    if (source && image_)
    {
        imaging::View view(image_.get());
        BITMAP b{};
        if (GetObject(image_.get(), sizeof(b), &b))
            success = imaging::Copy(window_, imaging::CopyRegion(view.get(), {0, 0, b.bmWidth, b.bmHeight}));
    }
    else
    {
        if (!IsWindowEnabled(GetDlgItem(window_, source ? 508 : 514)))
            return;
        success = Copy(window_, Value(window_, source ? 506 : 513));
    }
    auto failure = text_(source && image_ ? L"无法复制图像" : L"无法复制文本");
    if (!success || Value(window_, 518) == failure)
        SetDlgItemText(window_, 518, success ? L"" : failure.c_str());
}
void Window::ResetResults()
{
    submitted_.clear();
    SetDlgItemText(window_, 513, L"");
    SetDlgItemText(window_, 518, L"");
    ComboBox_ResetContent(GetDlgItem(window_, 512));
    results_.clear();
    services_.clear();
    valid_.clear();
    BuildCards();
    Update();
}
std::wstring Window::LanguageCode(int id) const
{
    auto value = Value(window_, id);
    // Keep editable language tags for plugins beyond the built-in list.
    for (const auto& language : languages)
        if (value == text_(language.label))
            return language.code;
    return value;
}
void Window::Configure()
{
    auto label = [&](int id, const wchar_t* key) { SetDlgItemText(window_, id, text_(key).c_str()); };
    SetWindowText(window_, text_(image_ ? L"文字识别" : L"翻译").c_str());
    label(IDCANCEL, L"关闭");
    label(502, L"交换语言");
    label(504, L"置顶窗口");
    label(505, L"外接服务");
    label(508, image_ ? L"复制图片" : L"复制原文");
    label(509, L"朗读原文");
    label(510, L"清空");
    label(511, image_ ? L"重新识别" : L"翻译");
    label(514, image_ ? L"复制文本" : L"复制译文");
    label(515, L"朗读译文");
    label(516, L"添加到单词本");
    label(517, L"翻译");
    ShowWindow(GetDlgItem(window_, 517), image_ ? SW_SHOW : SW_HIDE);
    using controls::Icon;
    auto icon = [&](int id, Icon symbol) { controls::ToolButton(GetDlgItem(window_, id), symbol); };
    controls::HeaderButton(GetDlgItem(window_, 504), Icon::Pin);
    controls::HeaderButton(GetDlgItem(window_, 505), Icon::PlugConnected);
    controls::HeaderButton(GetDlgItem(window_, IDCANCEL), Icon::Dismiss);
    icon(502, Icon::Swap);
    icon(508, Icon::CopyPlain);
    icon(509, Icon::Speaker2);
    icon(510, Icon::Delete);
    icon(511, image_ ? Icon::ArrowClockwise : Icon::Translate);
    icon(514, Icon::CopyPlain);
    icon(515, Icon::Speaker2);
    icon(516, Icon::Bookmark);
    icon(517, Icon::Translate);
    for (int id : {501, 503})
    {
        auto box = GetDlgItem(window_, id);
        std::wstring value = id == 503 ? target_ : image_ ? ocrLanguage_ : L"auto";
        int selected = -1;
        for (const auto& language : languages)
        {
            if (id == 503 && std::wstring_view(language.code) == L"auto")
                continue;
            int index = ComboBox_AddString(box, text_(language.label).c_str());
            if (value == language.code)
                selected = index;
        }
        if (selected >= 0)
            ComboBox_SetCurSel(box, selected);
        else
            SetWindowText(box, value.c_str());
        ComboBox_SetEditSel(box, 0, 0);
    }
    if (image_)
    {
        ShowWindow(GetDlgItem(window_, 507), SW_SHOW);
        for (int id : {502, 503, 506, 509, 510})
            ShowWindow(GetDlgItem(window_, id), SW_HIDE);
        ShowWindow(GetDlgItem(window_, 519), SW_SHOW);
        SetDlgItemText(window_, 519, model_.c_str());
        SendDlgItemMessage(window_, 519, CB_LIMITTEXT, 128, 0);
        SendDlgItemMessage(window_, 519, CB_SETCUEBANNER, 0,
                           reinterpret_cast<LPARAM>(text_(L"服务默认").c_str()));
    }
    controls::Toolbar(window_);
    if (!SetWindowSubclass(window_, Background, 1, reinterpret_cast<DWORD_PTR>(this)))
        throw E_FAIL;
    monitor_ = nullptr;
    configured_ = true;
    if (!image_)
        SetWindowLongPtr(window_, GWL_STYLE, GetWindowLongPtr(window_, GWL_STYLE) | WS_THICKFRAME);
    SetTimer(window_, 1, 80, nullptr);
}
SIZE Window::Minimum(RECT work) const
{
    auto dpi = GetDpiForWindow(window_);
    RECT frame{0, 0, MulDiv(image_ ? 630 : 410, dpi, 96), MulDiv(image_ ? 310 : 470, dpi, 96)};
    AdjustWindowRectExForDpi(&frame, DWORD(GetWindowLongPtr(window_, GWL_STYLE)), FALSE,
                             DWORD(GetWindowLongPtr(window_, GWL_EXSTYLE)), GetDpiForWindow(window_));
    return {std::min(frame.right - frame.left, work.right - work.left),
            std::min(frame.bottom - frame.top, work.bottom - work.top)};
}
void Window::Position()
{
    POINT p{};
    GetCursorPos(&p);
    MONITORINFO monitor{sizeof(monitor)};
    auto screen = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfo(screen, &monitor);
    RECT r{};
    GetWindowRect(window_, &r);
    auto work = monitor.rcWork;
    int width = r.right - r.left, height = r.bottom - r.top;
    bool crossing = MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST) != screen;
    if (crossing)
    {
        // Let the per-monitor dialog manager update its font and controls before clamping
        // the final frame. Its automatic resize runs inside the first SetWindowPos.
        SetWindowPos(window_, nullptr, work.left + (work.right - work.left - width) / 2,
                     work.top + (work.bottom - work.top - height) / 2, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (crossing || screen != monitor_)
    {
        auto size = Minimum(work);
        width = size.cx;
        height = size.cy;
        monitor_ = screen;
    }
    width = std::min<int>(width, work.right - work.left);
    height = std::min<int>(height, work.bottom - work.top);
    auto x = image_ ? (work.left + work.right - width) / 2 : p.x + 10,
         y = image_ ? (work.top + work.bottom - height) / 2 : p.y + 15;
    SetWindowPos(window_, nullptr, std::max(work.left, std::min(x, work.right - width)),
                 std::max(work.top, std::min(y, work.bottom - height)), width, height,
                 SWP_NOZORDER | SWP_FRAMECHANGED);
    Resize();
}
void Window::Start(const std::wstring& kind)
{
    auto input = Value(window_, 506);
    std::wstring out;
    auto from = LanguageCode(501), to = LanguageCode(503);
    bool recognize = kind == L"recognize", translate = kind == L"translate",
         speech = kind == L"tts" || kind == L"source";
    auto box = GetDlgItem(window_, 512);
    auto selected = ComboBox_GetCurSel(box);
    const bool collection = kind == L"collection";
    if ((translate || kind == L"source") && input.find_first_not_of(L" \t\r\n") == input.npos)
        return;
    if (collection || kind == L"tts")
    {
        if (selected < 0 || selected >= int(valid_.size()) || !valid_[selected] ||
            (collection && !collection_.CanSave(results_[selected])))
            return;
        // A card belongs to the submitted text and language pair, even after an edit.
        input = submitted_;
        from = submittedFrom_;
        to = submittedTo_;
        out = results_[selected];
    }
    if (translate || recognize)
        Cancel();
    else if (speech)
        StopSpeech();
    if (translate)
        target_ = to;
    if (image_)
        to = target_;
    if (translate || recognize)
    {
        submitted_ = input;
        submittedFrom_ = from;
        submittedTo_ = to;
    }
    if (translate)
        SaveChoices();
    if (recognize)
    {
        if (selected >= 0 && selected < int(services_.size()))
            ocrKey_ = services_[selected].key;
        ocrLanguage_ = from;
        model_ = Value(window_, 519);
    }
    SetDlgItemText(window_, 518, L"");
    std::vector<Instance> list;
    for (auto& item : Load(root_))
        if (item.enabled && item.plugin.kind == (speech ? L"tts" : kind))
            list.push_back(item);
    if (translate || recognize)
    {
        services_ = list;
        results_.assign(list.size(), L"");
        valid_.assign(list.size(), false);
        BuildCards();
        ComboBox_ResetContent(box);
        for (auto& item : list)
            ComboBox_AddString(box, item.name.c_str());
        selected = 0;
        if (recognize)
            for (int i = 0; i < int(list.size()); ++i)
                if (list[i].key == ocrKey_)
                    selected = i;
        ComboBox_SetCurSel(box, selected);
        if (recognize)
            Resize();
        SetDlgItemText(window_, 513, L"");
        Update();
    }
    if (list.empty())
    {
        auto key = recognize   ? L"没有启用的文字识别服务。请在外接服务中启用一个插件。"
                   : translate ? L"没有启用的翻译插件，请先到外接服务中启用插件。"
                   : speech    ? L"没有启用的语音合成插件。"
                               : L"请在「外接服务 → 单词本」添加并启用一个插件。";
        if (translate || recognize)
        {
            SetDlgItemText(window_, 513, text_(key).c_str());
            ShowWindow(GetDlgItem(window_, 513), SW_SHOWNA);
            UpdateScroll(GetDlgItem(window_, 513));
        }
        else
            MessageBox(window_, text_(key).c_str(), L"VOFELO", MB_ICONINFORMATION);
        return;
    }
    std::shared_ptr<Picture> picture;
    if (recognize)
    {
        ocrKey_ = list.at(selected).key;
        SaveChoices();
        auto& plugin = list.at(selected).plugin;
        auto prompt = text_(L"将选区图片发送给已启用的远程 OCR 插件，继续？") + L"\n" +
                      list.at(selected).name + L" · " + plugin.name + L" (" + plugin.id + L")";
        for (auto& origin : plugin.origins)
            prompt += L"\n" + origin;
        const auto request = epoch_;
        auto image = image_;
        if (!(list.at(selected).bundled && plugin.id == L"org.vofelo.paddle" && plugin.origins.empty()))
        {
            // MessageBox pumps messages. A newer capture or window close revokes this prompt.
            auto answer = MessageBox(window_, prompt.c_str(), L"VOFELO", MB_YESNO | MB_DEFBUTTON2);
            if (request != epoch_ || image != image_)
                return;
            if (answer != IDYES)
            {
                results_[selected] = text_(L"已取消识别，图片未发送。");
                Update();
                return;
            }
        }
        picture = ocr::Snapshot(image.get());
    }
    JsonObject data;
    auto put = [&](auto key, const std::wstring& value) {
        data.SetNamedValue(key, JsonValue::CreateStringValue(value));
    };
    put(L"from", from);
    put(L"to", to);
    if (recognize)
    {
        put(L"language", from);
        put(L"model", model_);
    }
    else if (speech)
    {
        put(L"text", kind == L"source" ? input : out);
        put(L"language", kind == L"source" || image_ ? from : to);
    }
    else if (translate)
        put(L"text", input);
    else
    {
        put(L"source", image_ ? out : input);
        put(L"target", image_ ? L"" : out);
    }
    for (int i = 0; i < int(list.size()); ++i)
    {
        if (recognize && i != selected)
            continue;
        auto config = JsonObject::Parse(list[i].config);
        bool ready = std::ranges::none_of(list[i].plugin.fields,
                                          [&](const auto& f) { return f.required && !config.HasKey(f.key); });
        if (!ready)
        {
            if (translate || recognize)
                results_[i] = text_(L"服务配置无效") + L" · " + text_(L"外接服务");
            else if (collection)
            {
                // Never forward the entry to a different vocabulary service on configuration failure.
                SetDlgItemText(window_, 518, (list[i].name + L" · " + text_(L"服务配置无效")).c_str());
                return;
            }
            else
                MessageBox(window_, text_(L"服务配置无效").c_str(), L"VOFELO", MB_ICONWARNING);
            continue;
        }
        std::stop_source cancel;
        if (translate || recognize)
            results_[i] = text_(translate ? L"翻译中…" : L"识别中…");
        if (collection && !collection_.Begin(out))
            return;
        try
        {
            auto job = std::async(
                std::launch::async,
                [item = list[i], usage = Hold(list[i].plugin), payload = std::wstring(data.Stringify()),
                 picture, proxy = proxy_, token = cancel.get_token()]() -> Answer {
                    winrt::init_apartment();
                    struct Apartment
                    {
                        ~Apartment()
                        {
                            winrt::uninit_apartment();
                        }
                    } apartment;
                    auto response = Invoke(item, JsonObject::Parse(payload), token, picture.get(), proxy);
                    if (item.plugin.kind == L"collection")
                        return {{},
                                {},
                                response.GetNamedBoolean(L"saved") ? vocabulary::State::Saved
                                                                   : vocabulary::State::Duplicate};
                    if (item.plugin.kind == L"tts")
                        return {{}, vofelo::speech::Decode(std::wstring(response.GetNamedString(L"audio")))};
                    return {std::wstring(response.GetNamedString(L"text")), {}};
                });
            jobs_.push_back({std::move(job), cancel, epoch_, i, kind});
        }
        catch (...)
        {
            if (!collection)
                throw;
            collection_.Finish(vocabulary::State::Unconfirmed);
            SetDlgItemText(window_, 518, text_(L"收藏未确认。请检查单词本后重试。").c_str());
            Update();
            return;
        }
        if (collection)
        {
            SetDlgItemText(window_, 518, text_(L"正在收藏…").c_str());
            Update();
        }
        if (!translate)
            break;
    }
    if (translate || recognize)
        Update();
}
void Window::Update()
{
    auto updateSave = [&](HWND parent, int id, int slot) {
        using vocabulary::State;
        const bool valid = slot >= 0 && slot < int(valid_.size()) && valid_[slot];
        const auto state = valid ? collection_.Status(results_[slot]) : State::Ready;
        const auto* key = state == State::Saved         ? L"已收藏"
                          : state == State::Duplicate   ? L"已存在"
                          : state == State::Saving      ? L"正在收藏…"
                          : state == State::Unconfirmed ? L"重试收藏"
                                                        : L"添加到单词本";
        auto label = text_(key);
        if (Value(parent, id) != label)
            SetDlgItemText(parent, id, label.c_str());
        controls::ToolButton(GetDlgItem(parent, id),
                             state == State::Saved || state == State::Duplicate ? controls::Icon::Checkmark
                             : state == State::Unconfirmed ? controls::Icon::ArrowClockwise
                                                           : controls::Icon::Bookmark);
        EnableWindow(GetDlgItem(parent, id), valid && collection_.CanSave(results_[slot]));
    };
    if (panel_)
        for (int i = 0; i < int(results_.size()); ++i)
        {
            int id = 1000 + i * 5;
            for (int j : {1, 2})
                EnableWindow(GetDlgItem(panel_, id + j), valid_[i]);
            updateSave(panel_, id + 3, i);
            if (Value(panel_, id + 4) != results_[i])
            {
                SetDlgItemText(panel_, id + 4, results_[i].c_str());
                UpdateScroll(GetDlgItem(panel_, id + 4));
            }
        }
    int index = ComboBox_GetCurSel(GetDlgItem(window_, 512));
    bool available = index >= 0 && index < int(valid_.size()) && valid_[index];
    for (int id : {514, 515, 517})
        EnableWindow(GetDlgItem(window_, id), available);
    updateSave(window_, 516, index);
    if (index >= 0 && index < int(results_.size()) && Value(window_, 513) != results_[index])
    {
        SetDlgItemText(window_, 513, results_[index].c_str());
        UpdateScroll(GetDlgItem(window_, 513));
    }
}
void Window::Poll()
{
    if (playback_.FinishIfDone() && Value(window_, 518) == text_(L"正在朗读…"))
        SetDlgItemText(window_, 518, L"");
    for (auto it = jobs_.begin(); it != jobs_.end();)
    {
        if (it->answer.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
        {
            ++it;
            continue;
        }
        auto job = std::move(*it);
        it = jobs_.erase(it);
        if (job.epoch != epoch_ || job.stop.stop_requested())
            continue;
        bool content = job.kind == L"translate" || job.kind == L"recognize";
        try
        {
            auto result = job.answer.get();
            if (content)
            {
                results_.at(job.slot) = std::move(result.text);
                valid_.at(job.slot) = true;
                Update();
            }
            else if (job.kind == L"collection")
            {
                collection_.Finish(result.collection);
                Update();
                auto key = result.collection == vocabulary::State::Duplicate ? L"单词本中已有此词条。"
                                                                             : L"已添加到单词本";
                SetDlgItemText(window_, 518, text_(key).c_str());
            }
            else
            {
                playback_.Play(std::move(result.audio));
                if (Value(window_, 518).empty())
                    SetDlgItemText(window_, 518, text_(L"正在朗读…").c_str());
            }
        }
        catch (...)
        {
            if (content)
            {
                results_.at(job.slot) = text_(L"插件执行失败");
                Update();
            }
            else if (job.kind == L"collection")
            {
                collection_.Finish(vocabulary::State::Unconfirmed);
                Update();
                SetDlgItemText(window_, 518, text_(L"收藏未确认。请检查单词本后重试。").c_str());
            }
            else
                SetDlgItemText(window_, 518, text_(L"插件执行失败").c_str());
        }
    }
}
bool Window::Filter(MSG& msg)
{
    if (!window_ || (msg.hwnd != window_ && !IsChild(window_, msg.hwnd)))
        return false;
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && msg.hwnd == GetDlgItem(window_, 506) &&
        GetKeyState(VK_SHIFT) >= 0)
    {
        SendMessage(window_, WM_COMMAND, 511, 0);
        return true;
    }
    return IsDialogMessage(window_, &msg) != FALSE;
}
INT_PTR CALLBACK Window::Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_INITDIALOG)
    {
        auto self = reinterpret_cast<Window*>(l);
        self->window_ = hwnd;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, l);
    }
    auto self = reinterpret_cast<Window*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (!self)
        return FALSE;
    try
    {
        return self->Message(hwnd, msg, w, l);
    }
    catch (...)
    {
        MessageBox(hwnd, self->text_(L"操作失败").c_str(), L"VOFELO", MB_ICONWARNING);
        return TRUE;
    }
}
INT_PTR Window::Message(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg)
    {
    case WM_INITDIALOG:
        controls::ThemeDialog(window_);
        Configure();
        return TRUE;
    case WM_SIZE:
        if (configured_ && w != SIZE_MINIMIZED)
            Resize();
        return TRUE;
    case WM_GETMINMAXINFO:
        if (configured_)
        {
            MONITORINFO info{sizeof(info)};
            if (!GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info))
                return FALSE;
            auto size = Minimum(info.rcWork);
            reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {size.cx, size.cy};
            return TRUE;
        }
        break;
    case WM_TIMER:
        Poll();
        return TRUE;
    case WM_DRAWITEM:
        if (w == 507 && image_)
        {
            auto draw = reinterpret_cast<DRAWITEMSTRUCT*>(l);
            auto r = draw->rcItem;
            BITMAP b{};
            GetObject(image_.get(), sizeof(b), &b);
            auto scale = std::min(double(r.right) / b.bmWidth, double(r.bottom) / b.bmHeight);
            int width = int(scale * b.bmWidth), height = int(scale * b.bmHeight);
            imaging::View view(image_.get());
            int saved = SaveDC(draw->hDC);
            auto palette = controls::CurrentAppearance();
            SetDCBrushColor(draw->hDC, palette.highContrast ? GetSysColor(COLOR_WINDOW)
                                       : palette.dark       ? RGB(39, 39, 42)
                                                            : RGB(255, 255, 255));
            FillRect(draw->hDC, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            SetLayout(draw->hDC, GetLayout(draw->hDC) | LAYOUT_BITMAPORIENTATIONPRESERVED);
            SetStretchBltMode(draw->hDC, HALFTONE);
            StretchBlt(draw->hDC, (r.right - width) / 2, (r.bottom - height) / 2, width, height, view.get(),
                       0, 0, b.bmWidth, b.bmHeight, SRCCOPY);
            RestoreDC(draw->hDC, saved);
            return TRUE;
        }
        break;
    case WM_ACTIVATEAPP:
        if (!w && !modal_ && IsWindowEnabled(hwnd) && IsDlgButtonChecked(hwnd, 504) != BST_CHECKED)
            PostMessage(hwnd, WM_APP + 8, 0, 0);
        return FALSE;
    case WM_APP + 8: {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid && pid != GetCurrentProcessId() && !modal_ && IsWindowEnabled(hwnd) &&
            IsDlgButtonChecked(hwnd, 504) != BST_CHECKED)
            DestroyWindow(hwnd);
        return TRUE;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return TRUE;
    case WM_NCDESTROY:
        Cancel();
        window_ = nullptr;
        configured_ = false;
        panel_ = nullptr;
        image_.reset();
        break;
    case WM_COMMAND:
        switch (LOWORD(w))
        {
        case IDCANCEL:
            DestroyWindow(hwnd);
            break;
        case 502: {
            auto from = Value(hwnd, 501), to = Value(hwnd, 503);
            if (LanguageCode(501) != L"auto")
            {
                SetDlgItemText(hwnd, 501, to.c_str());
                SetDlgItemText(hwnd, 503, from.c_str());
            }
            break;
        }
        case 504:
            SetWindowPos(hwnd, IsDlgButtonChecked(hwnd, 504) == BST_CHECKED ? HWND_TOPMOST : HWND_NOTOPMOST,
                         0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            break;
        case 505: {
            Cancel();
            ResetResults();
            modal_ = true;
            try
            {
                Manage(hwnd, root_, text_);
            }
            catch (...)
            {
                modal_ = false;
                throw;
            }
            modal_ = false;
            break;
        }
        case 506:
            if (HIWORD(w) == EN_CHANGE && !image_)
            {
                UpdateInput();
                if (submitted_.empty())
                    StopSpeech();
                else if (Value(hwnd, 506) != submitted_)
                {
                    Cancel();
                    ResetResults();
                }
            }
            break;
        case 508:
            CopyResult(true);
            break;
        case 509:
            Start(L"source");
            break;
        case 510:
            Cancel();
            ResetResults();
            SetDlgItemText(hwnd, 506, L"");
            UpdateInput();
            break;
        case 511:
            Start(image_ ? L"recognize" : L"translate");
            break;
        case 512:
            if (HIWORD(w) == CBN_SELCHANGE)
            {
                if (image_)
                {
                    Cancel();
                    results_.assign(services_.size(), L"");
                    valid_.assign(services_.size(), false);
                    SetDlgItemText(hwnd, 518, L"");
                }
                Update();
            }
            break;
        case 514:
            CopyResult(false);
            break;
        case 515:
            Start(L"tts");
            break;
        case 516:
            Start(L"collection");
            break;
        case 517: {
            auto index = ComboBox_GetCurSel(GetDlgItem(hwnd, 512));
            if (image_ && index >= 0 && index < int(valid_.size()) && valid_[index])
            {
                auto content = results_[index];
                Open(root_, text_, content);
            }
            break;
        }
        default:
            return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}
} // namespace vofelo::translation
