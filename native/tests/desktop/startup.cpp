#include "startup/login.hpp"
#include "tray/icon.hpp"
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace
{
using namespace vofelo::desktop;
void Check(bool value, const char* what)
{
    if (!value)
        throw std::runtime_error(what);
}
struct TemporaryKey
{
    std::wstring path = L"Software\\VOFELO-Startup-Test-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                        std::to_wstring(GetTickCount64());
    HKEY key = nullptr;
    TemporaryKey()
    {
        DWORD disposition = 0;
        Check(RegCreateKeyEx(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, REG_OPTION_VOLATILE,
                             KEY_READ | KEY_WRITE, nullptr, &key, &disposition) == ERROR_SUCCESS,
              "test key");
        if (disposition != REG_CREATED_NEW_KEY)
        {
            RegCloseKey(key);
            throw std::runtime_error("unexpected existing test key");
        }
    }
    ~TemporaryKey()
    {
        RegCloseKey(key);
        RegDeleteKey(HKEY_CURRENT_USER, path.c_str());
    }
    std::wstring Value(const wchar_t* name = L"VOFELO Native") const
    {
        wchar_t value[512]{};
        DWORD size = sizeof(value);
        Check(RegGetValue(key, nullptr, name, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS,
              "get test value");
        return value;
    }
};
void Startup()
{
    TemporaryKey temp;
    constexpr wchar_t old[] = L"old";
    Check(RegSetKeyValue(temp.key, nullptr, L"VOFELO", REG_SZ, old, sizeof(old)) == ERROR_SUCCESS, "legacy");
    Login first(LR"(C:\Test folder\VOFELO.exe)", temp.path);
    Check(first.Refresh() && first.Status() == false, "disabled remains disabled");
    int writes = 0;
    auto save = [&] { ++writes; };
    auto failed = [] { throw 123; };
    try
    {
        first.Save(true, failed);
    }
    catch (int)
    {
    }
    Check(first.Status() == false, "failed enable rollback");
    first.Save(true, save);
    Check(first.Status() == true && temp.Value() == LR"("C:\Test folder\VOFELO.exe")", "quoted path");
    Login moved(LR"(D:\新 位置\VOFELO.exe)", temp.path);
    Check(moved.Refresh() && temp.Value() == LR"("D:\新 位置\VOFELO.exe")", "move repair");
    try
    {
        moved.Save(false, failed);
    }
    catch (int)
    {
    }
    Check(temp.Value() == LR"("D:\新 位置\VOFELO.exe")", "failed disable rollback");
    Login isolated(L"", temp.path);
    isolated.Save(false, save);
    Check(isolated.Refresh() && !isolated.Status().has_value() && moved.Status() == true, "isolated mode");
    moved.Save(false, save);
    Check(moved.Status() == false && moved.Refresh() && first.Status() == false && writes == 3, "disable");
    DWORD malformed = 13;
    Check(RegSetKeyValue(temp.key, nullptr, L"VOFELO Native", REG_DWORD, &malformed, sizeof(malformed)) ==
              ERROR_SUCCESS,
          "bad type");
    Check(!moved.Refresh() && !moved.Status(), "bad value disabled");
    moved.Save(std::nullopt, save);
    DWORD actual = 0, bytes = sizeof(actual);
    Check(writes == 4 &&
              RegGetValue(temp.key, nullptr, L"VOFELO Native", RRF_RT_REG_DWORD, nullptr, &actual, &bytes) ==
                  ERROR_SUCCESS &&
              actual == malformed && temp.Value(L"VOFELO") == old,
          "unrelated save preserved registry");
}
bool ready = false, present = false;
int addCount = 0, removeCount = 0;
std::wstring tip;
BOOL WINAPI Shell(DWORD op, NOTIFYICONDATAW* data)
{
    if (op == NIM_DELETE)
    {
        ++removeCount;
        present = false;
        return TRUE;
    }
    if (op == NIM_ADD)
        ++addCount;
    if (!ready || (op == NIM_MODIFY && !present) || (op == NIM_ADD && present))
        return FALSE;
    present = true;
    tip = data->szTip;
    return TRUE;
}
void RealTray()
{
    HWND host = CreateWindow(L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandle(nullptr),
                             nullptr);
    Check(host != nullptr, "tray fixture");
    NOTIFYICONDATAW identity{};
    identity.cbSize = sizeof(identity);
    identity.hWnd = host;
    identity.uID = 1;
    TrayIcon icon;
    icon.Open(host, LoadIcon(nullptr, IDI_APPLICATION));
    Check(Shell_NotifyIconW(NIM_DELETE, &identity) != FALSE, "remove test icon");
    icon.Restore();
    icon.Restore();
    Check(Shell_NotifyIconW(NIM_DELETE, &identity) != FALSE, "taskbar icon restored");
    icon.Update(3);
    Check(Shell_NotifyIconW(NIM_MODIFY, &identity) != FALSE, "countdown icon recreated");
    icon.Close();
    Check(!Shell_NotifyIconW(NIM_MODIFY, &identity), "tray icon still registered");
    DestroyWindow(host);
    std::puts("PASS real notification area registration, loss, recovery and exit");
}
void Tray()
{
    HWND host =
        CreateWindow(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandle(nullptr), nullptr);
    Check(host != nullptr, "message window");
    {
        TrayIcon icon(Shell);
        icon.Open(host, nullptr);
        Check(!present && icon.Retry(), "Explorer not ready");
        icon.Update(3);
        ready = true;
        Check(icon.Retry() && present && tip.ends_with(L"3 s"), "restore countdown");
        icon.Restore();
        Check(icon.Retry() && addCount == 4 && tip.ends_with(L"3 s"), "duplicate taskbar message");
        present = false;
        icon.Update(0);
        Check(present && tip == L"VOFELO Native", "missing icon on modify");
        ready = present = false;
        icon.Restore();
        for (int i = 0; i < 9; ++i)
            Check(icon.Retry(), "retry limit early");
        Check(!icon.Retry(), "fallback");
        auto attempts = addCount;
        Check(icon.Retry() && addCount == attempts, "no stale retry");
        ready = true;
        icon.Restore();
        Check(present, "late taskbar recovery");
        icon.Close();
        Check(!present && removeCount == 1, "remove icon");
    }
    Check(removeCount == 1, "no double delete");
    DestroyWindow(host);
}
} // namespace
int main(int argc, char** argv)
{
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--shell")
        {
            RealTray();
            return 0;
        }
        Startup();
        Tray();
        std::puts("PASS volatile login key, relocation, rollback, tray recovery and countdown");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
