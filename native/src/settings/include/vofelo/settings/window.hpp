#pragma once
#include <vofelo/settings/preferences.hpp>
#include <vofelo/settings/language.hpp>
#include <commctrl.h>
#include <functional>
namespace vofelo::settings
{
struct Commands
{
    std::function<shortcuts::Issues(const Preferences&, bool)> save;
    std::function<void(const std::wstring&)> theme;
};
class Window
{
  public:
    explicit Window(Commands commands);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    void Open(const Preferences& current, const shortcuts::Issues& issues, bool startup, bool allowStartup);
    bool Filter(MSG& message);
    bool Record(const std::wstring& shortcut);
    HWND Handle() const
    {
        return window_;
    }

  private:
    static INT_PTR CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    INT_PTR Message(UINT, WPARAM, LPARAM);
    void Initialize();
    void ApplyTheme();
    void RefreshLayout();
    bool DrawButton(const NMCUSTOMDRAW& draw);
    void Page(bool general);
    void SaveDraft();
    void ShowIssues();
    int RecordingField() const;
    Commands commands_;
    Preferences draft_;
    shortcuts::Issues issues_{};
    Language text_{L"zh-CN"};
    HWND window_ = nullptr, tip_ = nullptr;
    std::array<std::wstring, shortcuts::kCount> warnings_;
    bool startup_ = false, allowStartup_ = false, general_ = false, highContrast_ = false, dark_ = false;
    HFONT heading_ = nullptr;
    COLORREF background_ = 0, ink_ = 0, field_ = 0;
    HBRUSH canvas_ = nullptr, control_ = nullptr;
};
} // namespace vofelo::settings
