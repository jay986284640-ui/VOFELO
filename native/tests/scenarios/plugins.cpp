#include <vofelo/extensions/manage.hpp>
#include <commctrl.h>
#include <source_location>
#include <fstream>
#include <cstdio>
using namespace vofelo::extensions;
namespace
{
fs::path profile;
int stage = 0;
bool pointer = false;
POINT savedPointer{};
bool restore = false;
void RestorePointer()
{
    if (restore)
        SetCursorPos(savedPointer.x, savedPointer.y);
    restore = false;
}
ULONGLONG started = 0;
HWND Dialog(int id)
{
    HWND hwnd = nullptr;
    while ((hwnd = FindWindowEx(nullptr, hwnd, L"#32770", nullptr)) != nullptr)
        if (GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId() && GetDlgItem(hwnd, id))
            return hwnd;
    return nullptr;
}
void Check(bool ok, std::source_location at = std::source_location::current())
{
    if (!ok)
    {
        std::fprintf(stderr, "assertion at line %u\n", at.line());
        throw std::runtime_error("plugin dialog");
    }
}
// Only for an explicitly requested interactive run. All input targets are inside the fixture list.
void PointerDrag(HWND dialog)
{
    HWND box = GetDlgItem(dialog, 401);
    Check(GetForegroundWindow() == dialog && IsWindowVisible(box) && IsWindowEnabled(box));
    for (int key : {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_MENU, VK_SHIFT, VK_CONTROL})
        Check(GetAsyncKeyState(key) >= 0);
    auto center = [&](int row) {
        RECT r{};
        Check(SendMessage(box, LB_GETITEMRECT, row, reinterpret_cast<LPARAM>(&r)) != LB_ERR);
        POINT p{r.left + 24, (r.top + r.bottom) / 2};
        Check(ClientToScreen(box, &p) && WindowFromPoint(p) == box);
        return p;
    };
    auto start = center(0), end = center(1);
    if (!restore)
    {
        Check(GetCursorPos(&savedPointer) != FALSE);
        restore = true;
    }
    Check(SetCursorPos(start.x, start.y) != FALSE);
    POINT actual{};
    Check(GetCursorPos(&actual) && actual.x == start.x && actual.y == start.y &&
          WindowFromPoint(actual) == box);
    INPUT events[5]{};
    for (auto& event : events)
        event.type = INPUT_MOUSE;
    events[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    for (int i = 1; i <= 3; ++i)
    {
        auto& move = events[i].mi;
        move.dwFlags =
            MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE | MOUSEEVENTF_MOVE_NOCOALESCE;
        move.dx = MulDiv(start.x - GetSystemMetrics(SM_XVIRTUALSCREEN), 65535,
                         GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1);
        move.dy = MulDiv(start.y + (end.y - start.y) * i / 3 - GetSystemMetrics(SM_YVIRTUALSCREEN), 65535,
                         GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1);
    }
    events[4].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    Check(GetForegroundWindow() == dialog && WindowFromPoint(end) == box);
    auto sent = SendInput(5, events, sizeof(INPUT));
    if (sent && sent < 5)
        SendInput(1, &events[4], sizeof(INPUT));
    Check(sent == 5);
}
void Drag(HWND dialog, int from, int to)
{
    HWND box = GetDlgItem(dialog, 401);
    auto boundsAt = [&](int row) {
        RECT r{};
        Check(SendMessage(box, LB_GETITEMRECT, 0, reinterpret_cast<LPARAM>(&r)) != LB_ERR);
        OffsetRect(&r, 0, row * (r.bottom - r.top));
        return r;
    };
    auto notify = [&](UINT code, int row) {
        RECT r = boundsAt(row);
        POINT p{r.left + 10, (r.top + r.bottom) / 2};
        ClientToScreen(box, &p);
        DRAGLISTINFO info{code, box, p};
        return SendMessage(dialog, RegisterWindowMessage(DRAGLISTMSGSTRING), 401,
                           reinterpret_cast<LPARAM>(&info));
    };
    Check(notify(DL_BEGINDRAG, from) != 0);
    auto before = Load(profile);
    auto checkPreview = [&](int row) {
        notify(DL_DRAGGING, row);
        auto preview = GetDlgItem(dialog, 420);
        RECT item = boundsAt(row), bounds{};
        Check(IsWindowVisible(preview) && GetWindowRect(preview, &bounds));
        MapWindowPoints(box, nullptr, reinterpret_cast<POINT*>(&item), 2);
        Check(bounds.top == item.top && bounds.bottom == item.bottom && bounds.right == item.right);
        wchar_t label[256]{};
        GetWindowText(preview, label, 256);
        Check(std::wstring_view(label).contains(before.at(from).plugin.version));
        Check(Load(profile).at(from).key == before.at(from).key);
    };
    checkPreview(3);
    checkPreview(to);
    notify(DL_CANCELDRAG, to);
    Check(!GetDlgItem(dialog, 420) && Load(profile).at(from).key == before.at(from).key);
    Check(notify(DL_BEGINDRAG, from) != 0);
    checkPreview(to);
    notify(DL_DROPPED, to);
    Check(!GetDlgItem(dialog, 420));
}
void CheckActive(const wchar_t* key)
{
    auto list = Load(profile);
    Check(list.size() == 2 && list[0].key == key && list[0].enabled && !list[1].enabled);
}
void CALLBACK Step(HWND, UINT, UINT_PTR, DWORD)
{
    try
    {
        Check(GetTickCount64() - started < 20000);
        auto dialog = Dialog(401);
        if (!dialog)
            return;
        if (auto prompt = Dialog(IDYES); prompt && GetWindow(prompt, GW_OWNER) == dialog)
        {
            Check(stage == 1 || stage == 3 || stage == 5 || stage == 8 || stage == 10 || stage == 12);
            if (stage == 8 || stage == 10)
                Check(GetDlgItem(prompt, IDCANCEL) != nullptr);
            ++stage;
            PostMessage(prompt, WM_COMMAND, stage == 9 ? IDCANCEL : IDYES, 0);
            return;
        }
        auto warning = GetWindow(dialog, GW_ENABLEDPOPUP);
        if (warning && warning != dialog && GetWindow(warning, GW_OWNER) == dialog && stage == 6)
        {
            bool found = false;
            EnumChildWindows(
                warning,
                [](HWND control, LPARAM data) -> BOOL {
                    wchar_t label[128]{};
                    GetWindowText(control, label, 128);
                    if (std::wstring_view(label) == L"版本切换失败，原服务保持不变")
                        *reinterpret_cast<bool*>(data) = true;
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&found));
            Check(found);
            ++stage;
            PostMessage(warning, WM_CLOSE, 0, 0);
            return;
        }
        if (!IsWindowEnabled(dialog))
            return;
        auto change = [&] {
            Check(IsWindowEnabled(GetDlgItem(dialog, 409)) != FALSE);
            ++stage;
            PostMessage(dialog, WM_COMMAND, 409, 0);
        };
        switch (stage)
        {
        case -2:
            if (GetForegroundWindow() == dialog)
                stage = 0;
            return;
        case 0:
            if (pointer)
            {
                if (GetForegroundWindow() != dialog)
                {
                    Check(SetWindowPos(dialog, HWND_TOPMOST, 0, 0, 0, 0,
                                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) != FALSE);
                    SetForegroundWindow(dialog);
                    if (GetForegroundWindow() != dialog)
                    {
                        auto list = GetDlgItem(dialog, 401);
                        RECT r{};
                        Check(GetClientRect(list, &r) && GetCursorPos(&savedPointer));
                        restore = true;
                        POINT blank{r.left + 40, r.bottom - 12};
                        Check(ClientToScreen(list, &blank) && WindowFromPoint(blank) == list);
                        Check(SetCursorPos(blank.x, blank.y) && GetAsyncKeyState(VK_LBUTTON) >= 0);
                        POINT actual{};
                        Check(GetCursorPos(&actual) && actual.x == blank.x && actual.y == blank.y &&
                              WindowFromPoint(actual) == list);
                        INPUT events[2]{};
                        events[0].type = events[1].type = INPUT_MOUSE;
                        events[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                        events[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
                        auto sent = SendInput(2, events, sizeof(INPUT));
                        if (sent == 1)
                            SendInput(1, &events[1], sizeof(INPUT));
                        Check(sent == 2);
                    }
                    stage = -2;
                    return;
                }
                stage = -1;
                PointerDrag(dialog);
                return;
            }
            Drag(dialog, 0, 1);
            [[fallthrough]];
        case -1:
            if (pointer)
            {
                if (Load(profile).at(1).key != L"old")
                    return;
                RestorePointer();
                std::puts("PASS actual mouse drag from first to second row persisted");
                stage = 0;
            }
            Check(Load(profile).at(1).key == L"old");
            Drag(dialog, 1, 0);
            CheckActive(L"old");
            change();
            break;
        case 2:
            CheckActive(L"new");
            change();
            break;
        case 4:
            CheckActive(L"old");
            std::ofstream(profile / L"plugins/org.test.ui/2.0.0/main.js") << "export function missing() {}";
            change();
            break;
        case 7:
        case 9:
            CheckActive(L"old");
            ++stage;
            PostMessage(dialog, WM_COMMAND, 408, 0);
            break;
        case 11:
            Check(Load(profile).at(0).retained && !IsWindowEnabled(GetDlgItem(dialog, 404)) &&
                  !IsWindowEnabled(GetDlgItem(dialog, 403)) && !IsWindowEnabled(GetDlgItem(dialog, 407)));
            ++stage;
            PostMessage(dialog, WM_COMMAND, 408, 0);
            break;
        case 13:
            ++stage;
            PostMessage(dialog, WM_COMMAND, IDCANCEL, 0);
            break;
        }
    }
    catch (...)
    {
        std::fprintf(stderr, "FAIL plugin dialog stage %d elapsed=%llu\n", stage, GetTickCount64() - started);
        EnumThreadWindows(
            GetCurrentThreadId(),
            [](HWND hwnd, LPARAM) -> BOOL {
                wchar_t type[80]{};
                GetClassName(hwnd, type, 80);
                std::fprintf(stderr, "%ls %p owner=%p enabled=%d visible=%d yes=%p ok=%p list=%p\n", type,
                             hwnd, GetWindow(hwnd, GW_OWNER), IsWindowEnabled(hwnd), IsWindowVisible(hwnd),
                             GetDlgItem(hwnd, IDYES), GetDlgItem(hwnd, IDOK), GetDlgItem(hwnd, 401));
                return TRUE;
            },
            0);
        RestorePointer();
        ExitProcess(2);
    }
}
} // namespace
int main(int argc, char** argv)
{
    pointer = argc == 2 && std::string_view(argv[1]) == "--pointer";
    if (argc != 1 && !pointer)
        return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    InitCommonControls();
    profile = fs::current_path() / (L"plugin-ui-" + std::to_wstring(GetTickCount64()));
    try
    {
        Check(fs::create_directory(profile));
        std::vector<Instance> items;
        for (std::string version : {"1.0.0", "2.0.0"})
        {
            auto root = profile / L"plugins/org.test.ui" / version;
            fs::create_directories(root);
            std::ofstream(root / L"plugin.json")
                << R"({"schemaVersion":1,"apiVersion":1,"id":"org.test.ui","version":")" << version
                << R"(","kind":"translate","name":"Test","runtime":"js","entry":"main.js"})";
            std::ofstream(root / L"main.js") << "export function translate(){return {text:'ok'}}";
            items.push_back({Inspect(root), items.empty() ? L"old" : L"new", L"Test", L"{}", items.empty()});
        }
        items[0].plugin.archiveDigest = std::wstring(64, L'a');
        Save(profile, items);
        started = GetTickCount64();
        auto timer = SetTimer(nullptr, 0, 80, Step);
        Check(timer != 0);
        Manage(nullptr, profile, [](const wchar_t* key) { return std::wstring(key); });
        KillTimer(nullptr, timer);
        RestorePointer();
        Check(stage == 14);
        auto remaining = Load(profile);
        Check(remaining.size() == 1 && remaining[0].key == L"new");
        fs::remove_all(profile);
        std::puts("PASS row preview over blank space, drag cancel, drop, upgrade, rollback, invalid JS "
                  "rejection, cancel, retain "
                  "and forget");
        return 0;
    }
    catch (...)
    {
        RestorePointer();
        std::fprintf(stderr, "FAIL stage %d\n", stage);
        return 1;
    }
}
