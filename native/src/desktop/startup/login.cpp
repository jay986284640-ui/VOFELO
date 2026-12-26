#include "login.hpp"
#include <windows.h>
#include <stdexcept>
#include <system_error>
#include <utility>
namespace vofelo::desktop
{
namespace
{
constexpr auto kName = L"VOFELO Native";
} // namespace
std::wstring Executable()
{
    std::wstring buffer(32768, L'\0');
    DWORD size = GetModuleFileName(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!size || size == buffer.size())
        throw std::runtime_error("Executable path");
    buffer.resize(size);
    return buffer;
}
Login::Login(std::wstring executable, std::wstring subkey) : subkey_(std::move(subkey))
{
    if (!executable.empty())
        command_ = L"\"" + executable + L"\"";
}
std::wstring Login::Read() const
{
    wchar_t buffer[32768]{};
    DWORD size = sizeof(buffer);
    auto result =
        RegGetValue(HKEY_CURRENT_USER, subkey_.c_str(), kName, RRF_RT_REG_SZ, nullptr, buffer, &size);
    if (result == ERROR_FILE_NOT_FOUND)
        return {};
    if (result != ERROR_SUCCESS)
        throw std::system_error(result, std::system_category());
    return buffer;
}
void Login::Write(const std::wstring& command) const
{
    auto result = command.empty()
                      ? RegDeleteKeyValue(HKEY_CURRENT_USER, subkey_.c_str(), kName)
                      : RegSetKeyValue(HKEY_CURRENT_USER, subkey_.c_str(), kName, REG_SZ, command.c_str(),
                                       static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    if (result != ERROR_SUCCESS && !(command.empty() && result == ERROR_FILE_NOT_FOUND))
        throw std::system_error(result, std::system_category());
}
std::optional<bool> Login::Status() const noexcept
{
    if (command_.empty())
        return std::nullopt;
    try
    {
        return !Read().empty();
    }
    catch (...)
    {
        return std::nullopt;
    }
}
bool Login::Refresh() const noexcept
{
    if (command_.empty())
        return true;
    try
    {
        auto current = Read();
        if (!current.empty() && current != command_)
            Write(command_);
        return true;
    }
    catch (...)
    {
        return false;
    }
}
void Login::Save(std::optional<bool> enabled, const std::function<void()>& persist) const
{
    if (!enabled || command_.empty())
        return persist();
    auto previous = Read();
    if (*enabled == !previous.empty())
        return persist();
    Write(*enabled ? command_ : std::wstring{});
    try
    {
        persist();
    }
    catch (...)
    {
        Write(previous);
        throw;
    }
}
} // namespace vofelo::desktop
