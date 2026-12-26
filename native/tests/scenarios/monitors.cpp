#include <vofelo/capture/selection.hpp>
#include <dwmapi.h>
#include <string>
#include <string_view>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace
{
constexpr auto kOverlay = L"VOFELO.Native.Selection", kEditor = L"VOFELO.Native.Editor";
constexpr auto kScroll = L"VOFELO.Native.Scroll", kRecord = L"VOFELO.Native.Recording";
DWORD app;
void Require(bool ok, const char* what)
{
    if (!ok)
        throw std::runtime_error(what);
}
LONG Width(RECT r)
{
    return r.right - r.left;
}
LONG Height(RECT r)
{
    return r.bottom - r.top;
}
POINT Center(RECT r)
{
    return {r.left + Width(r) / 2, r.top + Height(r) / 2};
}
RECT Bounds(HWND h)
{
    RECT r{};
    Require(GetWindowRect(h, &r) != FALSE, "window rectangle");
    return r;
}
void Inside(HWND h, RECT area, bool centered = false)
{
    auto r = Bounds(h);
    RECT clipped{};
    if (!IntersectRect(&clipped, &area, &r) || !EqualRect(&r, &clipped) ||
        (centered && (abs(Center(r).x - Center(area).x) > 1 || abs(Center(r).y - Center(area).y) > 1)))
    {
        std::printf("window [%ld,%ld,%ld,%ld] outside target [%ld,%ld,%ld,%ld] or misplaced\n", r.left, r.top,
                    r.right, r.bottom, area.left, area.top, area.right, area.bottom);
        throw std::runtime_error("window placement");
    }
}
void Pump()
{
    MSG msg{};
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}
template <class Test> void Wait(Test ready, const char* what)
{
    auto start = GetTickCount64();
    do
    {
        Pump();
        if (ready())
            return;
        Sleep(15);
    } while (GetTickCount64() - start < 6500);
    throw std::runtime_error(what);
}
DWORD Owner(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}
HWND Find(const wchar_t* name, int control = 0, DWORD pid = app)
{
    struct Query
    {
        const wchar_t* name;
        int control;
        DWORD pid;
        HWND result;
    };
    Query query{name, control, pid, nullptr};
    EnumWindows(
        [](HWND h, LPARAM data) -> BOOL {
            auto& q = *reinterpret_cast<Query*>(data);
            if (Owner(h) != q.pid || !IsWindowVisible(h) || (q.control && !GetDlgItem(h, q.control)))
                return TRUE;
            wchar_t cls[128]{};
            if (!GetClassName(h, cls, 128) || wcscmp(cls, q.name))
                return TRUE;
            q.result = h;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&query));
    return query.result;
}
HWND Window(const wchar_t* name, int control = 0)
{
    HWND hwnd = nullptr;
    Wait(
        [&] {
            hwnd = Find(name, control);
            return hwnd != nullptr;
        },
        "waiting for window");
    return hwnd;
}
void Send(HWND h, UINT msg, WPARAM w, LPARAM l = 0)
{
    Require(Owner(h) == app || Owner(h) == GetCurrentProcessId(), "unexpected target");
    DWORD_PTR result = 0;
    Require(SendMessageTimeout(h, msg, w, l, SMTO_ABORTIFHUNG, 3500, &result) != 0, "message timeout");
}
void Close(HWND h)
{
    Require(Owner(h) == app && PostMessage(h, WM_CLOSE, 0, 0), "close");
    Wait([&] { return !IsWindowVisible(h); }, "window did not close");
}
void Move(POINT p)
{
    Require(SetCursorPos(p.x, p.y) != FALSE, "move cursor");
    POINT actual{};
    Require(GetCursorPos(&actual) && p.x == actual.x && p.y == actual.y, "pointer moved");
}
void Drag(HWND h, RECT r, bool reverse = false)
{
    auto bounds = Bounds(h);
    OffsetRect(&r, -bounds.left, -bounds.top);
    auto first = MAKELPARAM(r.left, r.top), last = MAKELPARAM(r.right, r.bottom);
    Send(h, WM_LBUTTONDOWN, MK_LBUTTON, reverse ? last : first);
    Send(h, WM_MOUSEMOVE, MK_LBUTTON, reverse ? first : last);
    Send(h, WM_LBUTTONUP, 0, reverse ? first : last);
}
struct Desktop
{
    std::vector<MONITORINFO> screens;
    RECT bounds{}, seam{};
    static BOOL CALLBACK Add(HMONITOR m, HDC, LPRECT, LPARAM data)
    {
        MONITORINFO info{sizeof(info)};
        if (!GetMonitorInfo(m, &info))
            return FALSE;
        auto& d = *reinterpret_cast<Desktop*>(data);
        d.screens.push_back(info);
        UnionRect(&d.bounds, &d.bounds, &info.rcMonitor);
        return TRUE;
    }
    void Read()
    {
        Require(EnumDisplayMonitors(nullptr, nullptr, Add, reinterpret_cast<LPARAM>(this)) != FALSE,
                "enumeration");
        Require(!screens.empty(), "no active displays");
        for (auto& a : screens)
            for (auto& b : screens)
            {
                auto x = a.rcMonitor, y = b.rcMonitor;
                int start = std::max(x.top, y.top), end = std::min(x.bottom, y.bottom);
                if (x.right == y.left && end - start >= 300)
                {
                    int middle = (start + end) / 2;
                    seam = {x.right - 120, middle - 72, x.right + 120, middle + 72};
                    return;
                }
                start = std::max(x.left, y.left);
                end = std::min(x.right, y.right);
                if (x.bottom == y.top && end - start >= 300)
                {
                    int middle = (start + end) / 2;
                    seam = {middle - 120, x.bottom - 72, middle + 120, x.bottom + 72};
                    return;
                }
            }
    }
};
// Only query display geometry and system state. No capture, cursor movement or visible windows.
void DescribeDesktop()
{
    Desktop desktop;
    desktop.Read();
    HIGHCONTRAST contrast{sizeof(contrast)};
    Require(SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) != FALSE,
            "high contrast");
    std::printf("{\"highContrast\":%s,\"sharedEdge\":%s,\"screens\":[",
                contrast.dwFlags & HCF_HIGHCONTRASTON ? "true" : "false",
                IsRectEmpty(&desktop.seam) ? "false" : "true");
    bool first = true;
    for (const auto& screen : desktop.screens)
    {
        const auto r = screen.rcMonitor;
        const auto p = Center(r);
        auto probe = CreateWindowEx(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, p.x, p.y,
                                    1, 1, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        Require(probe != nullptr, "DPI probe");
        auto dpi = GetDpiForWindow(probe);
        DestroyWindow(probe);
        Require(dpi > 0, "display DPI");
        std::printf("%s{\"x\":%ld,\"y\":%ld,\"width\":%ld,\"height\":%ld,\"dpi\":%u,\"primary\":%s}",
                    first ? "" : ",", r.left, r.top, Width(r), Height(r), dpi,
                    screen.dwFlags & MONITORINFOF_PRIMARY ? "true" : "false");
        first = false;
    }
    std::puts("]}");
}
// A coordinate-dependent pattern detects one-pixel shifts, scaling, missing columns and UI contamination.
DWORD Pixel(int x, int y)
{
    // A repeating 256-row sample is ambiguous when matching a full monitor.
    return (DWORD(x) * 5249u + DWORD(y) * 48371u) & 0xffffff;
}
struct Pattern
{
    HWND hwnd = nullptr;
    std::vector<DWORD> data;
    BITMAPINFO info{};
    int offset = 0;
    Pattern(RECT area)
    {
        InflateRect(&area, 24, 24);
        auto& h = info.bmiHeader;
        h.biSize = sizeof(h);
        h.biPlanes = 1;
        h.biBitCount = 32;
        h.biWidth = Width(area);
        h.biHeight = -Height(area);
        for (int y = area.top; y < area.bottom; ++y)
            for (int x = area.left; x < area.right; ++x)
                data.push_back(Pixel(x, y));
        WNDCLASS wc{};
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"VOFELO.Test.Pattern";
        wc.lpfnWndProc = Proc;
        Require(RegisterClass(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS, "pattern class");
        hwnd = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"",
                              WS_POPUP, area.left, area.top, Width(area), Height(area), nullptr, nullptr,
                              wc.hInstance, this);
        Require(hwnd != nullptr, "pattern window");
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        UpdateWindow(hwnd);
        DwmFlush();
    }
    ~Pattern()
    {
        DestroyWindow(hwnd);
    }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_NCCREATE)
            SetWindowLongPtr(h, GWLP_USERDATA,
                             reinterpret_cast<LPARAM>(reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams));
        if (msg == WM_MOUSEWHEEL && GET_WHEEL_DELTA_WPARAM(w) < 0)
        {
            auto self = reinterpret_cast<Pattern*>(GetWindowLongPtr(h, GWLP_USERDATA));
            if (self->offset < 120)
            {
                self->offset += 60;
                RECT area = Bounds(h);
                size_t i = 0;
                for (int y = area.top; y < area.bottom; ++y)
                    for (int x = area.left; x < area.right; ++x)
                        self->data[i++] = Pixel(x, y + self->offset);
                InvalidateRect(h, nullptr, FALSE);
                UpdateWindow(h);
            }
            return 0;
        }
        if (msg == WM_PAINT)
        {
            auto self = reinterpret_cast<Pattern*>(GetWindowLongPtr(h, GWLP_USERDATA));
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(h, &ps);
            auto& b = self->info.bmiHeader;
            SetDIBitsToDevice(dc, 0, 0, b.biWidth, -b.biHeight, 0, 0, 0, -b.biHeight, self->data.data(),
                              &self->info, DIB_RGB_COLORS);
            EndPaint(h, &ps);
            return 0;
        }
        return DefWindowProc(h, msg, w, l);
    }
};
void CheckPixels(RECT desktop, RECT region, bool reverse)
{
    Pattern pattern(region);
    vofelo::capture::Overlay overlay;
    std::vector<RECT> candidates;
    vofelo::imaging::Bitmap bitmap(nullptr, DeleteObject);
    overlay.text = [](const wchar_t* key) { return std::wstring(key); };
    Require(overlay.Start(desktop, false, L"Test", L"Error",
                          [&](auto out, auto regions) {
                              bitmap = std::move(out);
                              candidates = std::move(regions);
                          }),
            "freeze");
    auto h = Find(kOverlay, 0, GetCurrentProcessId());
    Require(h != nullptr, "pixel overlay");
    Drag(h, region, reverse);
    // Exercise keyboard motion and the exact same image generation as Enter in the app.
    if (region.left == desktop.left)
        Send(h, WM_KEYDOWN, VK_LEFT);
    else if (region.right == desktop.right)
        Send(h, WM_KEYDOWN, VK_RIGHT);
    else
    {
        Send(h, WM_KEYDOWN, VK_RIGHT);
        OffsetRect(&region, 1, 0);
    }
    Send(h, WM_KEYDOWN, VK_RETURN);
    RECT expected{0, 0, Width(region), Height(region)};
    Require(!candidates.empty() && EqualRect(&expected, &candidates.front()),
            "crop recommendation coordinates");
    BITMAP b{};
    Require(GetObject(bitmap.get(), sizeof(b), &b) && b.bmWidth == Width(region) &&
                b.bmHeight == Height(region),
            "crop dimensions");
    BITMAPINFO info{};
    auto& header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biWidth = b.bmWidth;
    header.biHeight = -b.bmHeight;
    std::vector<DWORD> pixels(size_t(b.bmWidth) * b.bmHeight);
    auto dc = CreateCompatibleDC(nullptr);
    int lines = GetDIBits(dc, bitmap.get(), 0, b.bmHeight, pixels.data(), &info, DIB_RGB_COLORS);
    DeleteDC(dc);
    Require(lines == b.bmHeight, "read crop");
    size_t mismatches = 0;
    for (int y = 0; y < b.bmHeight; ++y)
        for (int x = 0; x < b.bmWidth; ++x)
            if ((pixels[size_t(y) * b.bmWidth + x] & 0xffffff) != Pixel(x + region.left, y + region.top))
                ++mismatches;
    std::printf("region (%ld,%ld) %ldx%ld, mismatches=%zu\n", region.left, region.top, b.bmWidth, b.bmHeight,
                mismatches);
    Require(!mismatches, "pixel mismatch");
}
HWND Select(HWND host, RECT desktop, UINT command = 2)
{
    Send(host, WM_COMMAND, command);
    auto h = Window(kOverlay);
    auto r = Bounds(h);
    Require(EqualRect(&r, &desktop), "virtual desktop bounds");
    return h;
}
void Toolbar(HWND h, RECT monitor)
{
    for (int id = 801; id <= 806; ++id)
    {
        auto button = GetDlgItem(h, id);
        Require(IsWindowVisible(button) != FALSE, "missing toolbar button");
        Inside(button, monitor);
        if (id != 806)
        {
            auto rect = Bounds(button);
            Require(Width(rect) == Height(rect) && GetWindowTextLength(button) > 0,
                    "selection button size and label");
        }
    }
}
HWND Editor(HWND h, RECT selection)
{
    Require(PostMessage(h, WM_KEYDOWN, VK_RETURN, 0) != FALSE, "enter");
    auto editor = Window(kEditor, 500);
    std::wstring size = std::to_wstring(Width(selection)) + L" × " + std::to_wstring(Height(selection));
    Wait(
        [&] {
            wchar_t title[256]{};
            GetWindowText(editor, title, 256);
            return std::wstring(title).find(size) != std::wstring::npos;
        },
        "editor output dimensions");
    return editor;
}
void CheckSelection(HWND host, const Desktop& d)
{
    auto h = Select(host, d.bounds);
    Send(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(75, 75));
    Send(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(120, 130));
    auto gui = [&] {
        GUITHREADINFO state{sizeof(state)};
        Require(GetGUIThreadInfo(GetWindowThreadProcessId(host, nullptr), &state) != FALSE,
                "selection thread");
        return state;
    };
    Require(gui().hwndCapture == h, "selection missing capture");
    Send(h, WM_KEYDOWN, VK_ESCAPE);
    Require(!Find(kOverlay) && !gui().hwndCapture, "Escape during first drag");
    h = Select(host, d.bounds);
    Drag(h, d.seam);
    auto p = Center(d.seam);
    ScreenToClient(h, &p);
    Send(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(p.x, p.y));
    Send(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(p.x + 30, p.y + 20));
    Send(h, WM_KEYDOWN, VK_ESCAPE);
    Require(Find(kOverlay) == h && !gui().hwndCapture, "Escape while moving existing selection");
    auto focusKey = [&](WPARAM key, HWND next) {
        auto target = gui().hwndFocus;
        Require(target && next && PostMessage(target, WM_KEYDOWN, key, 0), "selection keyboard input");
        Wait([&] { return gui().hwndFocus == next; }, "selection keyboard focus");
    };
    focusKey(VK_TAB, GetDlgItem(h, 801));
    focusKey(VK_ESCAPE, h);
    Close(Editor(h, d.seam));
    h = Select(host, d.bounds);
    Drag(h, d.seam);
    for (int id = 801; id <= 803; ++id)
        focusKey(VK_TAB, GetDlgItem(h, id));
    Require(PostMessage(GetDlgItem(h, 803), WM_KEYDOWN, VK_RETURN, 0) != FALSE, "activate cancel");
    Wait([&] { return !Find(kOverlay); }, "keyboard cancel selection");
    std::puts("PASS Esc releases first drag and rolls back an adjustment");
    Pattern pattern(d.seam);
    auto initial = Bounds(pattern.hwnd);
    for (auto& screen : d.screens)
    {
        RECT clipped{};
        if (!IntersectRect(&clipped, &initial, &screen.rcMonitor))
            continue;
        auto at = Center(clipped);
        Move(at);
        h = Select(host, d.bounds);
        // Hide the real window after freezing. The recommendation must still match the original frame.
        ShowWindow(pattern.hwnd, SW_HIDE);
        ScreenToClient(h, &at);
        Send(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(at.x, at.y));
        Send(h, WM_LBUTTONUP, 0, MAKELPARAM(at.x, at.y));
        Close(Editor(h, clipped));
        ShowWindow(pattern.hwnd, SW_SHOWNOACTIVATE);
        UpdateWindow(pattern.hwnd);
        DwmFlush();
    }
    std::puts("PASS frozen single-click recommendation clipped to each side of the seam");
}
void DragToolbar(HWND overlay, RECT screen)
{
    auto grip = GetDlgItem(overlay, 806);
    auto action = GetDlgItem(overlay, 804);
    auto start = Center(Bounds(grip));
    auto button = Center(Bounds(action));
    auto press = [](bool down) {
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        Require(SendInput(1, &input, sizeof(input)) == 1, "mouse input");
    };
    auto aim = [&](POINT p, HWND target) {
        Move(p);
        DwmFlush();
        Require(Owner(target) == app && GetAncestor(target, GA_ROOT) == overlay, "toolbar owner");
        Require(WindowFromPoint(p) == target, target == grip ? "grip obscured" : "action obscured");
        Require(GetAsyncKeyState(VK_LBUTTON) >= 0 && GetAsyncKeyState(VK_RBUTTON) >= 0,
                "toolbar mouse in use");
    };
    auto captured = [&] {
        GUITHREADINFO state{sizeof(state)};
        return GetGUIThreadInfo(GetWindowThreadProcessId(overlay, nullptr), &state) &&
               state.hwndCapture == grip;
    };
    auto moved = [&](int x, int y) {
        auto p = Center(Bounds(grip)), q = Center(Bounds(action));
        return p.x == start.x + x && p.y == start.y + y && q.x == button.x + x && q.y == button.y + y;
    };
    for (bool cancel : {true, false})
    {
        aim(start, grip);
        press(true);
        try
        {
            Wait(captured, cancel ? "first grip capture" : "second grip capture");
            Require(GetForegroundWindow() == overlay, "toolbar focus lost");
            Move({start.x - 32, start.y - 24});
            Wait([&] { return moved(-32, -24); }, "toolbar drag");
            if (cancel)
                Send(overlay, WM_KEYDOWN, VK_ESCAPE);
        }
        catch (...)
        {
            press(false);
            throw;
        }
        press(false);
        Wait([&] { return !captured() && GetAsyncKeyState(VK_LBUTTON) >= 0; }, "release grip");
        Require(cancel ? moved(0, 0) : moved(-32, -24), "drag restore or commit");
        Toolbar(overlay, screen);
    }
    aim(Center(Bounds(action)), action);
    press(true);
    press(false);
    std::puts("PASS toolbar drag, Esc rollback, move and click");
}
void DelayedScroll(HWND host, RECT screen, bool keyboard)
{
    auto target = screen;
    InflateRect(&target, -24, -24);
    Pattern pattern(target);
    Move(Center(screen));
    Send(host, WM_COMMAND, 3);
    auto overlay = Window(kOverlay);
    auto actual = Bounds(overlay);
    Require(EqualRect(&actual, &screen), "delayed scroll screen");
    Toolbar(overlay, screen);
    if (keyboard)
        Send(overlay, WM_KEYDOWN, 'L');
    else
        DragToolbar(overlay, screen);
    auto bar = Window(kScroll);
    Require(!Find(kOverlay), "selection retained after scroll");
    Send(GetDlgItem(bar, 601), BM_CLICK, 0);
    auto size = std::to_wstring(Width(screen)) + L" × " + std::to_wstring(Height(screen) + 120);
    wchar_t previewTitle[256]{};
    try
    {
        Wait(
            [&] {
                GetWindowText(bar, previewTitle, 256);
                return pattern.offset == 120 &&
                       std::wstring_view(previewTitle).find(size) != std::wstring_view::npos;
            },
            "delayed scroll did not grow");
    }
    catch (...)
    {
        std::fprintf(stderr,
                     "Expected +120px, screen origin (%ld,%ld), page offset %d, target visible %d, expected "
                     "dimensions %d\n",
                     screen.left, screen.top, pattern.offset, WindowFromPoint(Center(screen)) == pattern.hwnd,
                     std::wstring_view(previewTitle).find(size) != std::wstring_view::npos);
        throw;
    }
    Send(GetDlgItem(bar, 605), BM_CLICK, 0);
    auto editor = Window(kEditor, 500);
    wchar_t title[256]{};
    GetWindowText(editor, title, 256);
    Require(std::wstring_view(title).find(size) != std::wstring_view::npos, "delayed scroll editor size");
    Close(editor);
    std::printf("PASS delayed fullscreen -> %s -> scroll +120px -> editor\n", keyboard ? "L" : "toolbar");
}
void CheckSeam(HWND host, const Desktop& d)
{
    std::puts("Cross-screen selection and single-screen restrictions");
    auto h = Select(host, d.bounds);
    Drag(h, d.seam);
    Require(IsWindowVisible(GetDlgItem(h, 801)) != FALSE, "missing cross-screen selection");
    for (int key : {'L', 'G'})
    {
        std::printf("Checking %c warning\n", key);
        Require(PostMessage(h, WM_KEYDOWN, key, 0) != FALSE, "send cross-screen action");
        auto warning = Window(L"#32770");
        Require(GetWindow(warning, GW_OWNER) == h && !Find(kRecord) && !Find(kScroll),
                "cross-screen warning owner");
        bool found = false;
        for (HWND child = GetWindow(warning, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        {
            wchar_t message[256]{};
            Send(child, WM_GETTEXT, 256, reinterpret_cast<LPARAM>(message));
            found |= std::wstring_view(message).find(L"截长图和录制需要单屏选区") != std::wstring_view::npos;
        }
        Require(found, "wrong warning text");
        Close(warning);
        Wait([&] { return IsWindowEnabled(h) && !IsWindowVisible(warning); }, "resume after warning");
    }
    auto editor = Editor(h, d.seam);
    Close(editor);
    std::puts("PASS L/G warnings retained selection, editor dimensions 240x144");
}
void CheckDialog(HWND dialog, RECT work, bool ocr)
{
    Inside(dialog, work, ocr);
    RECT client{};
    Require(GetClientRect(dialog, &client) != FALSE, "dialog client");
    MapWindowPoints(dialog, nullptr, reinterpret_cast<POINT*>(&client), 2);
    if (!ocr)
        for (int id : {512, 513, 514, 515, 516})
            Require(GetDlgItem(dialog, id) && !IsWindowVisible(GetDlgItem(dialog, id)),
                    "empty translation showed result controls");
    if (ocr)
        Wait(
            [&] {
                DWORD_PTR length = 0;
                auto result = GetDlgItem(dialog, 513);
                return !IsWindowVisible(GetDlgItem(dialog, 512)) && Owner(result) == app &&
                       SendMessageTimeout(result, WM_GETTEXTLENGTH, 0, 0, SMTO_ABORTIFHUNG, 1000, &length) &&
                       length > 0;
            },
            "OCR missing-service state");
    auto actions =
        ocr ? std::vector<int>{501, 504, 505, 507, 508, 511, 513, 514, 515, 516, 517, 518, 519, IDCANCEL}
            : std::vector<int>{501, 502, 503, 504, 505, 506, 508, 509, 510, 511, 518, IDCANCEL};
    std::vector<RECT> occupied;
    for (int id : actions)
    {
        auto child = GetDlgItem(dialog, id);
        Require(child && IsWindowVisible(child), "dialog control missing");
        try
        {
            Inside(child, client);
            auto bounds = Bounds(child);
            for (auto other : occupied)
            {
                RECT overlap{};
                Require(!IntersectRect(&overlap, &other, &bounds), "overlapping translation controls");
            }
            occupied.push_back(bounds);
        }
        catch (...)
        {
            std::fprintf(stderr, "outside dialog control %d at %u DPI\n", id, GetDpiForWindow(dialog));
            throw;
        }
    }
}
void Settings(HWND host, const Desktop& d)
{
    Send(host, WM_COMMAND, 1);
    auto dialog = Window(L"#32770", 301);
    for (size_t i = 0; i <= d.screens.size(); ++i)
    {
        auto work = d.screens[i % d.screens.size()].rcWork;
        Require(SetWindowPos(dialog, nullptr, work.left + 16, work.top + 16, 0, 0,
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE) != FALSE,
                "move settings");
        Wait(
            [&] {
                return MonitorFromWindow(dialog, MONITOR_DEFAULTTONULL) ==
                       MonitorFromPoint(Center(work), MONITOR_DEFAULTTONULL);
            },
            "settings target monitor");
        Send(dialog, WM_NULL, 0);
        Inside(dialog, work);
        RECT client{};
        GetClientRect(dialog, &client);
        MapWindowPoints(dialog, nullptr, reinterpret_cast<POINT*>(&client), 2);
        std::vector<RECT> used;
        for (int id : {301, 302, 305, 306, 320, 321, 322, 323, 341, IDOK})
        {
            auto child = GetDlgItem(dialog, id);
            Require(child && IsWindowVisible(child), "settings control missing");
            Inside(child, client);
            auto r = Bounds(child);
            RECT clipped{};
            for (auto previous : used)
                Require(!IntersectRect(&clipped, &r, &previous), "settings overlap");
            used.push_back(r);
        }
        std::printf("PASS settings navigation and shortcut layout at %u DPI\n", GetDpiForWindow(dialog));
    }
    Close(dialog);
}
void Translation(HWND host, MONITORINFO a, MONITORINFO b)
{
    auto r = a.rcWork;
    Move({r.right - 12, r.bottom - 12});
    Send(host, WM_COMMAND, 5);
    auto dialog = Window(L"#32770", 512);
    CheckDialog(dialog, r, false);
    auto normal = Bounds(dialog);
    auto sourceDpi = GetDpiForWindow(dialog);
    int width = std::min(Width(normal) + 60, Width(r)), height = std::min(Height(normal) + 36, Height(r));
    Require(SetWindowPos(dialog, nullptr, r.left, r.top, width, height, SWP_NOZORDER | SWP_NOACTIVATE) !=
                FALSE,
            "resize translation");
    Send(host, WM_COMMAND, 5);
    auto again = Bounds(dialog);
    Inside(dialog, r);
    Require(Width(again) == width && Height(again) == height, "translation same-screen size");
    Move(Center(b.rcWork));
    Send(host, WM_COMMAND, 5);
    POINT cursor{};
    Require(GetCursorPos(&cursor) && PtInRect(&b.rcWork, cursor), "pointer left translation target");
    CheckDialog(dialog, b.rcWork, false);
    auto targetDpi = GetDpiForWindow(dialog);
    // Both edge buttons and the source card use device-independent margins.
    RECT actual{};
    GetClientRect(dialog, &actual);
    auto rightmost = Bounds(GetDlgItem(dialog, IDCANCEL));
    MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT*>(&rightmost), 2);
    Require(Width(actual) == MulDiv(410, targetDpi, 96) && Height(actual) == MulDiv(470, targetDpi, 96) &&
                actual.right - rightmost.right == MulDiv(5, targetDpi, 96) &&
                Width(rightmost) == MulDiv(38, targetDpi, 96),
            "translation DPI width");
    std::printf("Translation %u -> %u DPI, %ldx%ld -> %ldx%ld\n", sourceDpi, targetDpi, Width(normal),
                Height(normal), Width(Bounds(dialog)), Height(Bounds(dialog)));
    Move(Center(a.rcWork));
    Send(host, WM_COMMAND, 5);
    CheckDialog(dialog, a.rcWork, false);
    Require(GetDpiForWindow(dialog) == sourceDpi && Width(Bounds(dialog)) == Width(normal) &&
                Height(Bounds(dialog)) == Height(normal),
            "translation round trip");
    Close(dialog);
    std::puts("PASS translation edge clamp, same-screen resize, cross-screen reposition");
}
void RecordingControls(HWND bar, RECT work)
{
    Inside(bar, work);
    RECT client{};
    Require(GetClientRect(bar, &client) != FALSE, "recording client");
    MapWindowPoints(bar, nullptr, reinterpret_cast<POINT*>(&client), 2);
    std::vector<RECT> controls;
    for (int id = 701; id <= 723; ++id)
    {
        auto control = GetDlgItem(bar, id);
        Require(control && IsWindowVisible(control), "recording control missing");
        Inside(control, client);
        auto r = Bounds(control);
        for (const auto& other : controls)
        {
            RECT overlap{};
            Require(!IntersectRect(&overlap, &other, &r), "overlapping recording controls");
        }
        controls.push_back(r);
    }
    Require(!IsWindowVisible(GetDlgItem(bar, 724)), "unexpected text draft");
}
void CheckScreen(HWND host, const Desktop& d, const MONITORINFO& a, const MONITORINFO& b)
{
    RECT work = a.rcWork;
    auto center = Center(work);
    RECT selectionRect{center.x - 100, center.y - 80, center.x + 100, center.y + 80};
    Move(center);
    auto h = Select(host, d.bounds);
    Send(h, WM_KEYDOWN, 'F');
    Toolbar(h, a.rcMonitor);
    Close(Editor(h, a.rcMonitor));
    std::puts("PASS fullscreen selection, toolbar and editor dimensions");
    h = Select(host, d.bounds);
    Drag(h, selectionRect);
    Send(GetDlgItem(h, 801), BM_CLICK, 0);
    auto inlineEditor = Window(kEditor, 500);
    auto inlineCanvas = Bounds(GetDlgItem(inlineEditor, 500));
    Require(EqualRect(&inlineCanvas, &selectionRect), "inline selection geometry");
    auto inlineBar = Window(L"Static", 501);
    Inside(inlineBar, work);
    auto toolbarRect = Bounds(inlineBar);
    for (int id = 501; id <= 517; id++)
    {
        auto button = GetDlgItem(inlineBar, id);
        Inside(button, toolbarRect);
        auto r = Bounds(button);
        int slot = MulDiv(40, GetDpiForWindow(inlineBar), 96);
        Require(Width(r) == slot && Height(r) == slot && GetWindowTextLength(button) > 0,
                "annotation button size and label");
        for (int j = 501; j < id; ++j)
        {
            auto other = Bounds(GetDlgItem(inlineBar, j));
            RECT overlap{};
            Require(!IntersectRect(&overlap, &r, &other), "overlapping annotation buttons");
        }
    }
    Close(inlineEditor);
    // WM_CLOSE is posted. The owner becomes invisible before Windows destroys its owned windows.
    Wait([&] { return !IsWindow(inlineEditor) && !IsWindow(inlineBar); }, "orphaned inline toolbar");
    std::puts("PASS in-place annotation and 17 toolbar controls");
    Move(center);
    auto start = GetTickCount64();
    Send(host, WM_COMMAND, 3);
    Sleep(350);
    Move(Center(b.rcWork));
    Require(!Find(kOverlay), "delay fired early");
    h = Window(kOverlay);
    POINT atDeadline{};
    Require(GetCursorPos(&atDeadline) && PtInRect(&b.rcWork, atDeadline),
            "pointer moved before timer finished");
    auto elapsed = GetTickCount64() - start;
    std::printf("Delayed capture visible at %llu ms\n", elapsed);
    Require(elapsed >= 2900, "delay shorter than 3s");
    auto frozen = Bounds(h);
    Require(EqualRect(&frozen, &a.rcMonitor), "delayed monitor changed");
    Toolbar(h, a.rcMonitor);
    Drag(h, selectionRect);
    auto editor = Editor(h, selectionRect);
    // Pin placement follows the pointer at the moment of the pin command, independently of the timer.
    Move(Center(b.rcWork));
    Send(editor, WM_COMMAND, 510);
    auto pin = Window(L"VOFELO.Native.Pin");
    POINT atPin{};
    Require(GetCursorPos(&atPin) && PtInRect(&b.rcWork, atPin), "pointer left target while opening pin");
    Inside(pin, b.rcWork, true);
    Require(Width(Bounds(pin)) == 200 && Height(Bounds(pin)) == 160, "pin size");
    auto p = Center(Bounds(pin));
    Send(pin, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(p.x, p.y));
    Require(Width(Bounds(pin)) == 220 && Height(Bounds(pin)) == 176, "pin wheel zoom");
    Inside(pin, b.rcWork, true);
    Close(pin);
    Close(editor);
    std::puts("PASS delayed monitor lock after pointer switch, crop, pin and zoom");
    Move(center);
    for (int key : {'L', 'G'})
    {
        h = Select(host, d.bounds);
        Drag(h, selectionRect, true);
        Toolbar(h, a.rcMonitor);
        Require(PostMessage(h, WM_KEYDOWN, key, 0) != FALSE, "start action");
        auto bar = Window(key == 'L' ? kScroll : kRecord);
        Inside(bar, work);
        auto checkBar = [&](RECT available) {
            if (key == 'G')
            {
                RecordingControls(bar, available);
                return;
            }
            Inside(bar, available);
            int slot = MulDiv(44, GetDpiForWindow(bar), 96);
            for (int id = 601; id <= 605; ++id)
            {
                auto button = GetDlgItem(bar, id);
                Inside(button, Bounds(bar));
                Require(Width(Bounds(button)) == slot && Height(Bounds(button)) == slot,
                        "scroll button size");
            }
        };
        checkBar(work);
        auto r = Bounds(bar);
        auto dest = Center(b.rcWork);
        Require(SetWindowPos(bar, nullptr, dest.x - Width(r) / 2, dest.y - Height(r) / 2, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
                "move toolbar");
        Wait(
            [&] {
                return MonitorFromWindow(bar, MONITOR_DEFAULTTONULL) ==
                       MonitorFromPoint(dest, MONITOR_DEFAULTTONULL);
            },
            "toolbar monitor change");
        checkBar(b.rcWork);
        if (key == 'L')
        {
            auto tab = [&](HWND current, int next) {
                Require(PostMessage(current, WM_KEYDOWN, VK_TAB, 0) != FALSE, "scroll Tab");
                Wait(
                    [&] {
                        GUITHREADINFO state{sizeof(state)};
                        return GetGUIThreadInfo(GetWindowThreadProcessId(bar, nullptr), &state) &&
                               state.hwndFocus == GetDlgItem(bar, next);
                    },
                    "scroll Tab focus");
            };
            tab(bar, 601);
            tab(GetDlgItem(bar, 601), 602);
            tab(GetDlgItem(bar, 602), 603);
            Require(PostMessage(GetDlgItem(bar, 603), WM_KEYDOWN, VK_RETURN, 0) != FALSE, "keyboard pause");
            Wait([&] { return IsDlgButtonChecked(bar, 603) == BST_CHECKED; }, "scroll paused");
            tab(GetDlgItem(bar, 603), 605);
            std::puts("PASS scroll toolbar moved with five controls, keyboard pause and disabled undo");
        }
        else
            std::puts("PASS recording toolbar moved with 23 visible, separate controls");
        Close(bar);
    }
    std::puts("PASS single-monitor scrolling and recording controls");
    Move(center);
    h = Select(host, d.bounds, 6);
    Drag(h, selectionRect);
    Send(h, WM_KEYDOWN, VK_RETURN);
    auto ocr = Window(L"#32770", 512);
    Require(IsWindowVisible(GetDlgItem(ocr, 507)) != FALSE, "OCR preview");
    CheckDialog(ocr, work, true);
    Close(ocr);
    std::puts("PASS OCR centered on capture monitor");
    Translation(host, a, b);
}
} // namespace
int wmain(int argc, wchar_t** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 2 || !SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        return 2;
    if (std::wstring_view(argv[1]) == L"--environment")
    {
        try
        {
            DescribeDesktop();
            return 0;
        }
        catch (const std::exception& ex)
        {
            std::fprintf(stderr, "FAIL %s\n", ex.what());
            return 1;
        }
    }
    app = wcstoul(argv[1], nullptr, 10);
    if (!app)
        return 2;
    POINT saved{};
    HWND host = nullptr;
    bool restore = GetCursorPos(&saved) != FALSE;
    int status = 1;
    try
    {
        Wait(
            [&] {
                host = FindWindow(L"VOFELO.Native.Host", L"VOFELO Native Test");
                return host && Owner(host) == app;
            },
            "isolated host");
        Require(restore, "save pointer");
        Desktop d;
        d.Read();
        Require(!IsRectEmpty(&d.seam),
                "need two extended monitors with a shared edge of at least 300 pixels");
        for (auto& screen : d.screens)
        {
            auto area = screen.rcMonitor;
            auto p = Center(screen.rcWork);
            RECT sample{p.x - 100, p.y - 80, p.x + 100, p.y + 80};
            {
                Pattern probe(sample);
                std::printf("Monitor (%ld,%ld) %ldx%ld DPI %u%s\n", area.left, area.top, Width(area),
                            Height(area), GetDpiForWindow(probe.hwnd),
                            screen.dwFlags & MONITORINFOF_PRIMARY ? " primary" : "");
            }
            Move({p.x + 200, p.y + 150});
            CheckPixels(d.bounds, sample, false);
            if (area.left == d.bounds.left)
                CheckPixels(d.bounds, {area.left, p.y - 40, area.left + 128, p.y + 40}, true);
            if (area.right == d.bounds.right)
                CheckPixels(d.bounds, {area.right - 128, p.y - 40, area.right, p.y + 40}, false);
        }
        CheckPixels(d.bounds, d.seam, false);
        CheckPixels(d.bounds, d.seam, true);
        std::puts("PASS single-screen and bidirectional seam pixels after a one-pixel move");
        Settings(host, d);
        CheckSelection(host, d);
        CheckSeam(host, d);
        DelayedScroll(host, d.screens.front().rcMonitor, false);
        DelayedScroll(host, d.screens.back().rcMonitor, true);
        Move(Center(d.screens.front().rcWork));
        Send(host, WM_COMMAND, 3);
        Move(Center(d.screens.back().rcWork));
        Send(host, WM_COMMAND, 3);
        Sleep(3400);
        Require(!Find(kOverlay), "second delayed action did not cancel");
        std::puts("PASS delayed capture cancellation after changing monitors");
        for (size_t i = 0; i < d.screens.size(); ++i)
        {
            std::printf("Testing screen %zu -> %zu\n", i, (i + 1) % d.screens.size());
            CheckScreen(host, d, d.screens[i], d.screens[(i + 1) % d.screens.size()]);
        }
        Require(!Find(kOverlay) && !Find(kEditor) && !Find(kScroll) && !Find(kRecord) &&
                    !Find(L"VOFELO.Native.Pin") && !Find(L"#32770"),
                "residual window");
        status = 0;
    }
    catch (const std::exception& ex)
    {
        std::fprintf(stderr, "FAIL %s\n", ex.what());
        for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT))
        {
            if (Owner(h) == app && IsWindowVisible(h))
            {
                wchar_t name[96]{};
                GetClassName(h, name, 96);
                std::printf("remaining %ls enabled %d\n", name, IsWindowEnabled(h));
            }
        }
    }
    if (host && Owner(host) == app)
        PostMessage(host, WM_CLOSE, 0, 0);
    if (restore && !SetCursorPos(saved.x, saved.y))
        status = 2;
    return status;
}
