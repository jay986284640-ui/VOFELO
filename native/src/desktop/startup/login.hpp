#pragma once
#include <functional>
#include <optional>
#include <string>

namespace vofelo::desktop
{
std::wstring Executable();

class Login
{
  public:
    explicit Login(std::wstring executable,
                   std::wstring subkey = LR"(Software\Microsoft\Windows\CurrentVersion\Run)");
    // A disabled or unreadable registry entry leaves the rest of settings available.
    std::optional<bool> Status() const noexcept;
    bool Refresh() const noexcept;
    void Save(std::optional<bool> enabled, const std::function<void()>& persist) const;

  private:
    std::wstring Read() const;
    void Write(const std::wstring& command) const;
    std::wstring command_, subkey_;
};
} // namespace vofelo::desktop
