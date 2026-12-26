#pragma once
#include <vofelo/settings/preferences.hpp>
#include <vofelo/settings/language.hpp>
#include <commctrl.h>
#include <functional>
#include <optional>
namespace vofelo::settings
{
struct Commands
{
    std::function<shortcuts::Issues(const Preferences&, std::optional<bool>)> save;
    std::function<void(const std::wstring&)> theme;
    std::function<void(HWND)> manage;
    std::function<void(HWND, std::wstring&)> proxy;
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
    void Page(int id);
    void Layout();
    static LRESULT CALLBACK Combo(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void PaintBackground(HDC dc);
    void UpdateTips();
    void ShowProxyMode();
    SIZE Frame(int width, int height) const;
    void SaveDraft();
    void ShowIssues();
    int RecordingField() const;
    Commands commands_;
    Preferences draft_;
    shortcuts::Issues issues_{};
    Language text_{L"zh-CN"};
    HWND window_ = nullptr, tip_ = nullptr;
    std::array<std::wstring, shortcuts::kCount> warnings_;
    bool startup_ = false, allowStartup_ = false, highContrast_ = false, dark_ = false;
    int page_ = 0;
    HFONT heading_ = nullptr, body_ = nullptr, bold_ = nullptr, symbols_ = nullptr, section_ = nullptr;
    RECT cards_[3]{};
    COLORREF card_ = 0, border_ = 0, muted_ = 0;
    HBRUSH surface_ = nullptr;
    COLORREF background_ = 0, ink_ = 0, field_ = 0;
    HBRUSH canvas_ = nullptr, control_ = nullptr;
};
} // namespace vofelo::settings
