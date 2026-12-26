#include <vofelo/controls/appearance.hpp>
#include <vofelo/editor/window.hpp>
#include <vofelo/editor/export.hpp>
#include <vofelo/recording/session.hpp>
#include "toolbar_monitor.hpp"
#include <commctrl.h>
#include <objbase.h>
#include <oleacc.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string_view>
void CheckScale();
namespace
{
using namespace vofelo;
void Require(bool ok, const char* why)
{
    if (!ok)
        throw std::runtime_error(why);
}
HWND Find(const wchar_t* name, int id)
{
    HWND h = nullptr;
    while ((h = FindWindowEx(nullptr, h, name, nullptr)))
        if (GetWindowThreadProcessId(h, nullptr) == GetCurrentThreadId() && GetDlgItem(h, id))
            return h;
    throw std::runtime_error("missing toolbar");
}
void CheckHint(HWND owner, int id, const wchar_t* expected)
{
    HWND tips = nullptr;
    while ((tips = FindWindowEx(nullptr, tips, TOOLTIPS_CLASS, nullptr)) &&
           GetWindow(tips, GW_OWNER) != owner)
    {
    }
    Require(tips != nullptr, "toolbar hints");
    wchar_t caption[128]{};
    TOOLINFO tool{offsetof(TOOLINFO, lpReserved)};
    tool.hwnd = owner;
    tool.uFlags = TTF_IDISHWND;
    tool.uId = reinterpret_cast<UINT_PTR>(GetDlgItem(owner, id));
    tool.lpszText = caption;
    SendMessage(tips, TTM_GETTEXT, ARRAYSIZE(caption), reinterpret_cast<LPARAM>(&tool));
    Require(std::wstring_view(caption) == expected, "toolbar shortcut hint");
}
void Accessible(HWND button, const wchar_t* name, LONG expected, LONG absent = 0)
{
    Microsoft::WRL::ComPtr<IAccessible> control;
    Require(SUCCEEDED(AccessibleObjectFromWindow(button, static_cast<DWORD>(OBJID_CLIENT),
                                                 IID_PPV_ARGS(control.GetAddressOf()))),
            "accessible control");
    VARIANT self{};
    self.vt = VT_I4;
    self.lVal = CHILDID_SELF;
    BSTR label = nullptr;
    auto hr = control->get_accName(self, &label);
    bool correct = SUCCEEDED(hr) && label && std::wstring_view(label) == name;
    SysFreeString(label);
    Require(correct, "MSAA button name");
    VARIANT state{};
    hr = control->get_accState(self, &state);
    correct =
        SUCCEEDED(hr) && state.vt == VT_I4 && (state.lVal & expected) == expected && !(state.lVal & absent);
    VariantClear(&state);
    Require(correct, "MSAA button state");
}
// Ask our own windows to render directly to memory, including capture-excluded controls.
void Preview(HWND h, const std::wstring& name, int first, int last)
{
    RECT r{};
    Require(GetClientRect(h, &r) != FALSE, "client");
    imaging::Bitmap image(CreateBitmap(r.right, r.bottom, 1, 32, nullptr), DeleteObject);
    {
        imaging::View view(image.get());
        auto dc = view.get();
        Require(dc && PrintWindow(h, dc, PW_CLIENTONLY), "toolbar print");
        for (int id = first; id <= last; ++id)
        {
            auto button = GetDlgItem(h, id);
            RECT bounds{};
            Require(IsWindowVisible(button) && GetWindowRect(button, &bounds) &&
                        GetWindowTextLength(button) > 0,
                    "button accessibility");
            MapWindowPoints(nullptr, h, reinterpret_cast<POINT*>(&bounds), 2);
            int cx = (bounds.right + bounds.left) / 2, cy = (bounds.bottom + bounds.top) / 2;
            int size = (bounds.bottom - bounds.top) * 3 / 10;
            auto face = GetPixel(dc, cx - size, cy);
            int pixels = 0;
            for (int y = cy - size; y <= cy + size; ++y)
                for (int x = cx - size; x <= cx + size; ++x)
                    if (GetPixel(dc, x, y) != face)
                        ++pixels;
            Require(pixels > 4, "missing button artwork");
            if (id == 502 || id == 703 || id == 901)
            {
                // A caption rendered in place of the vector also has nonempty pixels.
                // A different accessible name must leave the icon unchanged.
                wchar_t original[128]{};
                GetWindowText(button, original, 128);
                SetWindowText(button, L"...");
                int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
                imaging::Bitmap alt(CreateBitmap(r.right, r.bottom, 1, 32, nullptr), DeleteObject);
                imaging::View other(alt.get());
                Require(other.get() && PrintWindow(h, other.get(), PW_CLIENTONLY), "icon print");
                SetWindowText(button, original);
                for (int y = height / 4; y < height * 3 / 4; ++y)
                    for (int x = width / 4; x < width * 3 / 4; ++x)
                        Require(GetPixel(dc, bounds.left + x, bounds.top + y) ==
                                    GetPixel(other.get(), bounds.left + x, bounds.top + y),
                                "caption rendered in place of icon");
            }
        }
    }
    Require(editor::Save(image.get(), std::filesystem::absolute(L"toolbars/" + name + L".png")),
            "save preview");
}
void CheckText(editor::Editor& editor, HWND canvas, HWND bar, const annotation::Document& doc)
{
    auto begin = [&](int x, int y) {
        SendMessage(canvas, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessage(canvas, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        auto edit = FindWindowEx(canvas, nullptr, L"Edit", nullptr);
        Require(edit && GetFocus() == edit, "text draft");
        return edit;
    };
    auto edit = begin(12, 12);
    SendMessage(edit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"First"));
    RECT before{}, after{};
    GetWindowRect(edit, &before);
    BYTE keys[256]{};
    Require(GetKeyboardState(keys) != FALSE, "keyboard state");
    BYTE original = keys[VK_SHIFT];
    keys[VK_SHIFT] = 0x80;
    Require(SetKeyboardState(keys) != FALSE, "hold shift");
    MSG enter{edit, WM_KEYDOWN, VK_RETURN};
    bool handled = editor.Filter(enter);
    keys[VK_SHIFT] = original;
    Require(SetKeyboardState(keys) && handled && IsWindow(edit), "Shift+Enter keeps text draft");
    SendMessage(edit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"Second"));
    GetWindowRect(edit, &after);
    Require(after.bottom - after.top > before.bottom - before.top, "grow multiline text");
    Require(editor.Filter(enter) && GetFocus() == canvas && doc.Current().marks.size() == 1, "commit text");
    auto label = doc.Current().marks.back();
    Require(label->text == L"First\r\nSecond", "preserve explicit break");
    auto r = label->Bounds();
    auto output = doc.Render();
    imaging::View view(output.get());
    for (int i = 0; i < 2; ++i)
    {
        int ink = 0;
        for (int y = r.top + i * (r.bottom - r.top) / 2; y < r.top + (i + 1) * (r.bottom - r.top) / 2; ++y)
            for (int x = r.left; x < r.right; ++x)
                if (GetPixel(view.get(), x, y) != RGB(255, 255, 255))
                    ++ink;
        Require(ink > 5, "export both lines");
    }
    SendDlgItemMessage(bar, 501, BM_CLICK, 0, 0);
    Require(doc.Current().marks.empty(), "undo text");
    SendDlgItemMessage(bar, 509, BM_CLICK, 0, 0);
    Require(doc.Current().marks.size() == 1, "redo text");
    edit = begin(245, 140);
    SetWindowText(edit, L"One two three four five six");
    RECT bounds{};
    GetWindowRect(canvas, &bounds);
    GetWindowRect(edit, &after);
    Require(after.left >= bounds.left && after.top >= bounds.top && after.right <= bounds.right &&
                after.bottom <= bounds.bottom,
            "keep draft inside canvas");
    auto lines = SendMessage(edit, EM_GETLINECOUNT, 0, 0);
    Require(lines > 1, "wrap text");
    enter.hwnd = edit;
    Require(editor.Filter(enter) && doc.Current().marks.size() == 2, "commit wrapped text");
    auto wrapped = doc.Current().marks.back();
    Require(1 + std::count(wrapped->text.begin(), wrapped->text.end(), L'\n') == lines,
            "preserve soft line breaks");
    edit = begin(15, 15);
    SetWindowText(edit, L"discard");
    MSG escape{edit, WM_KEYDOWN, VK_ESCAPE};
    Require(editor.Filter(escape) && !IsWindow(edit) && doc.Current().marks.size() == 2, "discard draft");
}
void Check(const std::wstring& mode)
{
    if (mode == L"Contrast")
        controls::SetTheme(L"Dark", {true, false});
    else
        controls::SetTheme(mode);
    auto text = [](const wchar_t* caption) { return std::wstring(caption); };
    RECT area{400, 200, 660, 350};
    {
        imaging::Image image(CreateBitmap(260, 150, 1, 32, nullptr), DeleteObject);
        {
            imaging::View view(image.get());
            Require(PatBlt(view.get(), 0, 0, 260, 150, WHITENESS) != FALSE, "fixture");
        }
        editor::Editor editor;
        auto document = std::make_shared<annotation::Document>(image);
        Require(editor.Open(document, {text, {}, {}, {}}, area), "edit");
        auto bar = Find(L"Static", 501);
        auto canvas = GetDlgItem(GetWindow(bar, GW_OWNER), 500);
        MSG tab{canvas, WM_KEYDOWN, VK_TAB};
        Require(editor.Filter(tab) && GetFocus() == GetDlgItem(bar, 503), "Tab to pen");
        MSG enter{GetFocus(), WM_KEYDOWN, VK_RETURN};
        Require(editor.Filter(enter) && GetFocus() == canvas, "activate pen from keyboard");
        Require(!IsWindowEnabled(GetDlgItem(bar, 501)) && !IsWindowEnabled(GetDlgItem(bar, 509)),
                "empty undo and redo");
        Accessible(GetDlgItem(bar, 503), L"画笔", STATE_SYSTEM_CHECKED);
        Accessible(GetDlgItem(bar, 504), L"矩形", 0, STATE_SYSTEM_CHECKED);
        Accessible(GetDlgItem(bar, 501), L"撤销", STATE_SYSTEM_UNAVAILABLE);
        CheckHint(bar, 502, L"复制 (Ctrl+C)");
        CheckHint(bar, 503, L"画笔");
        Accessible(GetDlgItem(bar, 502), L"复制", 0);
        Preview(bar, L"editor-" + mode, 501, 517);
        SendDlgItemMessage(bar, 511, BM_CLICK, 0, 0);
        Preview(Find(L"VOFELO.Native.Editor.Properties", 900), L"shapes-" + mode, 900, 910);
        SendDlgItemMessage(Find(L"VOFELO.Native.Editor.Properties", 900), 906, BM_CLICK, 0, 0);
        CheckText(editor, canvas, bar, *document);
    }
    {
        imaging::Image image(CreateBitmap(260, 150, 1, 32, nullptr), DeleteObject);
        editor::Editor editor;
        Require(editor.Open(std::make_shared<annotation::Document>(image), {text, {}, {}, {}}),
                "standalone editor");
        auto window = Find(L"VOFELO.Native.Editor", 500);
        Require(SetWindowPos(window, nullptr, 0, 0, 700, 450, SWP_NOMOVE | SWP_NOZORDER) != FALSE,
                "narrow editor");
        RECT client{}, canvas{};
        Require(GetClientRect(window, &client) && GetClientRect(GetDlgItem(window, 500), &canvas) &&
                    canvas.bottom >= client.bottom / 2,
                "canvas height");
        SendDlgItemMessage(window, 504, BM_CLICK, 0, 0);
        Accessible(GetDlgItem(window, 504), L"矩形", STATE_SYSTEM_CHECKED);
        Accessible(GetDlgItem(window, 503), L"画笔", 0, STATE_SYSTEM_CHECKED);
    }
    {
        recording::Session session;
        Require(session.Open(area, text), "recording controls");
        auto bar = Find(L"VOFELO.Native.Recording", 703);
        Preview(bar, L"recording-" + mode, 703, 723);
        MSG enter{GetDlgItem(bar, 705), WM_KEYDOWN, VK_RETURN};
        auto initial = IsDlgButtonChecked(bar, 705);
        Require(session.Filter(enter) && IsDlgButtonChecked(bar, 705) != initial, "toggle recording cursor");
        enter.lParam = 1L << 30;
        Require(session.Filter(enter) && IsDlgButtonChecked(bar, 705) != initial, "ignore repeated Enter");
        enter.hwnd = GetDlgItem(bar, 701);
        Require(!session.Filter(enter), "leave Enter with format list");
        if (mode == L"Light")
            CheckSuggestedBounds(bar);
    }
}
} // namespace
int main(int argc, char** argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    InitCommonControls();
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 2;
    int status = 0;
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--matrix")
            CheckScale();
        else if (argc == 1)
        {
            std::filesystem::create_directories(L"toolbars");
            Check(L"Light");
            Check(L"Dark");
            Check(L"Contrast");
            std::puts("PASS light/dark/simulated contrast toolbar previews, MSAA names and states, narrow "
                      "editor, multiline "
                      "text, keyboard activation");
        }
        else
            status = 2;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        status = 1;
    }
    CoUninitialize();
    return status;
}
