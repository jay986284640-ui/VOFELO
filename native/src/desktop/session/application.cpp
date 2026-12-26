#include <vofelo/controls/appearance.hpp>
#include <vofelo/desktop/session.hpp>
#include <vofelo/capture/selection.hpp>
#include <vofelo/editor/window.hpp>
#include <vofelo/history/recent.hpp>
#include <vofelo/pin/window.hpp>
#include <vofelo/translation/window.hpp>
#include <vofelo/translation/selection.hpp>
#include <vofelo/recording/session.hpp>
#include <vofelo/long_capture/session.hpp>
#include <vofelo/settings/window.hpp>
#include <vofelo/extensions/manage.hpp>
#include "../startup/login.hpp"
#include "../tray/icon.hpp"
#include <shlobj.h>
#include <memory>
#include <stdexcept>
#include <utility>
namespace vofelo::desktop
{
namespace
{
constexpr UINT_PTR kTimer = 1;
constexpr auto kClass = L"VOFELO.Native.Host";
constexpr auto kHint = L"拖动选择或移动区域，Enter 编辑，Ctrl+C 复制，Esc 取消";
struct Handle
{
    HANDLE value;
    ~Handle()
    {
        if (value)
            CloseHandle(value);
    }
};
settings::Paths Locate(bool isolated)
{
    std::filesystem::path user;
    if (isolated)
    {
        wchar_t temp[32768]{};
        auto n = GetEnvironmentVariable(L"LOCALAPPDATA", temp, static_cast<DWORD>(std::size(temp)));
        if (!n || n >= std::size(temp))
            throw std::runtime_error("Test profile");
        user = std::filesystem::path(temp) / L"VOFELO-Test";
    }
    else
    {
        PWSTR local = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
            throw std::runtime_error("Profile");
        std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> guard(local, CoTaskMemFree);
        user = std::filesystem::path(local) / L"VOFELO";
    }
    return {user, std::filesystem::path(Executable()).parent_path()};
}
class App
{
  public:
    explicit App(bool isolated)
        : isolated_(isolated), paths_(Locate(isolated)), login_(isolated ? std::wstring{} : Executable()),
          active_(settings::Load(paths_)), text_(active_.language),
          settings_({[this](const auto& prefs, std::optional<bool> login) { return Commit(prefs, login); },
                     [this](const std::wstring& theme) {
                         auto current = active_;
                         current.theme = theme;
                         settings::Save(paths_, current);
                         active_ = std::move(current);
                         controls::SetTheme(active_.theme);
                     },
                     [this](HWND owner) {
                         extensions::Manage(owner, paths_.File().parent_path(),
                                            [this](const wchar_t* key) { return std::wstring(text_(key)); });
                     },
                     [this](HWND owner, std::wstring& draft) {
                         extensions::EditProxy(
                             owner, draft, [this](const wchar_t* key) { return std::wstring(text_(key)); });
                     }})
    {
    }
    ~App()
    {
        if (host_)
        {
            ClearKeys();
            tray_.Close();
            DestroyWindow(host_);
        }
    }
    int Loop(HANDLE activate, bool show)
    {
        controls::SetDialogRtl(text_.Rtl());
        controls::SetTheme(active_.theme);
        auto module = GetModuleHandle(nullptr);
        WNDCLASS wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = module;
        wc.lpszClassName = kClass;
        if (!RegisterClass(&wc))
            throw std::runtime_error("Class");
        host_ = CreateWindow(kClass, isolated_ ? L"VOFELO Native Test" : L"VOFELO Native", WS_POPUP, 0, 0, 0,
                             0, nullptr, nullptr, module, this);
        if (!host_)
            throw std::runtime_error("Host");
        tray_.Open(host_, LoadIcon(module, MAKEINTRESOURCE(101)));
        history_.Enable(active_.history);
        RegisterKeys();
        startupAvailable_ = login_.Refresh();
        if (show)
            OpenSettings();
        for (;;)
        {
            auto result =
                MsgWaitForMultipleObjectsEx(1, &activate, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (result == WAIT_FAILED)
                return 1;
            if (result == WAIT_OBJECT_0)
                OpenSettings();
            MSG message{};
            while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
            {
                if (message.message == WM_QUIT)
                    return 0;
                if (translation_.Filter(message))
                    continue;
                if (overlay_.Filter(message) || editor_.Filter(message) || pins_.Filter(message) ||
                    scroll_.Filter(message) || recording_.Filter(message))
                    continue;
                if (settings_.Filter(message))
                    continue;
                TranslateMessage(&message);
                DispatchMessage(&message);
            }
        }
    }

  private:
    void OpenSettings()
    {
        if (!startupAvailable_)
            startupAvailable_ = login_.Refresh();
        auto startup = startupAvailable_ ? login_.Status() : std::nullopt;
        settings_.Open(active_, issues_, startup.value_or(false), startup.has_value());
    }
    shortcuts::Issues Commit(const settings::Preferences& prefs, std::optional<bool> login)
    {
        settings::Language language(prefs.language);
        login_.Save(login, [&] { settings::Save(paths_, prefs); });
        active_ = prefs;
        history_.Enable(active_.history);
        text_ = std::move(language);
        controls::SetDialogRtl(text_.Rtl());
        RegisterKeys();
        return issues_;
    }
    void ClearKeys()
    {
        for (int id = 1; id <= 4; ++id)
            UnregisterHotKey(host_, id);
    }
    void RegisterKeys()
    {
        ClearKeys();
        issues_ = shortcuts::Apply(active_.bindings, [this](shortcuts::Action action, shortcuts::Key key) {
            return RegisterHotKey(host_, static_cast<int>(action) + 1, key.modifiers | MOD_NOREPEAT,
                                  key.code) != FALSE;
        });
    }
    void CancelSelection()
    {
        KillTimer(host_, 2);
        selection_.Cancel();
    }
    void Start(bool delayed)
    {
        CancelSelection();
        if (overlay_.Active() || editor_.Active() || scroll_.Active() || recording_.Active())
            return;
        if (remaining_)
        {
            KillTimer(host_, kTimer);
            remaining_ = 0;
            tray_.Update(remaining_);
            if (delayed)
                return;
        }
        if (delayed)
        {
            POINT pos{};
            GetCursorPos(&pos);
            MONITORINFO info{sizeof(MONITORINFO)};
            if (!GetMonitorInfo(MonitorFromPoint(pos, MONITOR_DEFAULTTOPRIMARY), &info) ||
                !SetTimer(host_, kTimer, 1000, nullptr))
                throw std::runtime_error("Timer");
            delayedBounds_ = info.rcMonitor;
            remaining_ = active_.delaySeconds;
            tray_.Update(remaining_);
            return;
        }
        int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        Capture({x, y, x + GetSystemMetrics(SM_CXVIRTUALSCREEN), y + GetSystemMetrics(SM_CYVIRTUALSCREEN)},
                false);
    }
    void Services(std::wstring source = {}, imaging::Image image = {})
    {
        CancelSelection();
        translation_.Preferences(active_.retained);
        translation_.Open(
            paths_.File().parent_path(), [this](const wchar_t* key) { return std::wstring(text_(key)); },
            source, std::move(image));
    }
    void Execute(shortcuts::Action action)
    {
        if (action == shortcuts::Action::Translate)
        {
            if (selection_.Begin() && !SetTimer(host_, 2, 25, nullptr))
                Services();
            return;
        }
        if (action == shortcuts::Action::Ocr)
        {
            CancelSelection();
            if (overlay_.Active() || scroll_.Active() || recording_.Active() || editor_.Active())
                return;
            int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
            if (remaining_)
                Start(true);
            overlay_.annotate = {};
            overlay_.copied = {};
            overlay_.browse = {};
            overlay_.scroll = {};
            overlay_.record = {};
            overlay_.text = [this](const wchar_t* key) { return std::wstring(text_(key)); };
            if (!overlay_.Start({x, y, x + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                                 y + GetSystemMetrics(SM_CYVIRTUALSCREEN)},
                                false, text_(L"请选择文字识别区域"), text_(L"截图失败"),
                                [this](imaging::Bitmap image, std::vector<RECT>) {
                                    Services({}, imaging::Image(std::move(image)));
                                }))
                MessageBox(host_, text_(L"截图失败"), L"VOFELO", MB_ICONWARNING);
            return;
        }
        Start(action == shortcuts::Action::Delay);
    }
    void Edit(std::shared_ptr<annotation::Document> document, RECT anchor = {})
    {
        auto translate = [this](const wchar_t* key) { return std::wstring(text_(key)); };
        if (!editor_.Open(std::move(document),
                          {translate,
                           [this, translate](imaging::Image result) {
                               if (!pins_.Open(result, translate,
                                               [this](imaging::Image pinned) { Services({}, pinned); }))
                                   MessageBox(host_, text_(L"贴图操作失败"), L"VOFELO", MB_ICONWARNING);
                           },
                           [this](int step) { return history_.Browse(step); },
                           [this](imaging::Image result) { Services({}, result); }},
                          anchor))
            MessageBox(host_, text_(L"操作失败"), L"VOFELO", MB_ICONWARNING);
    }
    void Captured(imaging::Bitmap bitmap, std::vector<RECT> windows = {})
    {
        imaging::Image image(std::move(bitmap));
        Edit(history_.Push(std::move(image), std::move(windows)));
    }
    void Capture(RECT bounds, bool delayed)
    {
        overlay_.text = [this](const wchar_t* key) { return std::wstring(text_(key)); };
        overlay_.copied = {};
        overlay_.browse = {};
        if (active_.history)
        {
            overlay_.copied = [this](imaging::Bitmap image, std::vector<RECT> windows) {
                history_.Push(imaging::Image(std::move(image)), std::move(windows));
            };
            overlay_.browse = [this] {
                if (auto document = history_.Browse(0))
                {
                    overlay_.Cancel();
                    Edit(std::move(document));
                }
            };
        }
        overlay_.annotate = [this](imaging::Bitmap image, std::vector<RECT> windows, RECT anchor) {
            Edit(history_.Push(imaging::Image(std::move(image)), std::move(windows)), anchor);
        };
        overlay_.record = [this](RECT area) {
            if (!recording_.Open(area, overlay_.text))
                MessageBox(host_, text_(L"录制失败"), L"VOFELO", MB_ICONWARNING);
        };
        overlay_.scroll = [this](RECT area) {
            if (!scroll_.Start(area, overlay_.text,
                               [this](imaging::Bitmap image) { Captured(std::move(image)); }))
                MessageBox(host_, text_(L"截图失败"), L"VOFELO", MB_ICONWARNING);
        };
        if (!overlay_.Start(bounds, delayed, text_(kHint), text_(L"截图失败"),
                            [this](capture::Bitmap bitmap, std::vector<RECT> windows) {
                                Captured(std::move(bitmap), std::move(windows));
                            }))
        {
            auto error = std::wstring(text_(L"截图失败")) + L" (" + overlay_.FailureStage() + L": " +
                         std::to_wstring(overlay_.Failure()) + L")";
            MessageBox(host_, error.c_str(), L"VOFELO", MB_ICONERROR);
        }
    }
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_NCCREATE)
            SetWindowLongPtr(hwnd, GWLP_USERDATA,
                             reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams));
        auto self = reinterpret_cast<App*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
        if (!self || !self->host_)
            return DefWindowProc(hwnd, msg, w, l);
        try
        {
            return self->Message(msg, w, l);
        }
        catch (...)
        {
            MessageBox(hwnd, self->text_(L"操作失败"), L"VOFELO", MB_ICONERROR);
            return 0;
        }
    }
    LRESULT Message(UINT msg, WPARAM w, LPARAM l)
    {
        if (taskbar_ && msg == taskbar_)
        {
            tray_.Restore();
            return 0;
        }
        switch (msg)
        {
        case kTray:
            if (l == WM_LBUTTONDBLCLK)
                OpenSettings();
            if (l == WM_RBUTTONUP)
                tray_.Menu(text_, remaining_ != 0);
            return 0;
        case WM_HOTKEY:
            if (w >= 1 && w <= 4 && issues_[w - 1] == shortcuts::Issue::None)
                shortcuts::Dispatch(
                    static_cast<shortcuts::Action>(w - 1), active_.bindings,
                    [this](const auto& key) { return settings_.Record(key); },
                    [this](auto action) { Execute(action); });
            return 0;
        case WM_COMMAND:
            switch (LOWORD(w))
            {
            case kSettings:
                OpenSettings();
                break;
            case kCapture:
                Start(false);
                break;
            case kDelay:
                Start(true);
                break;
            case kTranslate:
                Services();
                break;
            case kRecognize:
                Execute(shortcuts::Action::Ocr);
                break;
            case kQuit:
                if (!recording_.DeferExit())
                    PostQuitMessage(0);
                break;
            }
            return 0;
        case WM_DISPLAYCHANGE:
            if (remaining_)
                Start(true);
            return 0;
        case WM_TIMER:
            if (w == TrayIcon::retryTimer)
            {
                if (!tray_.Retry())
                    OpenSettings();
                return 0;
            }
            if (w == 2)
            {
                std::wstring source;
                auto result = selection_.Poll(source);
                if (result != translation::Selection::Result::Waiting)
                    KillTimer(host_, 2);
                if (result == translation::Selection::Result::Open)
                    Services(std::move(source));
                return 0;
            }
            if (w == kTimer && remaining_ > 0)
            {
                --remaining_;
                tray_.Update(remaining_);
                if (!remaining_)
                {
                    KillTimer(host_, kTimer);
                    Capture(delayedBounds_, true);
                }
            }
            return 0;
        case WM_CLOSE:
            if (!recording_.DeferExit())
                PostQuitMessage(0);
            return 0;
        }
        return DefWindowProc(host_, msg, w, l);
    }
    bool isolated_;
    settings::Paths paths_;
    Login login_;
    bool startupAvailable_ = false;
    settings::Preferences active_;
    settings::Language text_;
    shortcuts::Issues issues_{};
    settings::Window settings_;
    capture::Overlay overlay_;
    translation::Selection selection_;
    translation::Window translation_;
    recording::Session recording_;
    long_capture::Session scroll_;
    history::Recent history_;
    editor::Editor editor_;
    pin::Windows pins_;
    HWND host_ = nullptr;
    TrayIcon tray_;
    UINT taskbar_ = RegisterWindowMessage(L"TaskbarCreated");
    int remaining_ = 0;
    RECT delayedBounds_{};
};
} // namespace
int Run(bool showSettings, bool isolated)
{
    const std::wstring name = isolated ? L"Local\\VOFELO.Native.Test" : L"Local\\VOFELO.Native";
    Handle event{CreateEvent(nullptr, FALSE, FALSE, (name + L".Activate").c_str())};
    if (!event.value)
        throw std::runtime_error("Activation");
    Handle instance{CreateMutex(nullptr, FALSE, (name + L".Instance").c_str())};
    if (!instance.value)
        throw std::runtime_error("Instance");
    if (GetLastError() == ERROR_ALREADY_EXISTS)
        return SetEvent(event.value) ? 0 : 1;
    App app(isolated);
    return app.Loop(event.value, showSettings);
}
} // namespace vofelo::desktop
