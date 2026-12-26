#include <vofelo/pin/window.hpp>
#include <vofelo/history/recent.hpp>
#include <vofelo/long_capture/session.hpp>
#include "toolbar_monitor.hpp"
#include <dwmapi.h>
#include <commctrl.h>
#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace
{
using namespace vofelo;
constexpr int Width = 240, Height = 160;
constexpr auto kScroll = L"VOFELO.Native.Scroll", kOutline = L"VOFELO.Native.Scroll.Outline";
const auto Text = [](const wchar_t* text) { return std::wstring(text); };
void Require(bool ok, const char* what)
{
    if (!ok)
        throw std::runtime_error(what);
}
HWND Find(const wchar_t* name, HWND skip = nullptr)
{
    HWND hwnd = nullptr;
    while ((hwnd = FindWindowEx(nullptr, hwnd, name, nullptr)) != nullptr)
        if (GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId() && hwnd != skip)
            return hwnd;
    return nullptr;
}
RECT Bounds(HWND hwnd)
{
    RECT rect{};
    Require(GetWindowRect(hwnd, &rect) != FALSE, "bounds");
    return rect;
}
void Pump()
{
    MSG message{};
    while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&message);
        DispatchMessage(&message);
    }
    DwmFlush();
}
template <class T> void Wait(T ready, const char* what)
{
    auto start = GetTickCount64();
    do
    {
        Pump();
        if (ready())
            return;
        Sleep(12);
    } while (GetTickCount64() - start < 6500);
    throw std::runtime_error(what);
}
bool Status(HWND hwnd, const wchar_t* text)
{
    wchar_t title[256]{};
    GetWindowText(hwnd, title, 256);
    return std::wstring_view(title).contains(text);
}
void Press(HWND hwnd, int id)
{
    SendMessage(hwnd, WM_COMMAND, id, 0);
}
screen_frames::Frame Pattern(int width, int height, int dx = 0, int dy = 0)
{
    screen_frames::Frame frame{width, height, {}};
    frame.pixels.reserve(size_t(width) * height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            frame.pixels.push_back(((x + dx) * 5249u + (y + dy) * 48371u) & 0xffffff);
    return frame;
}
struct Page
{
    int x = 0, y = 0, wheels = 0;
    bool delayed = false, loading = false;
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_NCCREATE)
            SetWindowLongPtr(hwnd, GWLP_USERDATA,
                             reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams));
        auto page = reinterpret_cast<Page*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL)
        {
            ++page->wheels;
            if (page->delayed && page->wheels == 1)
            {
                page->loading = true;
                SetTimer(hwnd, 7, 950, nullptr);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            bool down = msg == WM_MOUSEWHEEL;
            int& offset = down ? page->y : page->x;
            if (offset < 120 && GET_WHEEL_DELTA_WPARAM(w) == (down ? -120 : 120))
                offset += 40;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (msg == WM_TIMER && w == 7)
        {
            KillTimer(hwnd, 7);
            page->loading = false;
            page->y = 40;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (msg == WM_PAINT)
        {
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(hwnd, &ps);
            RECT client{};
            GetClientRect(hwnd, &client);
            if (page->loading)
            {
                FillRect(dc, &client, GetSysColorBrush(COLOR_WINDOW));
                EndPaint(hwnd, &ps);
                return 0;
            }
            auto image = Pattern(client.right, client.bottom, page->x, page->y).Bitmap();
            imaging::View view(image.get());
            BitBlt(dc, 0, 0, client.right, client.bottom, view.get(), 0, 0, SRCCOPY);
            EndPaint(hwnd, &ps);
            return 0;
        }
        return DefWindowProc(hwnd, msg, w, l);
    }
};
void Scroll(bool horizontal, bool cover)
{
    WNDCLASS wc{};
    wc.lpfnWndProc = Page::Proc;
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpszClassName = L"VOFELO.Test.ScrollPage";
    Require(RegisterClass(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS, "page class");
    Page page;
    MONITORINFO monitor{sizeof(monitor)};
    auto screen =
        MonitorFromPoint({horizontal ? GetSystemMetrics(SM_XVIRTUALSCREEN) : 0, 0}, MONITOR_DEFAULTTONEAREST);
    Require(GetMonitorInfo(screen, &monitor) != FALSE, "monitor");
    std::printf("Scroll page origin (%ld,%ld) horizontal=%d cover=%d\n", monitor.rcWork.left,
                monitor.rcWork.top, int(horizontal), int(cover));
    auto hwnd = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE,
                               monitor.rcWork.left + 90, monitor.rcWork.top + 100, Width, Height, nullptr,
                               nullptr, wc.hInstance, &page);
    auto area = Bounds(hwnd);
    Wait([&] { return screen_frames::Capture(area, false) == Pattern(Width, Height); },
         "synthetic page visibility");
    Require(WindowFromPoint({area.left + Width / 2, area.top + Height / 2}) == hwnd, "unexpected target");
    long_capture::Session session;
    imaging::Bitmap output(nullptr, DeleteObject);
    Require(session.Start(area, Text, [&](imaging::Bitmap bitmap) { output = std::move(bitmap); }), "start");
    auto preview = Find(kScroll);
    auto outline = Find(kOutline);
    Require(preview && outline && IsWindowVisible(outline), "outline");
    auto region = CreateRectRgn(0, 0, 0, 0);
    bool hollow = GetWindowRgn(outline, region) == COMPLEXREGION && PtInRegion(region, 1, 1) &&
                  !PtInRegion(region, 2, 2);
    DeleteObject(region);
    Require(hollow, "outline overlaps capture");
    int direction = horizontal ? 602 : 601;
    int opposite = horizontal ? 601 : 602;
    Require(!IsWindowEnabled(GetDlgItem(preview, 604)), "nothing to undo");
    MSG enter{GetDlgItem(preview, direction), WM_KEYDOWN, VK_RETURN};
    Require(session.Filter(enter) && IsDlgButtonChecked(preview, direction) == BST_CHECKED,
            "keyboard automatic scroll");
    enter.lParam = 1L << 30;
    Require(session.Filter(enter), "ignore repeated enter");
    Press(preview, 604);
    Require(IsDlgButtonChecked(preview, direction) == BST_CHECKED, "empty undo stopped automatic scrolling");
    if (cover)
    {
        auto block = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"",
                                    WS_POPUP | WS_VISIBLE | SS_BLACKRECT, area.left, area.top, Width, Height,
                                    nullptr, nullptr, wc.hInstance, nullptr);
        Wait([&] { return Status(preview, L"未找到"); }, "occlusion stop");
        DestroyWindow(block);
        Require(!page.wheels, "covered page scrolled");
        SendMessage(preview, WM_CLOSE, 0, 0);
        Require(!output, "cancel emitted result");
    }
    else
    {
        Wait([&] { return Status(preview, L"自动滚动已停止"); }, "automatic edge stop");
        Require(page.wheels == 6 && (horizontal ? page.x : page.y) == 120, "automatic wheel count");
        Require(IsDlgButtonChecked(preview, direction) == BST_UNCHECKED &&
                    !IsWindowEnabled(GetDlgItem(preview, opposite)) &&
                    IsWindowEnabled(GetDlgItem(preview, 604)),
                "axis lock and undo state");
        int advance = 120;
        if (!horizontal)
        {
            BYTE keys[256]{};
            Require(GetKeyboardState(keys) != FALSE, "read control state");
            auto previous = keys[VK_CONTROL];
            keys[VK_CONTROL] = 0x80;
            Require(SetKeyboardState(keys) != FALSE, "hold control");
            MSG undo{preview, WM_KEYDOWN, 'Z'};
            bool handled = session.Filter(undo);
            keys[VK_CONTROL] = previous;
            Require(SetKeyboardState(keys) && handled, "keyboard undo");
            Wait([&] { return Status(preview, L"240 × 240"); }, "undo last segment");
            Press(preview, 603);
            CheckSuggestedBounds(preview);
            page.y = 80;
            InvalidateRect(hwnd, nullptr, FALSE);
            Pump();
            for (int i = 0; i < 3; ++i)
                SendMessage(preview, WM_TIMER, 1, 0);
            Require(Status(preview, L"暂停") && IsDlgButtonChecked(preview, 603) == BST_CHECKED, "pause");
            Press(preview, 603);
            for (int i = 0; i < 3; ++i)
                SendMessage(preview, WM_TIMER, 1, 0);
            page.y = advance = 104;
            InvalidateRect(hwnd, nullptr, FALSE);
            Wait([&] { return Status(preview, L"240 × 264"); }, "manual resume");
        }
        Press(preview, 605);
        BITMAP bitmap{};
        auto expected = Pattern(Width + (horizontal ? advance : 0), Height + (horizontal ? 0 : advance));
        Require(GetObject(output.get(), sizeof(bitmap), &bitmap) && bitmap.bmBits &&
                    bitmap.bmWidth == expected.width && bitmap.bmHeight == expected.height,
                "output dimensions");
        Require(!memcmp(bitmap.bmBits, expected.pixels.data(), expected.pixels.size() * 4), "output pixels");
    }
    int wheels = page.wheels;
    Pump();
    Require(!session.Active() && !Find(kOutline) && !Find(kScroll) && wheels == page.wheels,
            "session cleanup");
    DestroyWindow(hwnd);
}
void AsyncScroll(bool fullScreen)
{
    MONITORINFO monitor{sizeof(monitor)};
    Require(GetMonitorInfo(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor) != FALSE, "monitor");
    auto bounds = monitor.rcMonitor;
    int width = fullScreen ? bounds.right - bounds.left : Width;
    int height = fullScreen ? bounds.bottom - bounds.top : Height;
    Page page;
    page.delayed = true;
    auto hwnd = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"VOFELO.Test.ScrollPage", L"",
                               WS_POPUP | WS_VISIBLE, bounds.left, bounds.top, width, height, nullptr,
                               nullptr, GetModuleHandle(nullptr), &page);
    Require(hwnd != nullptr, "loading page");
    auto area = Bounds(hwnd);
    auto initial = Pattern(width, height);
    Wait([&] { return screen_frames::Capture(area, false) == initial; }, "loading page baseline");
    long_capture::Session session;
    imaging::Bitmap output(nullptr, DeleteObject);
    Require(session.Start(area, Text, [&](imaging::Bitmap bitmap) { output = std::move(bitmap); }),
            "loading start");
    auto preview = Find(kScroll);
    Press(preview, 601);
    Press(preview, 601);
    SendMessage(preview, WM_TIMER, 1, 0);
    SendMessage(preview, WM_TIMER, 1, 0);
    Pump();
    Require(!page.wheels && Status(preview, L"向下或向右"), "toggle auto scroll off");
    Press(preview, 601);
    Wait([&] { return Status(preview, L"等待滚动"); }, "wait for stable content");
    Require(page.wheels == 1, "repeated wheel during load");
    Wait([&] { return page.wheels == 2; }, "resume when page is aligned");
    // Stop at once after the second wheel, before the next sampling interval.
    Require(page.y == 80, "delayed wheel count");
    UpdateWindow(hwnd);
    DwmFlush();
    Press(preview, 605);
    BITMAP bitmap{};
    auto expected = Pattern(width, height + 80);
    Require(output && GetObject(output.get(), sizeof(bitmap), &bitmap) && bitmap.bmBits &&
                bitmap.bmWidth == width && bitmap.bmHeight == height + 80,
            "final sample dimensions");
    Require(!memcmp(bitmap.bmBits, expected.pixels.data(), expected.pixels.size() * 4),
            "delayed output pixels");
    Pump();
    Require(!session.Active() && !Find(kOutline) && !Find(kScroll) && page.wheels == 2,
            "no input after finish");
    DestroyWindow(hwnd);
    std::printf("PASS delayed content, toggle, immediate finish %dx%d and %zu exact pixels\n", width,
                height + 80, expected.pixels.size());
}
void BrowserScroll(DWORD pid, const wchar_t* token)
{
    HWND browser = nullptr;
    Wait(
        [&] {
            HWND hwnd = nullptr;
            while ((hwnd = FindWindowEx(nullptr, hwnd, L"Chrome_WidgetWin_1", nullptr)))
            {
                DWORD owner = 0;
                GetWindowThreadProcessId(hwnd, &owner);
                if (owner == pid && IsWindowVisible(hwnd) && Status(hwnd, token))
                {
                    browser = hwnd;
                    return true;
                }
            }
            return false;
        },
        "isolated browser window");
    auto r = Bounds(browser);
    Require(r.right - r.left >= 420 && r.bottom - r.top >= 500, "browser viewport");
    POINT center{(r.left + r.right) / 2, (r.top + r.bottom) / 2 + 40};
    constexpr int width = 240, height = 300;
    RECT bounds{center.x - width / 2, center.y - height / 2, center.x + width / 2, center.y + height / 2};
    auto matches = [&](const uint32_t* data, int rows, uint32_t base) {
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < width; ++x)
                if (data[y * width + x] != ((base + x * 5249u + y * 48371u) & 0xffffff))
                    return false;
        return true;
    };
    uint32_t base = 0;
    Wait(
        [&] {
            if (GetAncestor(WindowFromPoint(center), GA_ROOT) != browser)
                return false;
            auto sample = screen_frames::Capture(bounds, false);
            if (sample.pixels.empty())
                return false;
            base = sample.pixels.front();
            return matches(sample.pixels.data(), height, base);
        },
        "synthetic browser pixels");
    long_capture::Session session;
    imaging::Bitmap output(nullptr, DeleteObject);
    Require(GetAncestor(WindowFromPoint(center), GA_ROOT) == browser &&
                session.Start(bounds, Text, [&](imaging::Bitmap bitmap) { output = std::move(bitmap); }),
            "browser start");
    auto preview = Find(kScroll);
    Press(preview, 601);
    Wait([&] { return Status(preview, L"等待滚动"); }, "browser loading");
    Wait([&] { return Status(preview, L"自动滚动已停止"); }, "browser edge");
    Press(preview, 605);
    BITMAP bitmap{};
    Require(output && GetObject(output.get(), sizeof(bitmap), &bitmap) && bitmap.bmBits &&
                bitmap.bmWidth == width && bitmap.bmHeight == height + 360,
            "browser dimensions");
    Require(matches(static_cast<const uint32_t*>(bitmap.bmBits), height + 360, base), "browser pixels");
    std::puts("PASS browser async placeholder, scroll to edge and 240x660 exact pixels");
}
void ScrollText()
{
    // Use Windows' own multiline edit control to process the wheel and render glyphs.
    UINT lines = 0;
    if (!SystemParametersInfo(SPI_GETWHEELSCROLLLINES, 0, &lines, 0) || !lines || lines > 8)
    {
        std::puts("SKIP multiline edit: wheel setting outside 1-8 lines");
        return;
    }
    auto module = GetModuleHandle(nullptr);
    auto parent = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE, 80,
                                 100, 420, 320, nullptr, nullptr, module, nullptr);
    auto edit = CreateWindow(L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | ES_READONLY | ES_MULTILINE | ES_AUTOHSCROLL | WS_VSCROLL,
                             0, 0, 420, 320, parent, nullptr, module, nullptr);
    Require(edit != nullptr, "multiline control");
    SendMessage(edit, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(ANSI_FIXED_FONT)), FALSE);
    auto dc = GetDC(edit);
    auto old = SelectObject(dc, GetStockObject(ANSI_FIXED_FONT));
    TEXTMETRIC metrics{};
    GetTextMetrics(dc, &metrics);
    SelectObject(dc, old);
    ReleaseDC(edit, dc);
    auto height = metrics.tmHeight;
    int visible = 320 / height;
    std::wstring text;
    for (int i = 0; i < visible + int(lines) * 3; ++i)
    {
        if (i)
            text += L"\r\n";
        for (int j = 0; j < 4; ++j)
            text += std::to_wstring((i * 71u + j * 47u) * 2654435761u);
    }
    SetWindowText(edit, text.c_str());
    SendMessage(edit, EM_SETSEL, 0, 0);
    SendMessage(edit, WM_VSCROLL, SB_TOP, 0);
    UpdateWindow(parent);
    UpdateWindow(edit);
    Pump();
    RECT bounds = Bounds(edit);
    RECT area{bounds.left + 8, bounds.top + 3, bounds.left + 280, bounds.bottom - height};
    Require(WindowFromPoint({area.left + 136, (area.top + area.bottom) / 2}) == edit, "edit target");
    long_capture::Session session;
    imaging::Bitmap output(nullptr, DeleteObject);
    Require(session.Start(area, Text, [&](imaging::Bitmap bitmap) { output = std::move(bitmap); }),
            "edit capture");
    auto preview = Find(kScroll);
    Press(preview, 601);
    Wait(
        [&] {
            return Status(preview, L"自动滚动已停止") || Status(preview, L"请滚回") ||
                   Status(preview, L"未找到");
        },
        "edit edge stop");
    auto moved = SendMessage(edit, EM_GETFIRSTVISIBLELINE, 0, 0);
    Press(preview, 605);
    BITMAP bitmap{};
    GetObject(output.get(), sizeof(bitmap), &bitmap);
    std::printf("Windows EDIT: %lld lines x %ld pixels, captured %ld -> %ld\n", static_cast<long long>(moved),
                height, area.bottom - area.top, bitmap.bmHeight);
    Require(moved > 0 && bitmap.bmHeight == area.bottom - area.top + moved * height,
            "native edit scroll height");
    DestroyWindow(parent);
}
void Crop(HWND window)
{
    auto canvas = GetDlgItem(window, 500);
    RECT r{};
    GetClientRect(canvas, &r);
    Press(window, 505);
    SendMessage(canvas, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(r.right / 3, r.bottom / 3));
    SendMessage(canvas, WM_LBUTTONUP, 0, MAKELPARAM(2 * r.right / 3, 2 * r.bottom / 3));
}
void CropMarks(int height)
{
    editor::Editor editor;
    auto document = std::make_shared<annotation::Document>(imaging::Image(Pattern(100, height).Bitmap()));
    auto scene = document->Current();
    auto mark = std::make_shared<annotation::Mark>();
    mark->tool = annotation::Tool::Cover;
    mark->points = {{6, 8}, {18, 20}};
    mark->color = RGB(237, 61, 14);
    scene.marks.push_back(mark);
    document->Commit(scene);
    Require(editor.Open(document, {Text, {}, {}, {}}), "crop editor");
    auto window = Find(L"VOFELO.Native.Editor"), canvas = GetDlgItem(window, 500);
    auto key = [&](UINT code) {
        MSG event{canvas, WM_KEYDOWN, code};
        Require(editor.Filter(event), "crop editor key");
    };
    auto map = [&](RECT workspace, POINT point) {
        RECT area{};
        GetClientRect(canvas, &area);
        int width = workspace.right - workspace.left, rows = workspace.bottom - workspace.top;
        double scale = std::min(double(area.right) / width, double(area.bottom) / rows);
        int w = int(width * scale), h = int(rows * scale);
        return POINT{(area.right - w) / 2 + MulDiv(point.x - workspace.left, w, width),
                     (area.bottom - h) / 2 + MulDiv(point.y - workspace.top, h, rows)};
    };
    auto drag = [&](RECT area, POINT start, POINT end) {
        auto a = map(area, start), b = map(area, end);
        SendMessage(canvas, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(a.x, a.y));
        SendMessage(canvas, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(b.x, b.y));
        SendMessage(canvas, WM_LBUTTONUP, 0, MAKELPARAM(b.x, b.y));
    };
    RECT full = document->Full(), expected{25, 25, 80, height - 20};
    Press(window, 505);
    Require(IsDlgButtonChecked(window, 505) == BST_CHECKED, "crop active state");
    key(VK_ESCAPE);
    Require(editor.Active() && IsDlgButtonChecked(window, 505) == BST_UNCHECKED, "escape before crop drag");
    Press(window, 505);
    drag(full, {25, 25}, {85, height - 15});
    key(VK_ESCAPE);
    Require(EqualRect(&document->Current().crop, &full), "cancel crop");
    Press(window, 505);
    drag(full, {25, 25}, {85, height - 15});
    drag(full, {85, height - 15}, {80, height - 20});
    Require(EqualRect(&document->Current().crop, &full), "crop applied early");
    if (height == 100)
        key(VK_RETURN);
    else
        Press(window, 505);
    Require(EqualRect(&document->Current().crop, &expected) &&
                IsDlgButtonChecked(window, 505) == BST_UNCHECKED,
            "crop apply by enter or second click");
    auto verify = [&](bool inside) {
        auto result = document->Render();
        BITMAP b{};
        Require(result && GetObject(result.get(), sizeof(b), &b) && b.bmWidth == 55 &&
                    b.bmHeight == height - 45,
                "export bounds");
        imaging::View dc(result.get());
        Require((GetPixel(dc.get(), 17, 17) == mark->color) == inside, "clipped annotation export");
    };
    verify(false);
    Press(window, 501);
    Require(EqualRect(&document->Current().crop, &full), "undo crop");
    Press(window, 509);
    Require(EqualRect(&document->Current().crop, &expected), "redo crop");
    UpdateWindow(canvas);
    RECT workspace{1, 3, 80, height - 20};
    auto pos = map(workspace, {12, 14});
    auto dc = GetDC(canvas);
    auto visible = GetPixel(dc, pos.x, pos.y);
    ReleaseDC(canvas, dc);
    Require(visible == mark->color, "outside mark not visible");
    drag(workspace, {12, 14}, {42, 42});
    Require(document->Current().marks.size() == 1 && document->Current().marks[0]->Bounds().left == 36,
            "outside mark not moved");
    verify(true);
    Press(window, 501);
    verify(false);
    Press(window, 509);
    verify(true);
    Press(window, 508);
    std::printf("PASS crop handles, cancel, confirm, outside mark, movement and clipped output 100x%d\n",
                height);
}
void History()
{
    history::Recent recent;
    editor::Editor editor;
    editor::Actions actions{Text, {}, [&](int step) { return recent.Browse(step); }, {}};
    auto document = recent.Push(imaging::Image(Pattern(Width, Height).Bitmap()));
    std::weak_ptr<annotation::Document> retained = document;
    Require(editor.Open(std::move(document), actions), "history editor");
    auto hwnd = Find(L"VOFELO.Native.Editor");
    Crop(hwnd);
    Press(hwnd, 516);
    Press(hwnd, 508);
    Require(!editor.Active() && !retained.expired(), "retained on close");
    Require(editor.Open(recent.Push(imaging::Image(Pattern(80, 60).Bitmap())), actions), "history reopen");
    hwnd = Find(L"VOFELO.Native.Editor");
    MSG key{hwnd, WM_KEYDOWN, VK_OEM_COMMA};
    Require(editor.Filter(key) && recent.Browse(0) == retained.lock() && !Status(hwnd, L"240 × 160"),
            "previous crop");
    Press(hwnd, 501);
    Require(Status(hwnd, L"240 × 160"), "undo after reopen");
    Press(hwnd, 509);
    Require(!Status(hwnd, L"240 × 160"), "redo after reopen");
    key.wParam = VK_OEM_PERIOD;
    Require(editor.Filter(key) && Status(hwnd, L"80 × 60"), "next document");
    recent.Enable(false);
    Require(retained.expired() && !recent.Browse(0) && editor.Active(), "clear while editing");
}
struct PopupProbe
{
    HWND owner;
    bool opacity;
    ULONGLONG deadline;
    bool opened = false;
    bool submenu = false;
    POINT saved{}, hover{};
    bool moved = false;
    static inline PopupProbe* current = nullptr;
    static void CALLBACK Observe(HWND, UINT, UINT_PTR, DWORD)
    {
        auto probe = current;
        if (!probe)
            return;
        GUITHREADINFO state{sizeof(state)};
        if (GetTickCount64() >= probe->deadline)
        {
            EndMenu();
            return;
        }
        if (!GetGUIThreadInfo(GetCurrentThreadId(), &state) || state.hwndMenuOwner != probe->owner ||
            !(state.flags & GUI_POPUPMENUMODE))
            return;
        int visible = 0;
        HWND menu = nullptr, popup = nullptr;
        while ((menu = FindWindowEx(nullptr, menu, L"#32768", nullptr)))
            if (IsWindowVisible(menu) && GetWindowThreadProcessId(menu, nullptr) == GetCurrentThreadId())
            {
                popup = menu;
                ++visible;
            }
        if (!visible)
            return;
        if (probe->opacity && !probe->opened)
        {
            // Seven equally sized menu rows. Hover over the penultimate row without clicking.
            RECT bounds{};
            if (!GetWindowRect(popup, &bounds) || !GetCursorPos(&probe->saved))
                return;
            probe->hover = {(bounds.left + bounds.right) / 2,
                            bounds.top + MulDiv(bounds.bottom - bounds.top, 11, 14)};
            if (WindowFromPoint(probe->hover) != popup)
                return;
            probe->moved = SetCursorPos(probe->hover.x, probe->hover.y) != FALSE;
        }
        probe->opened = true;
        if (visible > 1)
            probe->submenu = true;
        if (!probe->opacity || probe->submenu)
            EndMenu();
    }
    static void Verify(HWND window, int command)
    {
        PopupProbe probe{window, !command, GetTickCount64() + 2500};
        auto timer = SetTimer(nullptr, 0, 60, Observe);
        Require(timer != 0, "popup timer");
        current = &probe;
        if (command == -1)
            SendMessage(window, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(window), -1);
        else if (command)
            Press(window, command);
        else
            SendMessage(window, WM_RBUTTONUP, 0, 0);
        current = nullptr;
        KillTimer(nullptr, timer);
        POINT now{};
        if (probe.moved && GetCursorPos(&now) && now.x == probe.hover.x && now.y == probe.hover.y)
            SetCursorPos(probe.saved.x, probe.saved.y);
        Require(probe.opened && IsWindowVisible(window), "menu dismissal lost owner");
        Require(!probe.opacity || probe.submenu, "opacity submenu did not open");
        GUITHREADINFO state{sizeof(state)};
        Require(GetGUIThreadInfo(GetCurrentThreadId(), &state) && !(state.flags & GUI_INMENUMODE),
                "menu remained active");
    }
};
void Properties(HWND main, editor::Editor& editor)
{
    auto canvas = GetDlgItem(main, 500);
    auto open = [&](int command) {
        Press(main, command);
        Pump();
        auto popup = Find(L"VOFELO.Native.Editor.Properties");
        Require(popup && IsWindowVisible(popup) && GetWindow(popup, GW_OWNER) == main, "properties owner");
        return popup;
    };
    SetWindowPos(main, HWND_TOPMOST, 35, 50, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    SetActiveWindow(main);
    Pump();
    auto popup = open(511);
    auto button = GetDlgItem(popup, 902);
    auto r = Bounds(button);
    POINT hover{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    struct Restore
    {
        POINT p{};
        Restore()
        {
            Require(GetCursorPos(&p) != FALSE, "pointer");
        }
        ~Restore()
        {
            SetCursorPos(p.x, p.y);
        }
    } restore;
    Require(WindowFromPoint(hover) == button && SetCursorPos(hover.x, hover.y), "hover target");
    auto tip = Find(L"tooltips_class32");
    Require(tip && GetWindow(tip, GW_OWNER) == popup, "no palette tooltip");
    Require(SendMessage(tip, TTM_GETTOOLCOUNT, 0, 0) == 11, "missing tooltip targets");
    Wait([&] { return IsWindowVisible(tip) != FALSE; }, "popup tooltip");
    ShowWindow(button, SW_HIDE);
    Require(!IsWindowVisible(tip), "hidden target retained tooltip");
    ShowWindow(button, SW_SHOWNA);
    SetCursorPos(hover.x, hover.y + 40);
    Pump();
    SetCursorPos(hover.x, hover.y);
    Wait([&] { return IsWindowVisible(tip); }, "tooltip reopen");
    ShowWindow(popup, SW_HIDE);
    Require(!IsWindowVisible(tip), "hidden popup retained tooltip");
    ShowWindow(popup, SW_SHOWNOACTIVATE);
    SetCursorPos(hover.x, hover.y + 40);
    Pump();
    SetCursorPos(hover.x, hover.y);
    Wait([&] { return IsWindowVisible(tip); }, "tooltip after host restore");
    SendMessage(button, BM_CLICK, 0, 0);
    Require(!IsWindow(popup) && !IsWindow(tip) && Status(main, L"矩形"), "popup dismissal");
    popup = open(513);
    RECT size{};
    GetClientRect(canvas, &size);
    int x = size.right / 2, y = size.bottom / 2;
    SendMessage(canvas, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
    SendMessage(canvas, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x + 20, y + 20));
    Require(IsWindowVisible(popup) && GetCapture() == canvas, "properties while drawing");
    SendMessage(canvas, WM_LBUTTONUP, 0, MAKELPARAM(x + 30, y + 30));
    Require(IsWindowVisible(popup), "properties after drawing");
    SetWindowPos(main, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    auto other = CreateWindow(L"STATIC", L"", WS_POPUP | WS_VISIBLE, 20, 20, 100, 100, nullptr, nullptr,
                              GetModuleHandle(nullptr), nullptr);
    Require(other != nullptr, "test window");
    SetActiveWindow(other);
    Pump();
    Require(!IsWindow(popup) && IsWindowVisible(main), "deactivate retained properties");
    DestroyWindow(other);
    SetActiveWindow(main);
    popup = open(511);
    ShowWindow(main, SW_HIDE);
    Require(!IsWindow(popup), "hidden owner retained properties");
    ShowWindow(main, SW_SHOW);
    popup = open(513);
    ShowWindow(main, SW_MINIMIZE);
    Require(!IsWindow(popup), "minimized owner retained properties");
    ShowWindow(main, SW_RESTORE);
    popup = open(511);
    MSG right{canvas, WM_KEYDOWN, VK_RIGHT}, enter{canvas, WM_KEYDOWN, VK_RETURN};
    Require(editor.Filter(right) && editor.Filter(enter) && !IsWindow(popup) && Status(main, L"椭圆"),
            "keyboard selection");
    std::puts("PASS hover, hide, reopen, click, drawing, deactivate, minimize and keyboard properties");
}
void Pins()
{
    pin::Windows pins;
    editor::Editor original;
    auto sample = imaging::Image(Pattern(Width, Height).Bitmap());
    Require(original.Open(std::make_shared<annotation::Document>(sample), {Text, {}, {}, {}}),
            "original editor");
    auto main = Find(L"VOFELO.Native.Editor");
    Properties(main, original);
    Require(pins.Open(sample, Text, {}), "pin open");
    auto pin = Find(L"VOFELO.Native.Pin");
    auto shadow = Find(L"STATIC");
    Require(pin && shadow && IsWindowVisible(shadow), "shadow");
    PopupProbe::Verify(pin, 0);
    PopupProbe::Verify(pin, -1);
    Require(IsWindowVisible(shadow) && original.Active(), "menu lost pin shadow or editor");
    std::puts("PASS editor tool and width menus reopen, opacity submenu closes without losing pin");
    Press(pin, 3);
    Require(!IsWindowVisible(shadow), "shadow off");
    Press(pin, 3);
    Press(pin, 50);
    Press(pin, 6);
    Require(!(GetWindowLongPtr(pin, GWL_EXSTYLE) & WS_EX_TOPMOST), "topmost off");
    Press(pin, 6);
    Require(GetWindowLongPtr(pin, GWL_EXSTYLE) & WS_EX_TOPMOST, "topmost on");
    for (int pass = 0; pass < 3; ++pass)
    {
        Press(pin, 1);
        auto editor = Find(L"VOFELO.Native.Editor", main);
        Require(editor && !IsWindowVisible(pin) && !IsWindowVisible(shadow), "separate editor");
        auto canvas = GetDlgItem(editor, 500);
        if (pass != 2)
        {
            Crop(editor);
            Press(editor, pass == 0 ? 508 : 510);
        }
        else
        {
            MSG esc{canvas, WM_KEYDOWN, VK_ESCAPE};
            Require(pins.Filter(esc), "pin Escape");
        }
        auto rect = Bounds(pin);
        BYTE alpha = 0;
        GetLayeredWindowAttributes(pin, nullptr, &alpha, nullptr);
        Require(original.Active() && IsWindowVisible(pin) && IsWindowVisible(shadow) && !IsWindow(editor) &&
                    alpha == 127,
                "pin restore");
        Require(pass == 0 ? rect.right - rect.left == Width : rect.right - rect.left < Width,
                "crop writeback");
    }
    Press(main, 511);
    auto popup = Find(L"VOFELO.Native.Editor.Properties");
    DestroyWindow(main);
    Require(popup && !IsWindow(popup), "closed editor retained properties");
    DestroyWindow(pin);
    Require(!IsWindow(shadow), "shadow cleanup");
    Require(pins.Open(imaging::Image(Pattern(160, 6000).Bitmap()), Text, {}), "long pin");
    pin = Find(L"VOFELO.Native.Pin");
    Press(pin, 2);
    auto rect = Bounds(pin);
    Require(rect.bottom - rect.top == 6000, "restore oversized height");
    SendMessage(pin, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 3000));
    SendMessage(pin, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(50, 500));
    SendMessage(pin, WM_LBUTTONUP, 0, MAKELPARAM(50, 3000));
    Require(Bounds(pin).top == rect.top - 2500 && GetCapture() != pin, "drag beyond monitor");
}
} // namespace
int wmain(int argc, wchar_t** argv)
{
    try
    {
        InitCommonControls();
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if (argc == 4 && std::wstring_view(argv[1]) == L"--browser")
        {
            auto pid = wcstoul(argv[2], nullptr, 10);
            Require(pid && std::wstring_view(argv[3]).starts_with(L"vofelo-"), "fixture arguments");
            BrowserScroll(pid, argv[3]);
            return 0;
        }
        CropMarks(100);
        CropMarks(360);
        History();
        std::puts("PASS history crop, reopen, previous/next, undo/redo, clear while editing");
        Pins();
        Require(!Find(L"VOFELO.Native.Pin") && !Find(L"VOFELO.Native.Editor"), "pin cleanup");
        std::puts("PASS pin independent edit/cancel/crop/Escape, shadow, topmost, opacity, oversized drag");
        Scroll(false, false);
        Scroll(true, false);
        Scroll(false, true);
        AsyncScroll(false);
        AsyncScroll(true);
        ScrollText();
        std::puts(
            "PASS outline, automatic down/right, edge stop, pause, undo, resume, pixels, occlusion, cleanup");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL %s\n", e.what());
        return 1;
    }
}
