#include <windows.h>
#include <ole2.h>
#include <dwmapi.h>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
#include <memory>

namespace
{
DWORD app;
constexpr wchar_t kSample[] = L"VOFELO test";
constexpr int kWidth = 96, kHeight = 64;
constexpr COLORREF kColor = RGB(32, 143, 181);
constexpr COLORREF kLower = RGB(207, 96, 40);
LRESULT CALLBACK FixtureProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg != WM_PAINT)
        return DefWindowProc(hwnd, msg, w, l);
    PAINTSTRUCT paint{};
    auto dc = BeginPaint(hwnd, &paint);
    RECT lower{24, 24 + kHeight / 2, 24 + kWidth, 24 + kHeight};
    auto brush = CreateSolidBrush(kLower);
    FillRect(dc, &lower, brush);
    DeleteObject(brush);
    RECT line{24, 104, 664, 234};
    FillRect(dc, &line, GetSysColorBrush(COLOR_WINDOW));
    auto font = CreateFont(-76, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Arial");
    auto previous = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    DrawText(dc, L"HELLO 2026", -1, &line, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    SelectObject(dc, previous);
    DeleteObject(font);
    EndPaint(hwnd, &paint);
    return 0;
}
void Check(bool ok, const char* reason)
{
    if (!ok)
        throw std::runtime_error(reason);
}
DWORD Owner(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}
template <typename Ready> void Wait(Ready ready, const char* failure, DWORD timeout = 5000)
{
    auto end = GetTickCount64() + timeout;
    do
    {
        MSG msg{};
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        if (ready())
            return;
        Sleep(12);
    } while (GetTickCount64() < end);
    throw std::runtime_error(failure);
}
HWND Find(const wchar_t* cls, int control = 0)
{
    HWND h = nullptr;
    while ((h = FindWindowEx(nullptr, h, cls, nullptr)) != nullptr)
        if (Owner(h) == app && IsWindowVisible(h) && (!control || GetDlgItem(h, control)))
            return h;
    return nullptr;
}
LRESULT Send(HWND h, UINT msg, WPARAM w = 0, LPARAM l = 0)
{
    Check(h && Owner(h) == app, "wrong message target");
    DWORD_PTR result = 0;
    if (!SendMessageTimeout(h, msg, w, l, SMTO_ABORTIFHUNG, 5000, &result))
    {
        auto error = GetLastError();
        std::fprintf(stderr, "message %u control %d error %lu, warning=%d\n", msg, GetDlgCtrlID(h), error,
                     Find(L"#32770", IDOK) != nullptr);
        throw std::runtime_error("test window not responding");
    }
    return LRESULT(result);
}
std::wstring Text(HWND h, int id)
{
    wchar_t buffer[128]{};
    Send(GetDlgItem(h, id), WM_GETTEXT, 128, reinterpret_cast<LPARAM>(buffer));
    return buffer;
}
void Idle()
{
    for (int key : {VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN, VK_SHIFT, VK_LBUTTON, VK_RBUTTON})
        Check(GetAsyncKeyState(key) >= 0, "keyboard or mouse in use");
}
struct Pointer
{
    POINT before{}, last{};
    Pointer()
    {
        Check(GetCursorPos(&before) != FALSE, "cursor");
        last = before;
    }
    void Move(POINT to)
    {
        POINT p{};
        Check(GetCursorPos(&p) && p.x == last.x && p.y == last.y && SetCursorPos(to.x, to.y),
              "pointer moved");
        last = to;
    }
    ~Pointer()
    {
        POINT p{};
        if (GetCursorPos(&p) && p.x == last.x && p.y == last.y)
            SetCursorPos(before.x, before.y);
    }
};
void Activate(HWND window, HWND target, Pointer& cursor)
{
    Check(Owner(window) == app || Owner(window) == GetCurrentProcessId(), "unknown window");
    SetForegroundWindow(window);
    if (GetForegroundWindow() != window)
    {
        RECT r{};
        Wait(
            [&] {
                return IsWindowVisible(target) && IsWindowEnabled(target) && GetWindowRect(target, &r) &&
                       !IsRectEmpty(&r);
            },
            "target bounds");
        auto flags = SWP_NOSIZE | SWP_NOACTIVATE;
        if (Owner(window) == GetCurrentProcessId())
            flags |= SWP_NOMOVE;
        Check(SetWindowPos(window, HWND_TOPMOST, 30, 50, 0, 0, flags) != FALSE, "placing fixture");
        DwmFlush();
        Sleep(250);
        if (GetForegroundWindow() == window)
            return;
        Check(GetWindowRect(target, &r) != FALSE, "recheck target bounds");
        POINT p{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        cursor.Move(p);
        Idle();
        POINT actual{};
        Check(GetCursorPos(&actual) && actual.x == p.x && actual.y == p.y, "pointer position");
        Check(WindowFromPoint(p) == target, "target covered");
        INPUT click[2]{};
        click[0].type = click[1].type = INPUT_MOUSE;
        click[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        click[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        Check(SendInput(2, click, sizeof(INPUT)) == 2, "activate test control");
    }
    Wait([&] { return GetForegroundWindow() == window; }, "foreground");
}
void Shortcut(HWND window, HWND field, WORD key)
{
    Idle();
    GUITHREADINFO info{sizeof(info)};
    Check(GetForegroundWindow() == window &&
              GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &info) && info.hwndFocus == field &&
              (Owner(window) == app || Owner(window) == GetCurrentProcessId()),
          "keyboard focus changed");
    INPUT input[4]{};
    for (auto& i : input)
        i.type = INPUT_KEYBOARD;
    input[0].ki.wVk = input[3].ki.wVk = VK_CONTROL;
    input[1].ki.wVk = input[2].ki.wVk = key;
    input[2].ki.dwFlags = input[3].ki.dwFlags = KEYEVENTF_KEYUP;
    Check(SendInput(4, input, sizeof(INPUT)) == 4, "shortcut injection failed");
}
struct Clipboard
{
    explicit Clipboard(HWND h)
    {
        for (int i = 0; i < 50; ++i)
        {
            if (OpenClipboard(h))
                return;
            Sleep(15);
        }
        throw std::runtime_error("clipboard busy");
    }
    ~Clipboard()
    {
        CloseClipboard();
    }
};
struct Backup
{
    HWND owner;
    using Data = std::unique_ptr<void, decltype(&GlobalFree)>;
    std::vector<std::pair<UINT, Data>> formats;
    DWORD sequence = 0;
    DWORD lastImage = 0;
    explicit Backup(HWND h) : owner(h)
    {
        Clipboard open(owner);
        for (UINT id = EnumClipboardFormats(0); id; id = EnumClipboardFormats(id))
        {
            // Bitmap handles can be regenerated by Windows from the preserved DIBs.
            if (id == CF_BITMAP && IsClipboardFormatAvailable(CF_DIB))
                continue;
            if (id >= 0xc000)
            {
                wchar_t name[128]{};
                GetClipboardFormatName(id, name, 128);
                auto format = std::wstring_view(name);
                if (format == L"DataObject" || format == L"Ole Private Data" ||
                    format == L"ClipboardHistoryItemId")
                    continue;
                if (format == L"ExcludeClipboardContentFromMonitorProcessing")
                {
                    Data marker(GlobalAlloc(GHND, sizeof(DWORD)), GlobalFree);
                    Check(marker != nullptr, "clipboard history flag");
                    formats.emplace_back(id, std::move(marker));
                    continue;
                }
                // Keep managed text and browser metadata opaque. Never deserialize or log them.
                Check(format == L"HTML Format" || format == L"Rich Text Format" || format == L"PNG" ||
                          format == L"Chromium internal source RFH token" ||
                          format == L"Chromium internal source URL" || format == L"System.String",
                      "unsupported registered clipboard format");
            }
            else
                Check(id == CF_UNICODETEXT || id == CF_TEXT || id == CF_OEMTEXT || id == CF_LOCALE ||
                          id == CF_DIB || id == CF_DIBV5,
                      "unsupported clipboard format");
            auto handle = GetClipboardData(id);
            Check(handle && GlobalSize(handle) > 0, "clipboard data unavailable");
            Data copy(OleDuplicateData(handle, CLIPFORMAT(id), GMEM_MOVEABLE), GlobalFree);
            Check(copy != nullptr, "clipboard backup");
            formats.emplace_back(id, std::move(copy));
        }
        Check(!formats.empty() || !CountClipboardFormats(), "no restorable clipboard data");
        sequence = GetClipboardSequenceNumber();
    }
    void Unchanged() const
    {
        Check(GetClipboardSequenceNumber() == sequence, "clipboard was changed externally");
    }
    void Restore()
    {
        Clipboard open(owner);
        if (sequence == GetClipboardSequenceNumber())
            return;
        auto h = GetClipboardOwner();
        if (h && Owner(h) != app && Owner(h) != GetCurrentProcessId())
            throw std::runtime_error("external clipboard change preserved");
        bool ours = false;
        if (IsClipboardFormatAvailable(CF_UNICODETEXT))
        {
            auto data = GetClipboardData(CF_UNICODETEXT);
            auto p = data ? static_cast<const wchar_t*>(GlobalLock(data)) : nullptr;
            if (p)
            {
                constexpr wchar_t translated[] = L"VOFELO test!";
                ours = (GlobalSize(data) >= sizeof(kSample) && !memcmp(p, kSample, sizeof(kSample))) ||
                       (GlobalSize(data) >= sizeof(translated) && !memcmp(p, translated, sizeof(translated)));
                GlobalUnlock(data);
            }
        }
        else if (auto bitmap = GetClipboardData(CF_BITMAP))
        {
            BITMAP b{};
            ours = GetObject(bitmap, sizeof(b), &b) && b.bmWidth == kWidth && b.bmHeight == kHeight;
        }
        // A failed bitmap transfer can leave an advertised format with an invalid handle.
        // Restore only when a controlled write still owns this exact clipboard generation.
        ours |= lastImage && lastImage == GetClipboardSequenceNumber() &&
                (Owner(h) == app ||
                 (!h && IsClipboardFormatAvailable(CF_BITMAP) && !GetClipboardData(CF_BITMAP)));
        Check(ours, "unexpected clipboard data preserved");
        std::vector<std::pair<UINT, Data>> copies;
        for (auto& [id, handle] : formats)
        {
            Data copy(OleDuplicateData(handle.get(), CLIPFORMAT(id), GMEM_MOVEABLE), GlobalFree);
            Check(copy != nullptr, "clipboard restore preparation");
            copies.emplace_back(id, std::move(copy));
        }
        Check(EmptyClipboard() != FALSE, "cannot restore clipboard");
        bool valid = true;
        for (auto& [id, handle] : copies)
        {
            if (SetClipboardData(id, handle.get()))
                handle.release();
            else
                valid = false;
        }
        for (auto& [id, expected] : formats)
        {
            auto actual = GetClipboardData(id);
            auto a = actual ? GlobalLock(actual) : nullptr;
            auto b = GlobalLock(expected.get());
            auto size = GlobalSize(expected.get());
            valid &= a && b && GlobalSize(actual) >= size && memcmp(a, b, size) == 0;
            if (a)
                GlobalUnlock(actual);
            if (b)
                GlobalUnlock(expected.get());
        }
        Check(valid, "clipboard restore verification");
        std::puts("PASS clipboard data restored and compared byte-for-byte");
    }
};
void CheckDelay(HWND dialog)
{
    auto picker = GetDlgItem(dialog, 341);
    Check(Send(picker, CB_GETCOUNT) == 3 && Send(picker, CB_GETCURSEL) == 0, "delay defaults");
    COMBOBOXINFO info{sizeof(info)};
    Check(GetComboBoxInfo(picker, &info) != FALSE, "delay bounds");
    int index = 0;
    for (auto seconds : {3, 5, 10})
    {
        Check(Send(picker, CB_SETCURSEL, index) == index, "delay selection");
        auto label = Text(dialog, 341);
        Check(label == std::to_wstring(seconds) + L" 秒", "delay text");
        auto dc = GetDC(picker);
        auto old = SelectObject(dc, reinterpret_cast<HFONT>(Send(picker, WM_GETFONT)));
        SIZE size{};
        auto measured = GetTextExtentPoint32(dc, label.c_str(), static_cast<int>(label.size()), &size);
        if (old)
            SelectObject(dc, old);
        ReleaseDC(picker, dc);
        Check(measured && size.cx <= info.rcItem.right - info.rcItem.left &&
                  size.cy <= info.rcItem.bottom - info.rcItem.top,
              "delay label clipped");
        ++index;
    }
    Send(picker, CB_SETCURSEL, 0);
    std::puts("PASS 3/5/10 second delay labels and selection bounds");
}
void Duplicate(HWND dialog, Pointer& cursor, bool alternate = false)
{
    auto expected = alternate ? L"Ctrl+F21" : L"Ctrl+D1";
    Check(Text(dialog, 320) == expected, "unexpected registered capture key");
    if (alternate)
        for (int i = 0; i < 4; ++i)
            Check(!IsWindowVisible(GetDlgItem(dialog, 330 + i)), "alternate shortcut occupied");
    auto edit = GetDlgItem(dialog, 322);
    Check(IsWindowEnabled(edit) && !IsWindowVisible(GetDlgItem(dialog, 330)) &&
              !IsWindowVisible(GetDlgItem(dialog, 331)),
          "test hotkeys unavailable");
    Activate(dialog, edit, cursor);
    CheckDelay(dialog);
    Send(dialog, WM_NEXTDLGCTL, WPARAM(edit), TRUE);
    Shortcut(dialog, edit, alternate ? VK_F21 : '1');
    Wait([&] { return Text(dialog, 322) == expected; }, "duplicate recording");
    Check(!Find(L"VOFELO.Native.Selection"), "capture fired while recording");
    Send(GetDlgItem(dialog, IDOK), BM_CLICK);
    Check(IsWindowVisible(GetDlgItem(dialog, 332)) && !IsWindowVisible(GetDlgItem(dialog, 330)),
          "wrong conflict field");
    auto warning = GetDlgItem(dialog, 332);
    RECT r{};
    Check(GetWindowRect(warning, &r) != FALSE, "warning bounds");
    POINT hover{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    Check(WindowFromPoint(hover) == warning, "warning covered");
    cursor.Move(hover);
    Wait([&] { return Find(L"tooltips_class32") != nullptr; }, "missing conflict tooltip");
    Send(GetDlgItem(dialog, 302), BM_CLICK);
    Check(!Find(L"tooltips_class32"), "hidden warning retained tooltip");
    cursor.Move({hover.x - 55, hover.y});
    Send(GetDlgItem(dialog, 301), BM_CLICK);
    cursor.Move(hover);
    Wait([&] { return Find(L"tooltips_class32") != nullptr; }, "conflict tooltip did not reopen");
    Send(GetDlgItem(dialog, 332), BM_CLICK);
    Check(Text(dialog, 304).contains(expected), "missing shortcut in conflict message");
    Send(GetDlgItem(dialog, 342), BM_CLICK);
    Check(!Find(L"tooltips_class32"), "reset retained tooltip");
    std::puts("PASS conflict tooltip hides on page change, reopens and clears on reset");
    Send(GetDlgItem(dialog, 302), BM_CLICK);
    Send(GetDlgItem(dialog, 301), BM_CLICK);
    Check(!IsWindowVisible(GetDlgItem(dialog, 332)) && Text(dialog, 304).empty(),
          "old conflict returned on page change");
    // Do not register default combinations while another edition is running.
    if (!alternate)
        Send(GetDlgItem(dialog, IDOK), BM_CLICK);
    Check(!IsWindowVisible(GetDlgItem(dialog, 332)) && Text(dialog, 322) == L"Ctrl+D3", "default reset");
    Send(dialog, WM_CLOSE);
    std::puts(alternate
                  ? "PASS registered Ctrl+F21 recorded in OCR, no capture, conflict displayed and cleared"
                  : "PASS registered Ctrl+1 recorded in OCR, no capture, conflict displayed and cleared");
}
DWORD VerifyPixels(HWND panel)
{
    DWORD imageSequence = 0;
    {
        Clipboard open(panel);
        auto bitmap = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
        BITMAP b{};
        Check(bitmap && GetObject(bitmap, sizeof(b), &b) && b.bmWidth == kWidth && b.bmHeight == kHeight,
              "clipboard size");
        auto dc = CreateCompatibleDC(nullptr);
        auto old = SelectObject(dc, bitmap);
        bool matches = old != nullptr;
        for (int y = 0; matches && y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x)
                if (GetPixel(dc, x, y) != (y < kHeight / 2 ? kColor : kLower))
                {
                    matches = false;
                    break;
                }
        SelectObject(dc, old);
        DeleteDC(dc);
        Check(matches, "clipboard pixels");
        imageSequence = GetClipboardSequenceNumber();
    }

    return imageSequence;
}
void ClickButton(HWND button, Pointer& cursor, HWND active = nullptr);
void Exercise(HWND panel, HWND edit, Pointer& cursor, Backup& saved, HWND isolatedHost)
{
    ShowWindow(panel, SW_SHOW);
    if (!isolatedHost)
    {
        Activate(panel, edit, cursor);
        SetFocus(edit);
    }
    UpdateWindow(panel);
    DwmFlush();
    POINT p{24, 24};
    ClientToScreen(panel, &p);
    POINT opposite{p.x + kWidth - 1, p.y + kHeight - 1};
    Check(WindowFromPoint(p) == panel && WindowFromPoint(opposite) == panel, "fixture obscured");
    auto beginCapture = [&] {
        if (isolatedHost)
            Send(isolatedHost, WM_COMMAND, 2);
        else
            Shortcut(panel, edit, '1');
    };
    if (!isolatedHost)
        cursor.Move({p.x + 160, p.y + 120});
    saved.Unchanged();
    beginCapture();
    HWND overlay = nullptr;
    Wait([&] { return (overlay = Find(L"VOFELO.Native.Selection")) != nullptr; },
         "capture after leaving shortcut field");
    ScreenToClient(overlay, &p);
    Send(overlay, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(p.x, p.y));
    Send(overlay, WM_LBUTTONUP, 0, MAKELPARAM(p.x + kWidth, p.y + kHeight));
    auto copy = GetDlgItem(overlay, 802);
    Check(IsWindowVisible(copy) != FALSE, "copy button");
    saved.Unchanged();
    if (isolatedHost)
        Send(copy, BM_CLICK);
    else
        Shortcut(overlay, overlay, 'C');
    Wait([&] { return !IsWindow(overlay); }, "copy did not close the selection");
    saved.lastImage = GetClipboardSequenceNumber();
    DWORD imageSequence = VerifyPixels(panel);
    std::puts(isolatedHost ? "PASS toolbar selection pixels" : "PASS Ctrl+C selection pixels");
    if (!isolatedHost)
    {
        Activate(panel, edit, cursor);
        SetFocus(edit);
    }
    beginCapture();
    Wait([&] { return (overlay = Find(L"VOFELO.Native.Selection")) != nullptr; }, "history selection");
    Send(overlay, WM_KEYDOWN, VK_OEM_COMMA);
    HWND history = nullptr;
    Wait([&] { return (history = Find(L"VOFELO.Native.Editor", 502)) != nullptr; }, "reopen direct copy");
    Check(GetClipboardSequenceNumber() == imageSequence, "opening history changed clipboard");
    Send(GetDlgItem(history, 502), BM_CLICK);
    saved.lastImage = GetClipboardSequenceNumber();
    Check(saved.lastImage != imageSequence, "history copy did not update clipboard");
    imageSequence = VerifyPixels(panel);
    Send(history, WM_CLOSE);
    std::puts("PASS direct selection copy reopens from session history with identical pixels");
    if (isolatedHost)
        return;
    Activate(panel, edit, cursor);
    SetFocus(edit);
    Shortcut(panel, edit, '1');
    Wait([&] { return (overlay = Find(L"VOFELO.Native.Selection")) != nullptr; }, "editor capture");
    Send(overlay, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(p.x, p.y));
    Send(overlay, WM_LBUTTONUP, 0, MAKELPARAM(p.x + kWidth, p.y + kHeight));
    Check(PostMessage(overlay, WM_COMMAND, 801, 0) != FALSE, "open editor");
    HWND editor = nullptr;
    Wait([&] { return (editor = Find(L"VOFELO.Native.Editor", 500)) != nullptr; }, "in-place editor");
    auto verifyCopy = [&](HWND target, UINT msg, WPARAM command = 0) {
        Check(imageSequence == GetClipboardSequenceNumber(), "clipboard externally modified");
        Check(Owner(target) == app && PostMessage(target, msg, command, 0), "queue copy");
        Wait([&] { return GetClipboardSequenceNumber() != imageSequence; }, "image clipboard unchanged");
        saved.lastImage = GetClipboardSequenceNumber();
        auto updated = VerifyPixels(panel);
        Check(updated != imageSequence, "image copy did not update clipboard");
        imageSequence = updated;
    };
    HWND bar = nullptr;
    Wait([&] { return (bar = Find(L"STATIC", 501)) != nullptr; }, "selection toolbar");
    auto canvas = GetDlgItem(editor, 500);
    RECT original{};
    POINT expected{24, 24};
    ClientToScreen(panel, &expected);
    Check(bar && GetWindow(bar, GW_OWNER) == editor && GetWindowRect(canvas, &original) &&
              original.left == expected.x && original.top == expected.y &&
              original.right == expected.x + kWidth && original.bottom == expected.y + kHeight,
          "inline crop position");
    auto draw = [&](HWND target) {
        Send(target, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 20));
        Send(target, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(42, 32));
        Send(target, WM_LBUTTONUP, 0, MAKELPARAM(64, 45));
    };
    Wait([&] { return GetForegroundWindow() == editor; }, "inline editor activation");
    ClickButton(GetDlgItem(bar, 511), cursor, editor);
    HWND popup = nullptr;
    Wait([&] { return (popup = Find(L"VOFELO.Native.Editor.Properties")) != nullptr; }, "shape panel click");
    Check(GetWindow(popup, GW_OWNER) == editor, "wrong property owner");
    ClickButton(GetDlgItem(bar, 511), cursor, editor);
    Wait([&] { return !Find(L"VOFELO.Native.Editor.Properties"); }, "shape toggle");
    ClickButton(GetDlgItem(bar, 511), cursor, editor);
    Wait([&] { return (popup = Find(L"VOFELO.Native.Editor.Properties")) != nullptr; }, "shape reopen");
    ClickButton(GetDlgItem(popup, 902), cursor, editor);
    Wait([&] { return !IsWindow(popup); }, "shape choice");
    draw(canvas);
    Send(GetDlgItem(bar, 501), BM_CLICK);
    verifyCopy(GetDlgItem(bar, 502), BM_CLICK);
    Wait([&] { return !IsWindow(editor) && !IsWindow(bar); }, "inline toolbar cleanup");
    std::puts("PASS in-place selection, mouse shape toggle, draw, undo, copy exact pixels and close");
    Activate(panel, edit, cursor);
    SetFocus(edit);
    Shortcut(panel, edit, '1');
    Wait([&] { return (overlay = Find(L"VOFELO.Native.Selection")) != nullptr; }, "separate editor capture");
    Send(overlay, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(p.x, p.y));
    Send(overlay, WM_LBUTTONUP, 0, MAKELPARAM(p.x + kWidth, p.y + kHeight));
    Send(overlay, WM_KEYDOWN, VK_RETURN);
    Wait([&] { return (editor = Find(L"VOFELO.Native.Editor", 502)) != nullptr; }, "separate editor");
    verifyCopy(GetDlgItem(editor, 502), BM_CLICK);
    std::puts("PASS editor pixels");
    Check(PostMessage(editor, WM_COMMAND, 510, 0) != FALSE, "pin");
    HWND pin = nullptr;
    Wait([&] { return (pin = Find(L"VOFELO.Native.Pin")) != nullptr; }, "pin window");
    verifyCopy(pin, WM_COMMAND, 5);
    RECT pinRect{}, edited{};
    Check(GetWindowRect(pin, &pinRect) != FALSE, "pin position");
    Send(pin, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(12, 12));
    Wait([&] { return (bar = Find(L"STATIC", 501)) != nullptr; }, "pin toolbar");
    auto pinCanvas = GetDlgItem(GetWindow(bar, GW_OWNER), 500);
    Check(GetWindowRect(pinCanvas, &edited) && EqualRect(&pinRect, &edited), "pin canvas moved");
    draw(pinCanvas);
    Send(GetDlgItem(bar, 501), BM_CLICK);
    Send(GetDlgItem(bar, 516), BM_CLICK);
    Wait([&] { return IsWindowVisible(pin) && !IsWindow(bar); }, "pin inline commit");
    verifyCopy(pin, WM_COMMAND, 5);
    std::puts("PASS double click pin, draw in place, undo, commit, exact pixels");
    Send(pin, WM_CLOSE);
    Check(PostMessage(editor, WM_COMMAND, 517, 0) != FALSE, "open OCR");
    HWND review = nullptr;
    Wait([&] { return (review = Find(L"#32770", 507)) != nullptr; }, "OCR review");
    verifyCopy(GetDlgItem(review, 508), BM_CLICK);
    Send(review, WM_CLOSE);
    Send(editor, WM_CLOSE);
    std::puts("PASS Ctrl+1 after focus change, 96x64 selection, editor, pin and OCR copied pixel-for-pixel");
    Activate(panel, edit, cursor);
    SetFocus(edit);
    SendMessage(edit, EM_SETSEL, 0, -1);
    Check(GetClipboardSequenceNumber() == imageSequence, "clipboard changed before selection");
    Shortcut(panel, edit, '2');
    HWND translation = nullptr;
    Wait([&] { return (translation = Find(L"#32770", 506)) != nullptr; }, "translation dialog");
    Check(Text(translation, 506) == kSample, "selection mismatch");
    Wait(
        [&] {
            auto cards = GetDlgItem(translation, 520);
            return cards && Text(cards, 1004) == L"VOFELO test!";
        },
        "local translation");
    auto translated = GetDlgItem(GetDlgItem(translation, 520), 1001);
    {
        Clipboard locked(panel);
        Send(translated, BM_CLICK);
        Check(Text(translation, 518) == L"无法复制文本", "clipboard busy feedback");
    }
    Send(translated, BM_CLICK);
    Check(Text(translation, 518).empty(), "copy error did not clear");
    {
        Clipboard read(panel);
        auto data = GetClipboardData(CF_UNICODETEXT);
        const auto* pText = data ? static_cast<const wchar_t*>(GlobalLock(data)) : nullptr;
        constexpr wchar_t clipboardText[] = L"VOFELO test!";
        const bool correct = pText && GlobalSize(data) >= sizeof(clipboardText) &&
                             !memcmp(pText, clipboardText, sizeof(clipboardText));
        if (pText)
            GlobalUnlock(data);
        Check(correct, "translation copy mismatch");
    }
    auto lastCopy = GetClipboardSequenceNumber();
    Send(translation, WM_CLOSE);
    Activate(panel, edit, cursor);
    SetFocus(edit);
    SendMessage(edit, EM_SETSEL, 0, 0);
    Shortcut(panel, edit, '2');
    Wait([&] { return (translation = Find(L"#32770", 506)) != nullptr; }, "empty selection");
    Check(Text(translation, 506).empty() && !GetDlgItem(translation, 520), "old clipboard text reused");
    Check(!IsWindowEnabled(GetDlgItem(translation, 508)) && !IsWindowEnabled(GetDlgItem(translation, 509)) &&
              !IsWindowEnabled(GetDlgItem(translation, 511)),
          "empty actions");
    Send(translation, WM_COMMAND, 508);
    Check(lastCopy == GetClipboardSequenceNumber(), "empty copy erased clipboard");
    Send(translation, WM_CLOSE);
    std::puts("PASS Ctrl+2 selected text, local result and empty selection fallback");
}
void MouseButton(bool down)
{
    INPUT mouse{};
    mouse.type = INPUT_MOUSE;
    mouse.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    Check(SendInput(1, &mouse, sizeof(mouse)) == 1, "mouse input");
}
void ClickButton(HWND button, Pointer& cursor, HWND active)
{
    RECT r{};
    Check(Owner(button) == app && IsWindowVisible(button) && IsWindowEnabled(button) &&
              GetWindowRect(button, &r),
          "button unavailable");
    POINT p{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    cursor.Move(p);
    Idle();
    auto hit = WindowFromPoint(p);
    auto front = GetForegroundWindow();
    if (hit != button || front != (active ? active : GetAncestor(button, GA_ROOT)))
    {
        std::printf("button %d at %ld,%ld hit target %d parent=%d owner=%d foreground=%d\n",
                    GetDlgCtrlID(button), p.x, p.y, Owner(hit) == app ? GetDlgCtrlID(hit) : -1,
                    hit == GetParent(button), hit == active, front == active);
        Check(false, "button obscured");
    }
    MouseButton(true);
    MouseButton(false);
}
void Package(HWND panel, HWND edit, Pointer& cursor, Backup& saved, bool standard)
{
    auto screen = MonitorFromWindow(panel, MONITOR_DEFAULTTONULL);
    auto sameScreen = [&](HWND h) { return screen && MonitorFromWindow(h, MONITOR_DEFAULTTONULL) == screen; };
    auto focus = [&] {
        Activate(panel, edit, cursor);
        SetFocus(edit);
        DwmFlush();
    };
    auto capture = [&](bool ocr) {
        focus();
        POINT start{24, ocr ? 104 : 24};
        ClientToScreen(panel, &start);
        POINT end{start.x + (ocr ? 640 : kWidth), start.y + (ocr ? 130 : kHeight)};
        Check(sameScreen(panel) && WindowFromPoint(start) == panel && WindowFromPoint(end) == panel,
              "sample obscured or moved");
        Shortcut(panel, edit, ocr ? '3' : '1');
        HWND overlay = nullptr;
        Wait([&] { return (overlay = Find(L"VOFELO.Native.Selection")) && GetForegroundWindow() == overlay; },
             "selection foreground");
        cursor.Move(start);
        Idle();
        Check(WindowFromPoint(start) == overlay && WindowFromPoint(end) == overlay, "selection covered");
        MouseButton(true);
        try
        {
            GUITHREADINFO state{sizeof(state)};
            auto captured = [&] {
                return GetForegroundWindow() == overlay &&
                       GetGUIThreadInfo(GetWindowThreadProcessId(overlay, nullptr), &state) &&
                       state.hwndCapture == overlay;
            };
            Wait(captured, "drag capture");
            for (int i = 1; i <= 5; ++i)
            {
                Check(captured(), "drag focus lost");
                cursor.Move({start.x + (end.x - start.x) * i / 5, start.y + (end.y - start.y) * i / 5});
                Sleep(25);
            }
        }
        catch (...)
        {
            MouseButton(false);
            throw;
        }
        MouseButton(false);
        auto action = GetDlgItem(overlay, ocr ? 801 : 802);
        Wait([&] { return IsWindowVisible(action); }, "toolbar action");
        if (!ocr)
            saved.Unchanged();
        else
            SetWindowPos(panel, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOMOVE);
        Check(sameScreen(action), "selection action on wrong monitor");
        ClickButton(action, cursor);
        Wait([&] { return !IsWindow(overlay); }, "close selection");
    };
    if (!standard)
    {
        focus();
        for (int digit : {2, 3})
        {
            int id = 0x6100 + digit;
            Check(RegisterHotKey(nullptr, id, MOD_CONTROL, '0' + digit) != FALSE, "Lite reserved plugin key");
            Check(UnregisterHotKey(nullptr, id) != FALSE, "release probe");
            Shortcut(panel, edit, WORD('0' + digit));
            Sleep(350);
            Check(GetForegroundWindow() == panel && !Find(L"VOFELO.Native.Selection") && !Find(L"#32770"),
                  "Lite activated plugin");
        }
    }
    capture(false);
    saved.lastImage = GetClipboardSequenceNumber();
    auto sequence = VerifyPixels(panel);
    std::puts("PASS packaged Ctrl+1, mouse drag, copy button and 96x64 exact pixels");
    if (!standard)
    {
        std::puts("PASS Lite leaves Ctrl+2 and Ctrl+3 available");
        return;
    }
    focus();
    SendMessage(edit, EM_SETSEL, 0, -1);
    Wait(
        [&] {
            DWORD a = 0, b = 0;
            SendMessage(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
            return !a && b == std::size(kSample) - 1;
        },
        "select test source");
    Check(GetClipboardSequenceNumber() == sequence, "external clipboard change");
    Shortcut(panel, edit, '2');
    auto translated = [&](std::wstring source) {
        HWND dialog = nullptr;
        Wait(
            [&] {
                dialog = Find(L"#32770", 506);
                auto cards = dialog ? GetDlgItem(dialog, 520) : nullptr;
                return cards && GetDlgItem(cards, 1004) && Text(dialog, 506) == source &&
                       Text(cards, 1004) == source + L"!";
            },
            "packaged local translation");
        Check(sameScreen(dialog), "translation opened on wrong monitor");
        Send(dialog, WM_CLOSE);
    };
    translated(kSample);
    std::puts("PASS Standard Ctrl+2 from selected text through local translation");
    capture(true);
    HWND review = nullptr;
    std::wstring recognized;
    Wait(
        [&] {
            review = Find(L"#32770", 513);
            if (!review)
                return false;
            recognized = Text(review, 513);
            Check(recognized != L"插件执行失败", "bundled OCR execution failed");
            if (!IsWindowEnabled(GetDlgItem(review, 517)))
                return false;
            Check(recognized.contains(L"2026"), "bundled OCR did not recognize the fixture digits");
            return true;
        },
        "packaged OCR result", 30000);
    Check(sameScreen(review), "OCR opened on wrong monitor");
    ClickButton(GetDlgItem(review, 517), cursor);
    translated(recognized);
    std::puts("PASS Standard Ctrl+3, real Paddle OCR and translate recognized text");
}
void Run(HWND settings, HWND isolatedHost, bool packaged, bool standard, bool secondary)
{
    Pointer cursor;
    auto brush = CreateSolidBrush(kColor);
    WNDCLASS wc{};
    wc.lpfnWndProc = FixtureProc;
    wc.hInstance = GetModuleHandle(nullptr);
    wc.hbrBackground = brush;
    wc.lpszClassName = L"VOFELO.InputFixture";
    Check(RegisterClass(&wc) != 0, "fixture class");
    POINT origin{80, 80};
    if (secondary)
    {
        RECT work{};
        EnumDisplayMonitors(
            nullptr, nullptr,
            [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
                MONITORINFO info{sizeof(info)};
                if (GetMonitorInfo(monitor, &info) && !(info.dwFlags & MONITORINFOF_PRIMARY) &&
                    info.rcWork.right - info.rcWork.left >= 800 &&
                    info.rcWork.bottom - info.rcWork.top >= 480)
                {
                    *reinterpret_cast<RECT*>(data) = info.rcWork;
                    return FALSE;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&work));
        Check(!IsRectEmpty(&work), "need a secondary display");
        origin = {work.left + 40, work.top + 40};
    }
    auto panel = CreateWindowEx(WS_EX_TOPMOST, wc.lpszClassName, L"", WS_POPUP | WS_CLIPCHILDREN, origin.x,
                                origin.y, 700, 320, nullptr, nullptr, wc.hInstance, nullptr);
    Check(panel != nullptr, "fixture");
    if (packaged)
        std::printf("Fixture (%ld,%ld) DPI %u\n", origin.x, origin.y, GetDpiForWindow(panel));
    auto edit = CreateWindowEx(0, L"EDIT", kSample, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 12, 258, 340, 35,
                               panel, nullptr, wc.hInstance, nullptr);
    Check(edit != nullptr, "fixture edit");
    ShowWindow(panel, SW_SHOW);
    UpdateWindow(panel);
    if (packaged)
    {
        for (int i = 0; i < 4; ++i)
        {
            auto expected = standard || i == 0 || i == 3;
            Check((IsWindowEnabled(GetDlgItem(settings, 320 + i)) != FALSE) == expected &&
                      !IsWindowVisible(GetDlgItem(settings, 330 + i)),
                  "package bindings or conflicts");
        }
        Send(settings, WM_CLOSE);
    }
    else if (isolatedHost)
    {
        for (int i = 0; i < 4; ++i)
            Check(!IsWindowEnabled(GetDlgItem(settings, 320 + i)), "unexpected active binding");
        Send(settings, WM_CLOSE);
        DwmFlush();
    }
    else
    {
        Activate(panel, edit, cursor);
        Duplicate(settings, cursor);
    }
    Backup saved(panel);
    try
    {
        if (packaged)
            Package(panel, edit, cursor, saved, standard);
        else
            Exercise(panel, edit, cursor, saved, isolatedHost);
    }
    catch (const std::exception& ex)
    {
        std::fprintf(stderr, "Stage failure: %s\n", ex.what());
        saved.Restore();
        throw;
    }
    saved.Restore();
    DestroyWindow(panel);
    UnregisterClass(wc.lpszClassName, wc.hInstance);
    DeleteObject(brush);
}
} // namespace
int wmain(int argc, wchar_t** argv)
{
    const bool alternate = argc == 3 && std::wstring_view(argv[1]) == L"--alternate-keys";
    const bool shortcutsOnly = alternate || (argc == 3 && std::wstring_view(argv[1]) == L"--shortcuts-only");
    const bool historyOnly = argc == 3 && std::wstring_view(argv[1]) == L"--history-only";
    const bool secondary = argc == 3 && std::wstring_view(argv[1]) == L"--standard-secondary";
    const bool standard = secondary || (argc == 3 && std::wstring_view(argv[1]) == L"--standard");
    const bool packaged = standard || (argc == 3 && std::wstring_view(argv[1]) == L"--lite");
    if (argc != 3 ||
        (!shortcutsOnly && !historyOnly && !packaged && std::wstring_view(argv[1]) != L"--interactive"))
        return 2;
    app = wcstoul(argv[2], nullptr, 10);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND host = nullptr;
    int result = 1;
    try
    {
        Wait(
            [&] {
                host = FindWindow(L"VOFELO.Native.Host", L"VOFELO Native Test");
                return app && host && Owner(host) == app;
            },
            "isolated app");
        HWND settings = nullptr;
        Wait([&] { return (settings = Find(L"#32770", 322)) != nullptr; }, "settings");
        if (shortcutsOnly)
        {
            Pointer cursor;
            Duplicate(settings, cursor, alternate);
        }
        else
            Run(settings, historyOnly ? host : nullptr, packaged, standard, secondary);
        result = 0;
    }
    catch (const std::exception& ex)
    {
        std::fprintf(stderr, "FAIL %s\n", ex.what());
    }
    if (host && Owner(host) == app)
        PostMessage(host, WM_CLOSE, 0, 0);
    return result;
}
