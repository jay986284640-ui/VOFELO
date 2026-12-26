#pragma once
#include <windows.h>
#include <shellapi.h>
#include <vofelo/settings/language.hpp>

namespace vofelo::desktop
{
constexpr UINT kTray = WM_APP + 10;
constexpr UINT kSettings = 1, kCapture = 2, kDelay = 3, kQuit = 4, kTranslate = 5, kRecognize = 6;
class TrayIcon
{
  public:
    using Notify = decltype(&Shell_NotifyIconW);
    explicit TrayIcon(Notify notify = Shell_NotifyIconW) : notify_(notify) {}
    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;
    ~TrayIcon()
    {
        Close();
    }
    void Open(HWND host, HICON icon);
    void Close() noexcept;
    void Update(int remaining);
    void Restore();
    void Menu(const settings::Language& text, bool delayed) const;
    bool Retry();
    static constexpr UINT_PTR retryTimer = 3;

  private:
    bool Register();
    void Schedule();
    Notify notify_;
    NOTIFYICONDATAW data_{};
    unsigned attemptsLeft_ = 0;
};
} // namespace vofelo::desktop
