#include "login.hpp"
#include <windows.h>
#include <stdexcept>
#include <system_error>
namespace vofelo::desktop
{
namespace
{
constexpr auto kRun = LR"(Software\Microsoft\Windows\CurrentVersion\Run)";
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
std::wstring LoginPath()
{
    wchar_t buffer[32768]{};
    DWORD size = sizeof(buffer);
    auto result = RegGetValue(HKEY_CURRENT_USER, kRun, kName, RRF_RT_REG_SZ, nullptr, buffer, &size);
    if (result == ERROR_FILE_NOT_FOUND)
        return {};
    if (result != ERROR_SUCCESS)
        throw std::system_error(result, std::system_category());
    return buffer;
}
void SetLoginPath(const std::wstring& command)
{
    auto result = command.empty()
                      ? RegDeleteKeyValue(HKEY_CURRENT_USER, kRun, kName)
                      : RegSetKeyValue(HKEY_CURRENT_USER, kRun, kName, REG_SZ, command.c_str(),
                                       static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    if (result != ERROR_SUCCESS && !(command.empty() && result == ERROR_FILE_NOT_FOUND))
        throw std::system_error(result, std::system_category());
}
} // namespace vofelo::desktop
