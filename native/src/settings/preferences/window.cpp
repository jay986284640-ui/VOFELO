#include <vofelo/controls/appearance.hpp>
#include <vofelo/settings/window.hpp>
#include "dialog_ids.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <winrt/Windows.Data.Json.h>
#include <uxtheme.h>
#include <algorithm>
#include <utility>
namespace vofelo::settings
{
namespace
{
constexpr const wchar_t* kLanguages[] = {L"简体中文", L"繁體中文", L"English", L"日本語", L"한국어",
                                         L"Français", L"Español",  L"العربية", L"Русский"};
constexpr const wchar_t* kModes[] = {L"System", L"Light", L"Dark"};
constexpr int kSeconds[] = {3, 5, 10};
constexpr const wchar_t* kLabels[] = {L"截图快捷键", L"选中文字翻译", L"截图 OCR 快捷键", L"延时截图"};
std::wstring Substitute(std::wstring text, const std::wstring& value)
{
    auto token = text.find(L"{0}");
    if (token != text.npos)
        text.replace(token, 3, value);
    return text;
}
} // namespace
Window::Window(Commands commands) : commands_(std::move(commands)) {}
Window::~Window()
{
    if (window_)
        DestroyWindow(window_);
    for (auto font : {heading_, section_, symbols_, bold_, body_})
        if (font)
            DeleteObject(font);
    if (surface_)
        DeleteObject(surface_);
    if (canvas_)
        DeleteObject(canvas_);
    if (control_)
        DeleteObject(control_);
}
void Window::Open(const Preferences& current, const shortcuts::Issues& issues, bool startup,
                  bool allowStartup)
{
    if (!window_)
    {
        draft_ = current;
        text_ = Language(current.language);
        issues_ = issues;
        startup_ = startup;
        allowStartup_ = allowStartup;
        if (!CreateDialogParamW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(IDD_SETTINGS), nullptr, Proc,
                                reinterpret_cast<LPARAM>(this)))
            throw std::runtime_error("Dialog unavailable");
    }
    ShowWindow(window_, SW_RESTORE);
    UpdateTips();
    SetForegroundWindow(window_);
}
void Window::UpdateTips()
{
    if (!tip_)
        return;
    bool enabled = page_ == IDC_KEYS && IsWindowVisible(window_) && !IsIconic(window_);
    if (!enabled)
        SendMessage(tip_, TTM_POP, 0, 0);
    SendMessage(tip_, TTM_ACTIVATE, enabled, 0);
}
void Window::ShowProxyMode()
{
    auto doc = winrt::Windows::Data::Json::JsonObject::Parse(draft_.retained);
    auto mode = doc.GetNamedString(L"ProxyMode", L"System");
    auto key = mode == L"System"   ? L"系统代理"
               : mode == L"Direct" ? L"不使用代理"
               : mode == L"Custom" ? L"手动代理（HTTP）"
                                   : L"服务配置无效";
    SetDlgItemText(window_, IDC_PROXY_MODE, text_(key));
}
void Window::Page(int id)
{
    page_ = id;
    UpdateTips();
    for (int item = IDC_FLAG; item <= IDC_CREDITS; ++item)
    {
        auto child = GetDlgItem(window_, item);
        if (!child)
            continue;
        int page = item >= IDC_PRODUCT ? IDC_ABOUT : item >= IDC_PROXY_GROUP ? IDC_GENERAL : IDC_KEYS;
        bool show = page == id && item != IDC_DELAY_LABEL && !(item >= IDC_ERROR && item < IDC_ERROR + 4);
        ShowWindow(child, show ? SW_SHOWNA : SW_HIDE);
    }
    SetDlgItemText(window_, IDC_HEADING,
                   text_(id == IDC_ABOUT     ? L"关于应用"
                         : id == IDC_GENERAL ? L"常规设置"
                                             : L"快捷键"));
    if (id == IDC_KEYS)
        ShowIssues();
    Layout();
}
void Window::ShowIssues()
{
    SendMessage(tip_, TTM_POP, 0, 0);
    for (int i = 0; i < 4; i++)
    {
        HWND button = GetDlgItem(window_, IDC_ERROR + i);
        auto issue = issues_[i];
        bool warning = issue == shortcuts::Issue::Invalid || issue == shortcuts::Issue::Conflict;
        ShowWindow(button,
                   warning && IsDlgButtonChecked(window_, IDC_FLAG + i) == BST_CHECKED ? SW_SHOWNA : SW_HIDE);
        TOOLINFO tool{sizeof(TOOLINFO)};
        tool.hwnd = window_;
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.uId = reinterpret_cast<UINT_PTR>(button);
        SendMessage(tip_, TTM_DELTOOL, 0, reinterpret_cast<LPARAM>(&tool));
        if (!warning)
            continue;
        warnings_[i] =
            issue == shortcuts::Issue::Conflict
                ? Substitute(text_(L"快捷键 {0} 注册失败，请修改设置以避免冲突。"), draft_.bindings[i].name)
                : text_(L"无效快捷键按键。");
        tool.lpszText = warnings_[i].data();
        SendMessage(tip_, TTM_ADDTOOL, 0, reinterpret_cast<LPARAM>(&tool));
    }
}
void Window::ApplyTheme()
{
    auto theme = controls::ResolveTheme(draft_.theme);
    bool high = highContrast_ = theme.highContrast;
    BOOL dark = dark_ = theme.dark;
    DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark));
    background_ = theme.background;
    field_ = theme.field;
    ink_ = theme.ink;
    card_ = high ? background_ : dark ? RGB(39, 39, 42) : RGB(255, 255, 255);
    border_ = high ? ink_ : dark ? RGB(70, 70, 75) : RGB(223, 225, 230);
    muted_ = high ? ink_ : dark ? RGB(177, 177, 186) : RGB(96, 96, 104);
    if (surface_)
        DeleteObject(surface_);
    surface_ = CreateSolidBrush(card_);
    if (canvas_)
        DeleteObject(canvas_);
    if (control_)
        DeleteObject(control_);
    canvas_ = CreateSolidBrush(background_);
    control_ = CreateSolidBrush(field_);
    for (HWND child = GetWindow(window_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        SetWindowTheme(child, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
    }
    RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
void Window::Initialize()
{
    if (text_.Rtl())
        SetWindowLongPtr(window_, GWL_EXSTYLE, GetWindowLongPtr(window_, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
    SetWindowText(window_, text_(L"VOFELO 设置中心"));
    SendMessage(window_, WM_SETICON, ICON_BIG,
                reinterpret_cast<LPARAM>(LoadIcon(GetModuleHandle(nullptr), MAKEINTRESOURCE(101))));
    auto label = [&](int id, const wchar_t* key) { SetDlgItemText(window_, id, text_(key)); };
    label(IDC_KEYS, L"快捷键");
    label(IDC_ABOUT, L"关于应用");
    label(IDC_APPEARANCE, L"外观");
    label(IDC_START_GROUP, L"开机启动");
    label(IDC_RELEASE, L"原生预览版 · Windows x64");
    label(IDC_CREDITS, L"第三方许可及来源见程序目录下的 NOTICE.txt。");
    label(IDC_SERVICES, L"外接服务");
    label(IDC_GENERAL, L"常规设置");
    label(IDC_RESET, L"恢复默认");
    label(IDC_DISABLE, L"全部禁用");
    label(IDC_DELAY_LABEL, L"截图延迟时间");
    label(IDOK, L"保存全部配置");
    label(IDC_NOTE, L"勾选启用快捷键 · 留空禁用 · 取消勾选保留键位 · 保存后生效 · 悬停查看异常");
    label(IDC_THEME_LABEL, L"主题模式");
    label(IDC_THEME_NOTE, L"切换后立即生效并自动保存");
    label(IDC_PROXY_GROUP, L"网络代理");
    label(IDC_PROXY, L"配置");
    ShowProxyMode();
    label(IDC_HISTORY, L"截图历史（本次运行）");
    CheckDlgButton(window_, IDC_HISTORY, draft_.history ? BST_CHECKED : BST_UNCHECKED);
    label(IDC_STARTUP, allowStartup_ ? L"登录 Windows 时自动启动（驻留托盘）" : L"登录启动设置不可用");
    label(IDC_LANGUAGE_LABEL, L"软件语言");
    tip_ = CreateWindowEx(WS_EX_TOPMOST, TOOLTIPS_CLASS, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0,
                          0, 0, 0, window_, nullptr, GetModuleHandle(nullptr), nullptr);
    SendMessage(tip_, TTM_SETMAXTIPWIDTH, 0, 350);
    for (int i = 0; i < 4; i++)
    {
        label(IDC_FLAG + i, kLabels[i]);
        const auto& binding = draft_.bindings[i];
        CheckDlgButton(window_, IDC_FLAG + i, binding.enabled ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemText(window_, IDC_KEY + i, binding.name.c_str());
        EnableWindow(GetDlgItem(window_, IDC_KEY + i), binding.enabled);
    }
    auto add = [&](int id, const wchar_t* value, bool selected) {
        LRESULT idx = SendDlgItemMessage(window_, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value));
        if (selected)
            SendDlgItemMessage(window_, id, CB_SETCURSEL, idx, 0);
    };
    for (int seconds : kSeconds)
        add(IDC_DELAY, Substitute(text_(L"{0} 秒"), std::to_wstring(seconds)).c_str(),
            draft_.delaySeconds == seconds);
    for (size_t i = 0; i < std::size(kLanguages); ++i)
        add(IDC_LANGUAGE, kLanguages[i], text_.Index() == i);
    add(IDC_THEME, text_(L"跟随系统"), draft_.theme == L"System");
    add(IDC_THEME, text_(L"浅色"), draft_.theme == L"Light");
    add(IDC_THEME, text_(L"深色"), draft_.theme == L"Dark");
    CheckDlgButton(window_, IDC_STARTUP, startup_ ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(window_, IDC_STARTUP), allowStartup_);
    ApplyTheme();
    for (int id : {IDC_THEME, IDC_LANGUAGE, IDC_DELAY})
        SetWindowSubclass(GetDlgItem(window_, id), Combo, 1, reinterpret_cast<DWORD_PTR>(this));
    Page(IDC_KEYS);
    RefreshLayout();
    auto size = Frame(864, 580);
    MONITORINFO info{sizeof(info)};
    GetMonitorInfo(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &info);
    auto r = info.rcWork;
    int w = std::min(r.right - r.left, size.cx), h = std::min(r.bottom - r.top, size.cy);
    SetWindowPos(window_, nullptr, r.left + (r.right - r.left - w) / 2, r.top + (r.bottom - r.top - h) / 2, w,
                 h, SWP_NOZORDER | SWP_NOACTIVATE);
    Layout();
}
int Window::RecordingField() const
{
    if (!window_ || GetForegroundWindow() != window_)
        return 0;
    HWND focus = GetFocus();
    if (!focus || GetParent(focus) != window_ || !IsWindowVisible(focus) || !IsWindowEnabled(focus))
        return 0;
    int id = GetDlgCtrlID(focus);
    return id >= IDC_KEY && id < IDC_KEY + 4 ? id : 0;
}
bool Window::Record(const std::wstring& shortcut)
{
    int field = RecordingField();
    if (!field)
        return false;
    SetDlgItemText(window_, field, shortcut.c_str());
    issues_[field - IDC_KEY] = shortcuts::Issue::None;
    ShowIssues();
    SetDlgItemText(window_, IDC_STATUS, L"");
    return true;
}
bool Window::Filter(MSG& message)
{
    if (!window_)
        return false;
    if ((message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) && RecordingField())
    {
        auto code = static_cast<UINT>(message.wParam);
        if (code == VK_DELETE || code == VK_BACK)
            return Record(L"");
        if (code != VK_TAB && code != VK_ESCAPE)
        {
            if (shortcuts::IsModifier(code))
                return true;
            auto key = shortcuts::Format(shortcuts::FromKeyboard(code));
            if (!key.empty())
                return Record(key);
            return true;
        }
    }
    return IsDialogMessage(window_, &message) != FALSE;
}
void Window::SaveDraft()
{
    for (int i = 0; i < 4; i++)
    {
        wchar_t value[256]{};
        GetDlgItemText(window_, IDC_KEY + i, value, static_cast<int>(std::size(value)));
        draft_.bindings[i] = {value, IsDlgButtonChecked(window_, IDC_FLAG + i) == BST_CHECKED};
    }
    auto delay = SendDlgItemMessage(window_, IDC_DELAY, CB_GETCURSEL, 0, 0);
    auto language = SendDlgItemMessage(window_, IDC_LANGUAGE, CB_GETCURSEL, 0, 0);
    if (delay < 0 || delay >= 3 || language < 0 || language >= 9)
        throw std::runtime_error("Selection missing");
    draft_.delaySeconds = kSeconds[delay];
    draft_.language = text_.Code(language);
    draft_.history = IsDlgButtonChecked(window_, IDC_HISTORY) == BST_CHECKED;
    startup_ = IsDlgButtonChecked(window_, IDC_STARTUP) == BST_CHECKED;
    issues_ = commands_.save(draft_, allowStartup_ ? std::optional{startup_} : std::nullopt);
    if (language != static_cast<LRESULT>(text_.Index()))
    {
        DestroyWindow(window_);
        Open(draft_, issues_, startup_, allowStartup_);
    }
    else if (IsWindowVisible(GetDlgItem(window_, IDC_KEY)))
        ShowIssues();
    bool failed = std::any_of(issues_.begin(), issues_.end(), [](auto i) {
        return i == shortcuts::Issue::Conflict || i == shortcuts::Issue::Invalid;
    });
    SetDlgItemText(window_, IDC_STATUS, text_(failed ? L"设置已保存，部分快捷键异常" : L"设置已保存"));
}
INT_PTR CALLBACK Window::Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    Window* self = reinterpret_cast<Window*>(GetWindowLongPtr(hwnd, DWLP_USER));
    if (msg == WM_INITDIALOG)
    {
        self = reinterpret_cast<Window*>(l);
        SetWindowLongPtr(hwnd, DWLP_USER, l);
        self->window_ = hwnd;
    }
    if (!self)
        return FALSE;
    try
    {
        return self->Message(msg, w, l);
    }
    catch (...)
    {
        MessageBox(hwnd, self->text_(L"保存失败"), L"VOFELO", MB_ICONERROR);
        return TRUE;
    }
}
INT_PTR Window::Message(UINT msg, WPARAM w, LPARAM l)
{
    switch (msg)
    {
    case WM_INITDIALOG:
        Initialize();
        return TRUE;
    case WM_SHOWWINDOW:
        if (tip_)
        {
            if (!w)
                SendMessage(tip_, TTM_POP, 0, 0);
            SendMessage(tip_, TTM_ACTIVATE, w && page_ == IDC_KEYS, 0);
        }
        return FALSE;
    case WM_SIZE:
        UpdateTips();
        if (w != SIZE_MINIMIZED)
            Layout();
        return FALSE;
    case WM_GETMINMAXINFO: {
        auto size = Frame(820, 480);
        MONITORINFO info{sizeof(info)};
        if (GetMonitorInfo(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &info))
        {
            size.cx = std::min(size.cx, info.rcWork.right - info.rcWork.left);
            size.cy = std::min(size.cy, info.rcWork.bottom - info.rcWork.top);
        }
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {size.cx, size.cy};
        return TRUE;
    }
    case WM_ERASEBKGND:
        if (!canvas_)
            return FALSE;
        PaintBackground(reinterpret_cast<HDC>(w));
        return TRUE;
    case WM_NCDESTROY:
        tip_ = nullptr;
        window_ = nullptr;
        return FALSE;
    case WM_CLOSE:
        DestroyWindow(window_);
        return TRUE;
    case WM_DPICHANGED:
        PostMessage(window_, WM_APP + 1, 0, 0);
        return FALSE;
    case WM_APP + 1:
        RefreshLayout();
        return TRUE;
    case WM_NOTIFY:
        if (reinterpret_cast<NMHDR*>(l)->code == NM_CUSTOMDRAW &&
            DrawButton(*reinterpret_cast<NMCUSTOMDRAW*>(l)))
        {
            SetWindowLongPtr(window_, DWLP_MSGRESULT, CDRF_SKIPDEFAULT);
            return TRUE;
        }
        return FALSE;
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
        ApplyTheme();
        return TRUE;
    case WM_CTLCOLORDLG:
        return reinterpret_cast<INT_PTR>(canvas_);
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        auto dc = reinterpret_cast<HDC>(w);
        int id = GetDlgCtrlID(reinterpret_cast<HWND>(l));
        bool edit = msg != WM_CTLCOLORSTATIC || (id >= IDC_KEY && id < IDC_KEY + 4);
        bool outer = id == IDC_HEADING || id == IDC_STATUS;
        bool muted = id == IDC_PROXY_MODE || id == IDC_THEME_NOTE || id == IDC_NOTE || id == IDC_CREDITS ||
                     !IsWindowEnabled(reinterpret_cast<HWND>(l));
        SetTextColor(dc, muted ? muted_ : ink_);
        SetBkColor(dc, edit ? field_ : outer ? background_ : card_);
        return reinterpret_cast<INT_PTR>(edit ? control_ : outer ? canvas_ : surface_);
    }
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id >= IDC_KEY && id < IDC_KEY + 4 && (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS))
        {
            InvalidateRect(window_, nullptr, TRUE);
            return TRUE;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(window_);
            return TRUE;
        }
        if (id == IDOK)
        {
            SaveDraft();
            return TRUE;
        }
        if (id == IDC_PROXY)
        {
            commands_.proxy(window_, draft_.retained);
            ShowProxyMode();
            return TRUE;
        }
        if (id == IDC_SERVICES)
        {
            commands_.manage(window_);
            return TRUE;
        }
        if (id == IDC_KEYS || id == IDC_GENERAL || id == IDC_ABOUT)
        {
            Page(id);
            return TRUE;
        }
        if (id >= IDC_FLAG && id < IDC_FLAG + 4)
        {
            bool enabled = IsDlgButtonChecked(window_, id) == BST_CHECKED;
            EnableWindow(GetDlgItem(window_, IDC_KEY + id - IDC_FLAG), enabled);
            if (!enabled)
            {
                issues_[id - IDC_FLAG] = shortcuts::Issue::None;
                SetDlgItemText(window_, IDC_STATUS, L"");
                ShowIssues();
            }
            return TRUE;
        }
        if (id >= IDC_ERROR && id < IDC_ERROR + 4)
        {
            SetDlgItemText(window_, IDC_STATUS, warnings_[id - IDC_ERROR].c_str());
            return TRUE;
        }
        if (id == IDC_RESET || id == IDC_DISABLE)
        {
            auto defaults = shortcuts::Defaults();
            for (int i = 0; i < 4; i++)
            {
                if (id == IDC_RESET)
                    SetDlgItemText(window_, IDC_KEY + i, defaults[i].name.c_str());
                else
                {
                    CheckDlgButton(window_, IDC_FLAG + i, BST_UNCHECKED);
                    EnableWindow(GetDlgItem(window_, IDC_KEY + i), FALSE);
                }
                issues_[i] = shortcuts::Issue::None;
            }
            ShowIssues();
            SetDlgItemText(window_, IDC_STATUS, L"");
            if (id == IDC_RESET)
                SendDlgItemMessage(window_, IDC_DELAY, CB_SETCURSEL, 0, 0);
            return TRUE;
        }
        if (id == IDC_THEME && HIWORD(w) == CBN_SELCHANGE)
        {
            auto index = SendDlgItemMessage(window_, IDC_THEME, CB_GETCURSEL, 0, 0);
            if (index >= 0 && index < 3)
            {
                try
                {
                    commands_.theme(kModes[index]);
                }
                catch (...)
                {
                    for (int i = 0; i < 3; i++)
                        if (draft_.theme == kModes[i])
                            SendDlgItemMessage(window_, IDC_THEME, CB_SETCURSEL, i, 0);
                    throw;
                }
                draft_.theme = kModes[index];
                ApplyTheme();
            }
            return TRUE;
        }
    }
    }
    return FALSE;
}
} // namespace vofelo::settings
