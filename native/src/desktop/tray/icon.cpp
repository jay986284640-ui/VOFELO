#include "icon.hpp"

namespace vofelo::desktop
{
void TrayIcon::Open(HWND host, HICON icon)
{
    data_.cbSize = sizeof(data_);
    data_.hWnd = host;
    data_.uID = 1;
    data_.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    data_.uCallbackMessage = kTray;
    data_.hIcon = icon;
    wcscpy_s(data_.szTip, L"VOFELO Native");
    Restore();
}
void TrayIcon::Close() noexcept
{
    if (!data_.hWnd)
        return;
    KillTimer(data_.hWnd, retryTimer);
    attemptsLeft_ = 0;
    notify_(NIM_DELETE, &data_);
    data_ = {};
}
bool TrayIcon::Register()
{
    // TaskbarCreated can arrive twice or before the notification area is ready.
    if (!notify_(NIM_ADD, &data_) && !notify_(NIM_MODIFY, &data_))
        return false;
    KillTimer(data_.hWnd, retryTimer);
    attemptsLeft_ = 0;
    return true;
}
void TrayIcon::Schedule()
{
    if (!SetTimer(data_.hWnd, retryTimer, 1000, nullptr))
    {
        PostMessage(data_.hWnd, WM_COMMAND, kSettings, 0);
        return;
    }
    attemptsLeft_ = 10;
}
void TrayIcon::Restore()
{
    if (!Register() && !attemptsLeft_)
        Schedule();
}
bool TrayIcon::Retry()
{
    if (!attemptsLeft_ || Register())
        return true;
    if (--attemptsLeft_ > 0)
        return true;
    KillTimer(data_.hWnd, retryTimer);
    return false;
}
void TrayIcon::Update(int remaining)
{
    if (remaining)
        swprintf_s(data_.szTip, L"VOFELO Native · %d s", remaining);
    else
        wcscpy_s(data_.szTip, L"VOFELO Native");
    if (!notify_(NIM_MODIFY, &data_) && !attemptsLeft_)
        Restore();
}
void TrayIcon::Menu(const settings::Language& text, bool delayed) const
{
    auto menu = CreatePopupMenu();
    if (!menu)
        return;
    AppendMenu(menu, MF_STRING, kSettings, text(L"配置"));
    AppendMenu(menu, MF_STRING, kCapture, text(L"区域截图"));
    AppendMenu(menu, MF_STRING, kDelay, text(delayed ? L"取消" : L"延时截图"));
    AppendMenu(menu, MF_STRING, kTranslate, text(L"翻译"));
    AppendMenu(menu, MF_STRING, kRecognize, text(L"截图 OCR"));
    AppendMenu(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenu(menu, MF_STRING, kQuit, text(L"退出"));
    SetMenuDefaultItem(menu, kSettings, FALSE);
    POINT pos{};
    GetCursorPos(&pos);
    SetForegroundWindow(data_.hWnd);
    auto selection =
        TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | (text.Rtl() ? TPM_LAYOUTRTL : 0), pos.x,
                         pos.y, data_.hWnd, nullptr);
    DestroyMenu(menu);
    PostMessage(data_.hWnd, WM_NULL, 0, 0);
    if (selection)
        PostMessage(data_.hWnd, WM_COMMAND, selection, 0);
}
} // namespace vofelo::desktop
