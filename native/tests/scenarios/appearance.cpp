#include <vofelo/translation/window.hpp>
#include <vofelo/controls/appearance.hpp>
#include <vofelo/settings/window.hpp>
#include <vofelo/editor/export.hpp>
#include "dialog_ids.h"
#include <objbase.h>
#include <cstdio>
#include <fstream>
#include <source_location>
#include <stdexcept>

using namespace vofelo;
namespace
{
void Check(bool ok, std::source_location at = std::source_location::current())
{
    if (!ok)
        throw std::runtime_error("appearance line " + std::to_string(at.line()));
}
void Flush()
{
    MSG msg{};
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        DispatchMessage(&msg);
}
void Page(HWND h, int id)
{
    SendMessage(GetDlgItem(h, id), BM_CLICK, 0, 0);
    Flush();
    RECT client{};
    GetClientRect(h, &client);
    MapWindowPoints(h, nullptr, reinterpret_cast<POINT*>(&client), 2);
    std::vector<RECT> used;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        if (!IsWindowVisible(child))
            continue;
        RECT r{}, visible{};
        GetWindowRect(child, &r);
        if (!IntersectRect(&visible, &client, &r) || !EqualRect(&r, &visible))
        {
            std::printf("outside %d\n", GetDlgCtrlID(child));
            Check(false);
        }
        for (auto prev : used)
            if (IntersectRect(&visible, &prev, &r))
            {
                std::printf("overlap %d %ld,%ld,%ld,%ld\n", GetDlgCtrlID(child), visible.left, visible.top,
                            visible.right, visible.bottom);
                Check(false);
            }
        used.push_back(r);
    }
    Check(IsWindowVisible(GetDlgItem(h, IDC_KEY)) == (id == IDC_KEYS));
    Check(IsWindowVisible(GetDlgItem(h, IDC_THEME)) == (id == IDC_GENERAL));
}
bool requireContrast = false;
void Preview(HWND h, const std::wstring& name, bool dark)
{
    RECT r{};
    GetClientRect(h, &r);
    imaging::Bitmap bitmap(CreateBitmap(r.right, r.bottom, 1, 32, nullptr), DeleteObject);
    {
        imaging::View view(bitmap.get());
        auto dc = view.get();
        Check(dc != nullptr);
        if (GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
            SetLayout(dc, LAYOUT_RTL);
        Check(PrintWindow(h, dc, PW_CLIENTONLY) != FALSE);
        HIGHCONTRAST contrast{sizeof(contrast)};
        SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
        if (requireContrast)
            Check((contrast.dwFlags & HCF_HIGHCONTRASTON) != 0);
        auto expected = (contrast.dwFlags & HCF_HIGHCONTRASTON) ? GetSysColor(COLOR_WINDOW)
                        : dark                                  ? RGB(28, 28, 30)
                                                                : RGB(243, 244, 246);
        if (!(contrast.dwFlags & HCF_HIGHCONTRASTON) || GetDlgItem(h, IDC_KEYS))
            Check(GetPixel(dc, r.right / 2, r.bottom - 2) == expected);
        if (GetDlgItem(h, 519))
        {
            SetLayout(dc, 0);
            RECT client = r;
            MapWindowPoints(h, nullptr, reinterpret_cast<POINT*>(&client), 2);
            for (int id : {504, 505, IDCANCEL, 508, 511,
                           GetDlgItem(h, 507) && IsWindowVisible(GetDlgItem(h, 507)) ? 517 : 502})
            {
                auto button = GetDlgItem(h, id);
                RECT box{};
                Check(IsWindowVisible(button) && GetWindowRect(button, &box));
                OffsetRect(&box, -client.left, -client.top);
                int cx = (box.left + box.right) / 2, cy = (box.top + box.bottom) / 2;
                int radius = (box.bottom - box.top) / 4;
                auto face = GetPixel(dc, cx - radius, cy - radius);
                int count = 0;
                for (int y = cy - radius; y <= cy + radius; ++y)
                    for (int x = cx - radius; x <= cx + radius; ++x)
                        if (GetPixel(dc, x, y) != face)
                            ++count;
                Check(count > 5);
            }
        }
        if (auto preview = GetDlgItem(h, 507); preview && IsWindowVisible(preview))
        {
            SetLayout(dc, 0);
            RECT area{};
            GetWindowRect(preview, &area);
            POINT center{(area.left + area.right) / 2, (area.top + area.bottom) / 2};
            RECT client = r;
            MapWindowPoints(h, nullptr, reinterpret_cast<POINT*>(&client), 2);
            int x = center.x - client.left, y = center.y - client.top;
            Check(GetPixel(dc, x - 20, y) == RGB(0, 0, 0) && GetPixel(dc, x + 20, y) == RGB(255, 255, 255));
        }
    }
    // Keep the regular previews intact during the interactive accessibility run.
    if (!requireContrast || name.starts_with(L"zh-CN-") || name.starts_with(L"ar-"))
        Check(editor::Save(bitmap.get(), std::filesystem::absolute(
                                             (requireContrast ? L"appearance/contrast/" : L"appearance/") +
                                             name + L".png")));
}
void Palette()
{
    for (bool dark : {false, true})
    {
        for (auto mode : {L"Light", L"Dark", L"System"})
        {
            auto normal = controls::ResolveTheme(mode, {false, dark});
            bool expected = std::wstring_view(mode) == L"System" ? dark : std::wstring_view(mode) == L"Dark";
            Check(!normal.highContrast && normal.dark == expected && normal.ink != normal.background);
            auto high = controls::ResolveTheme(mode, {true, dark});
            Check(high.highContrast && !high.dark && high.background == GetSysColor(COLOR_WINDOW) &&
                  high.ink == GetSysColor(COLOR_WINDOWTEXT) && high.field == high.background);
        }
    }
    std::puts("PASS explicit and system theme selection, high contrast priority");
}
RECT Bounds(HWND h)
{
    RECT r{};
    Check(GetWindowRect(h, &r) != FALSE);
    return r;
}
int layoutErrors = 0;
void CheckForm(HWND h, bool rtl, int first, int last)
{
    Check(h && IsWindowVisible(h) && ((GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0) == rtl);
    if ((Bounds(GetDlgItem(h, first)).left > Bounds(GetDlgItem(h, last)).left) != rtl)
    {
        std::printf("form direction %d %d at %ld and %ld\n", first, last, Bounds(GetDlgItem(h, first)).left,
                    Bounds(GetDlgItem(h, last)).left);
        ++layoutErrors;
    }
    RECT client{};
    GetClientRect(h, &client);
    MapWindowPoints(h, nullptr, reinterpret_cast<POINT*>(&client), 2);
    std::vector<RECT> used;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        if (!IsWindowVisible(child))
            continue;
        auto r = Bounds(child);
        RECT hit{};
        Check(IntersectRect(&hit, &r, &client) && EqualRect(&r, &hit));
        for (auto other : used)
            if (IntersectRect(&hit, &r, &other))
            {
                std::printf("control %d (%ld,%ld,%ld,%ld) overlaps %ld,%ld,%ld,%ld\n", GetDlgCtrlID(child),
                            r.left, r.top, r.right, r.bottom, other.left, other.top, other.right,
                            other.bottom);
                ++layoutErrors;
            }
        used.push_back(r);
        wchar_t name[32]{};
        GetClassName(child, name, 32);
        if (_wcsicmp(name, L"Button"))
            continue;
        wchar_t title[256]{};
        Check(GetWindowText(child, title, 256) > 0);
        if (GetDlgItem(h, 519))
        {
            // Icon buttons retain a translated accessible name, not a visible caption.
            Check(r.right - r.left == r.bottom - r.top &&
                  r.right - r.left == MulDiv(38, GetDpiForWindow(h), 96));
            continue;
        }
        auto dc = GetDC(child);
        auto old = SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(child, WM_GETFONT, 0, 0)));
        auto style = GetWindowLongPtr(child, GWL_STYLE);
        int pad = MulDiv((style & BS_TYPEMASK) == BS_AUTOCHECKBOX ? 24 : 10, GetDpiForWindow(child), 96);
        int width = r.right - r.left - pad, height = r.bottom - r.top - 4;
        RECT text{0, 0, width, height};
        DrawText(dc, title, -1, &text,
                 DT_NOPREFIX | DT_CALCRECT | ((style & BS_MULTILINE) ? DT_WORDBREAK : DT_SINGLELINE));
        SelectObject(dc, old);
        ReleaseDC(child, dc);
        if (text.right > width || text.bottom > height)
        {
            std::printf("label %d needs %ldx%ld available %dx%d\n", GetDlgCtrlID(child), text.right,
                        text.bottom, width, height);
            ++layoutErrors;
        }
    }
}
HWND Form(int id)
{
    struct Query
    {
        int id;
        HWND h;
    };
    Query q{id, nullptr};
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND h, LPARAM l) -> BOOL {
            auto& query = *reinterpret_cast<Query*>(l);
            if (!IsWindowVisible(h) || !GetDlgItem(h, query.id))
                return TRUE;
            query.h = h;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&q));
    return q.h;
}
void Inspect(HWND h, const std::wstring& name, bool rtl, int first, int last)
{
    CheckForm(h, rtl, first, last);
    for (bool dark : {false, true})
    {
        if (requireContrast && !dark)
            continue;
        controls::SetTheme(dark ? L"Dark" : L"Light");
        RedrawWindow(h, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
        Preview(h, name + (dark ? L"-dark" : L"-light"), dark);
    }
    if (!requireContrast)
        controls::SetTheme(L"Dark", {true, true});
    auto dc = GetDC(h);
    auto brush = reinterpret_cast<HBRUSH>(SendMessage(h, WM_CTLCOLORDLG, reinterpret_cast<WPARAM>(dc), 0));
    ReleaseDC(h, dc);
    Check(brush && brush != GetStockObject(DC_BRUSH));
    if (!requireContrast)
        controls::SetTheme(L"Light");
}
struct Modal
{
    int id;
    std::wstring name;
    bool rtl;
    std::exception_ptr error;
    bool inspected = false;
    ULONGLONG deadline = GetTickCount64() + 5000;
    static void CALLBACK Tick(HWND owner, UINT, UINT_PTR timer, DWORD)
    {
        auto& self = *reinterpret_cast<Modal*>(timer);
        auto dialog = Form(self.id);
        if (!dialog || GetWindow(dialog, GW_OWNER) != owner)
        {
            if (GetTickCount64() > self.deadline)
            {
                KillTimer(owner, timer);
                auto popup = GetLastActivePopup(owner);
                if (popup != owner && GetWindow(popup, GW_OWNER) == owner)
                    PostMessage(popup, WM_CLOSE, 0, 0);
            }
            return;
        }
        KillTimer(owner, timer);
        try
        {
            if (self.id == 401)
            {
                Inspect(dialog, self.name, self.rtl, 402, 406);
                auto click = [&](int id) { SendDlgItemMessage(dialog, id, BM_CLICK, 0, 0); };
                auto count = [&] { return SendDlgItemMessage(dialog, 401, LB_GETCOUNT, 0, 0); };
                Check(count() == 4 && IsWindowEnabled(GetDlgItem(dialog, 403)));
                Check(!IsWindowEnabled(GetDlgItem(dialog, 405)) && IsWindowEnabled(GetDlgItem(dialog, 406)));
                click(442);
                Check(count() == 0 && IsWindowVisible(GetDlgItem(dialog, 445)) &&
                      !IsWindowEnabled(GetDlgItem(dialog, 403)) && !IsWindowEnabled(GetDlgItem(dialog, 408)));
                click(443);
                Check(count() == 1 && IsWindowEnabled(GetDlgItem(dialog, 403)) &&
                      !IsWindowEnabled(GetDlgItem(dialog, 406)));
                Modal empty{412, L"empty", self.rtl, {}};
                auto timerId = reinterpret_cast<UINT_PTR>(&empty);
                Check(SetTimer(dialog, timerId, 30, Tick) != 0);
                SendMessage(dialog, WM_COMMAND, MAKEWPARAM(401, LBN_DBLCLK), LPARAM(GetDlgItem(dialog, 401)));
                KillTimer(dialog, timerId);
                Check(!empty.error && empty.inspected);
                click(441);
                Check(count() == 2 && IsDlgButtonChecked(dialog, 441) == BST_CHECKED);
                click(406);
                Check(SendDlgItemMessage(dialog, 401, LB_GETCURSEL, 0, 0) == 1);
                click(440);
                Check(count() == 4 && SendDlgItemMessage(dialog, 401, LB_GETCURSEL, 0, 0) == 2);
                Check(IsWindowEnabled(GetDlgItem(dialog, 403)) != FALSE);
                Modal fields{412, self.name + L"-config", self.rtl, {}};
                auto nested = reinterpret_cast<UINT_PTR>(&fields);
                Check(SetTimer(dialog, nested, 30, Tick) != 0);
                SendMessage(dialog, WM_COMMAND, 403, 0);
                KillTimer(dialog, nested);
                if (fields.error)
                    std::rethrow_exception(fields.error);
                Check(fields.inspected);
            }
            else if (self.name == L"empty")
            {
                Check(!IsWindowVisible(GetDlgItem(dialog, 413)) && IsWindowVisible(GetDlgItem(dialog, 412)));
                CheckForm(dialog, self.rtl, IDCANCEL, IDOK);
            }
            else if (self.id == 412)
            {
                Inspect(dialog, self.name, self.rtl, IDCANCEL, IDOK);
                auto panel = GetDlgItem(dialog, 413);
                auto input = [&](int index) { return GetDlgItem(panel, 1001 + 2 * index); };
                auto list = input(0), secret = input(1), number = input(3);
                Check(GetNextDlgTabItem(dialog, GetDlgItem(dialog, 412), FALSE) == list);
                Check(GetNextDlgTabItem(dialog, list, FALSE) == secret);
                Check(IsWindowVisible(list) && SendMessage(list, CB_GETCURSEL, 0, 0) == 1);
                Check((Bounds(GetDlgItem(panel, 1000)).left > Bounds(list).left) == self.rtl);
                wchar_t choice[32]{};
                GetWindowText(list, choice, 32);
                Check(std::wstring_view(choice) == L"Second choice");
                Check(IsWindowVisible(secret) && !GetWindowTextLength(secret) &&
                      SendMessage(secret, EM_GETPASSWORDCHAR, 0, 0) != 0);
                auto longLabel = GetDlgItem(panel, 1012);
                Check(SendMessage(longLabel, EM_GETLINECOUNT, 0, 0) > 6);
                Check((GetWindowLongPtr(panel, GWL_STYLE) & WS_VSCROLL) != 0);
                SetFocus(input(6));
                Check(GetScrollPos(panel, SB_VERT) > 0 && Bounds(input(6)).bottom <= Bounds(panel).bottom);
                SendMessage(longLabel, EM_SCROLL, SB_PAGEDOWN, 0);
                Check(SendMessage(longLabel, EM_GETFIRSTVISIBLELINE, 0, 0) > 0);
                SetFocus(list);
                Check(!GetScrollPos(panel, SB_VERT));
                SetWindowText(secret, L"temporary replacement");
                SetWindowText(number, L"not a number");
                SendMessage(dialog, WM_COMMAND, IDOK, 0);
                Check(GetFocus() == number && GetWindowTextLength(GetDlgItem(dialog, 414)) > 0);
                SetWindowText(secret, L"");
                SetWindowText(number, L"42");
                SetWindowText(input(6), L"");
                SendMessage(dialog, WM_COMMAND, IDOK, 0);
                Check(GetFocus() == input(6) && GetScrollPos(panel, SB_VERT) > 0);
                SetWindowText(input(6), L"updated");
                SendMessage(input(4), CB_SETCURSEL, 1, 0);
                SetDlgItemText(dialog, 412, L"Changed");
                if (self.name.starts_with(L"zh-CN-"))
                {
                    SendMessage(dialog, WM_COMMAND, IDOK, 0);
                    Check(!GetWindowTextLength(GetDlgItem(dialog, 414)));
                    self.inspected = true;
                    return;
                }
            }
            else
            {
                Inspect(dialog, self.name, self.rtl, 424, 425);
                auto box = GetDlgItem(dialog, 421);
                Check(SendMessage(box, CB_GETCOUNT, 0, 0) == 3 && !IsWindowEnabled(GetDlgItem(dialog, 425)));
                SetFocus(box);
                SendMessage(box, CB_SHOWDROPDOWN, TRUE, 0);
                Check(SendMessage(box, CB_GETDROPPEDSTATE, 0, 0) != 0);
                SendMessage(box, CB_SHOWDROPDOWN, FALSE, 0);
                SendMessage(box, WM_KEYDOWN, VK_DOWN, 0);
                SendMessage(box, WM_KEYDOWN, VK_DOWN, 0);
                Check(SendMessage(box, CB_GETCURSEL, 0, 0) == 2 && IsWindowEnabled(GetDlgItem(dialog, 425)));
            }
            self.inspected = true;
        }
        catch (...)
        {
            self.error = std::current_exception();
        }
        PostMessage(dialog, WM_COMMAND, IDCANCEL, 0);
    }
};
void Forms(HWND owner, const std::wstring& code)
{
    settings::Language language(code);
    controls::SetDialogRtl(language.Rtl());
    auto text = [&](const wchar_t* key) { return std::wstring(language(key)); };
    auto root = std::filesystem::absolute(L"appearance/profile-" + std::to_wstring(GetCurrentProcessId()) +
                                          L"-" + std::to_wstring(GetTickCount64()) + code);
    Check(std::filesystem::create_directory(root));
    // Disabled metadata fixture. No plugin is executed or allowed network access.
    auto folder = root / L"plugins/org.test.appearance/1.0.0";
    std::filesystem::create_directories(folder);
    std::ofstream(folder / L"main.js") << "// inert fixture";
    {
        std::ofstream out(folder / L"plugin.json");
        out << R"({"schemaVersion":1,"apiVersion":1,"id":"org.test.appearance","version":"1.0.0","kind":"translate","name":"Appearance","runtime":"js","entry":"main.js","settings":[)"
            << R"({"key":"mode","type":"enum","required":true,"label":")"
            << R"(Language model","options":[{"label":"First choice","value":"a"},{"label":"Second choice","value":"b"}]},)"
            << R"({"key":"token","label":"API key","type":"secret","required":false},)"
            << R"({"key":"url","label":"Endpoint","type":"text","required":true},)"
            << R"({"key":"limit","label":"Limit","type":"number","required":true},)"
            << R"({"key":"enabled","label":"Auto detect","type":"boolean","required":true},)"
            << R"({"key":"model","label":"Model","type":"text","required":false},)"
            << R"({"key":"note","label":")";
        for (int i = 0; i < 55; i++)
            out << " Example description";
        out << R"(","type":"text","required":true}]})";
    }
    auto voice = root / L"plugins/org.test.voice/1.0.0";
    std::filesystem::create_directories(voice);
    std::ofstream(voice / L"main.js") << "// inert fixture";
    std::ofstream(voice / L"plugin.json")
        << R"({"schemaVersion":1,"apiVersion":1,"id":"org.test.voice","version":"1.0.0","kind":"tts","name":"Voice","runtime":"js","entry":"main.js"})";
    auto book = root / L"plugins/org.test.notebook/1.0.0";
    std::filesystem::create_directories(book);
    std::ofstream(book / L"main.js") << "// inert fixture";
    std::ofstream(book / L"plugin.json")
        << R"({"schemaVersion":1,"apiVersion":1,"id":"org.test.notebook","version":"1.0.0","kind":"collection","name":"Notes","runtime":"js","entry":"main.js"})";
    extensions::Save(
        root,
        {{extensions::Inspect(folder), L"sample", L"Appearance",
          LR"({"mode":"b","token":"fixture","url":"https://example.invalid","enabled":false,"model":"sample","limit":10,"note":"previous"})",
          false},
         {extensions::Inspect(voice), L"speech", L"Voice", L"{}", true},
         {extensions::Inspect(folder), L"other", L"Dictionary", L"{}", false},
         {extensions::Inspect(book), L"alternate", L"Notes", L"{}", false}});
    for (int id : {401, 421})
    {
        Modal probe{id, code + (id == 401 ? L"-services" : L"-proxy"), language.Rtl(), {}};
        auto timer = reinterpret_cast<UINT_PTR>(&probe);
        Check(SetTimer(owner, timer, 30, Modal::Tick) != 0);
        if (id == 401)
        {
            extensions::Manage(owner, root, text);
            if (!probe.error)
            {
                auto items = extensions::Load(root);
                Check(items.size() == 4 && items[0].key == L"other" && items[1].key == L"speech" &&
                      items[2].key == L"sample" && items[3].key == L"alternate");
                auto& saved = items.at(2);
                bool changed = code == L"zh-CN";
                auto config = extensions::JsonObject::Parse(saved.config);
                Check(saved.name == (changed ? L"Changed" : L"Appearance"));
                Check(config.GetNamedString(L"token") == L"fixture");
                Check(config.GetNamedNumber(L"limit") == (changed ? 42 : 10));
                Check(config.GetNamedBoolean(L"enabled") == changed);
                Check(config.GetNamedString(L"note") == (changed ? L"updated" : L"previous"));
            }
        }
        else
        {
            std::wstring retained = L"{}";
            extensions::EditProxy(owner, retained, text);
            Check(retained == L"{}");
        }
        KillTimer(owner, timer);
        if (probe.error)
            std::rethrow_exception(probe.error);
        Check(probe.inspected);
    }
    extensions::Save(root, {});
    translation::Window window;
    window.Open(root, text, L"");
    auto h = Form(501);
    Check(!IsWindowVisible(GetDlgItem(h, 512)) && !IsWindowVisible(GetDlgItem(h, 513)));
    Check(IsWindowVisible(GetDlgItem(h, 506)) &&
          Bounds(GetDlgItem(h, 506)).bottom < Bounds(GetDlgItem(h, 501)).top);
    Check((Bounds(GetDlgItem(h, 504)).left > Bounds(GetDlgItem(h, IDCANCEL)).left) == language.Rtl());
    Inspect(h, code + L"-translation", language.Rtl(), 501, 503);
    wchar_t label[128]{};
    GetDlgItemText(h, 501, label, 128);
    Check(std::wstring_view(label) == text(L"自动检测"));
    Check(SendDlgItemMessage(h, 501, CB_GETCOUNT, 0, 0) == 10 &&
          SendDlgItemMessage(h, 503, CB_GETCOUNT, 0, 0) == 9);
    RECT client{};
    GetClientRect(h, &client);
    auto dpi = GetDpiForWindow(h);
    Check(client.right == MulDiv(410, dpi, 96) && client.bottom == MulDiv(470, dpi, 96));
    POINT title{client.right / 2, MulDiv(20, dpi, 96)};
    ClientToScreen(h, &title);
    Check(SendMessage(h, WM_NCHITTEST, 0, MAKELPARAM(title.x, title.y)) == HTCAPTION);
    auto source = GetDlgItem(h, 506);
    // WM_SETTEXT on a multiline edit does not generate the same change events as typing.
    auto paragraph = std::wstring(2500, L'A');
    SendMessage(source, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(paragraph.c_str()));
    Check(GetWindowTextLength(source) == 2500 && IsWindowEnabled(GetDlgItem(h, 510)));
    Check(GetWindowLongPtr(source, GWL_STYLE) & WS_VSCROLL);
    SendDlgItemMessage(h, 510, BM_CLICK, 0, 0);
    Check(!GetWindowTextLength(source) && !(GetWindowLongPtr(source, GWL_STYLE) & WS_VSCROLL));
    SendDlgItemMessage(h, 504, BM_CLICK, 0, 0);
    Check(GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_TOPMOST);
    SendDlgItemMessage(h, 504, BM_CLICK, 0, 0);
    Check(!(GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_TOPMOST));
    SetDlgItemText(h, 501, L"fr");
    SetDlgItemText(h, 503, L"ja");
    SendDlgItemMessage(h, 502, BM_CLICK, 0, 0);
    wchar_t from[8]{}, to[8]{};
    GetDlgItemText(h, 501, from, 8);
    GetDlgItemText(h, 503, to, 8);
    Check(std::wstring_view(from) == L"ja" && std::wstring_view(to) == L"fr");
    imaging::Image image(CreateBitmap(80, 40, 1, 32, nullptr), DeleteObject);
    {
        imaging::View view(image.get());
        Check(PatBlt(view.get(), 0, 0, 40, 40, BLACKNESS) != FALSE);
        Check(PatBlt(view.get(), 40, 0, 40, 40, WHITENESS) != FALSE);
    }
    window.Open(root, text, L"", std::move(image));
    h = Form(501);
    Check(!IsWindowVisible(GetDlgItem(h, 512)) && GetWindowTextLength(GetDlgItem(h, 513)) > 0);
    GetClientRect(h, &client);
    dpi = GetDpiForWindow(h);
    Check(client.right == MulDiv(630, dpi, 96) && client.bottom == MulDiv(310, dpi, 96));
    Inspect(h, code + L"-ocr", language.Rtl(), 508, 515);
    SendDlgItemMessage(h, IDCANCEL, BM_CLICK, 0, 0);
    Check(!IsWindow(h));
    if (!requireContrast && (code == L"zh-CN" || code == L"ar"))
    {
        // Render an actual result with a self-contained JS fixture, no network permissions.
        auto local = root / L"plugins/org.test.cards/1.0.0";
        std::filesystem::create_directories(local);
        std::ofstream(local / L"plugin.json")
            << R"({"schemaVersion":1,"apiVersion":1,"id":"org.test.cards","name":"Sample","version":"1.0.0","kind":"translate","runtime":"js","entry":"main.js"})";
        std::ofstream(local / L"main.js")
            << "export function translate(ctx,input){return {text:input.from==='auto' && "
               "input.to==='zh-CN'?'早上好。':'wrong language'}}";
        extensions::Save(root, {{extensions::Inspect(local), L"sample", L"Sample", L"{}", true}});
        window.Open(root, text, L"Good morning.");
        h = Form(501);
        auto panel = GetDlgItem(h, 520);
        Check(panel && IsWindowVisible(panel));
        ULONGLONG until = GetTickCount64() + 5000;
        while (!IsWindowEnabled(GetDlgItem(panel, 1001)))
        {
            Check(GetTickCount64() < until);
            SendMessage(h, WM_TIMER, 1, 0);
            Sleep(10);
        }
        wchar_t translated[32]{};
        GetDlgItemText(panel, 1004, translated, 32);
        Check(std::wstring_view(translated) == L"早上好。");
        Check(!(GetWindowLongPtr(GetDlgItem(panel, 1004), GWL_STYLE) & WS_VSCROLL));
        Check((Bounds(GetDlgItem(panel, 1000)).left > Bounds(GetDlgItem(panel, 1003)).left) ==
              language.Rtl());
        std::filesystem::create_directories(L"appearance/cards");
        Inspect(h, L"cards/" + code, language.Rtl(), 501, 503);
        SendMessage(h, WM_CLOSE, 0, 0);
    }
}

void Verify(const std::wstring& code)
{
    controls::SetTheme(L"Light");
    auto service = CreateDialog(GetModuleHandle(nullptr), MAKEINTRESOURCE(400), nullptr, nullptr);
    Check(service != nullptr);
    controls::ThemeWindow(service, 420);
    auto checkSurface = [&](const wchar_t* mode) {
        auto colors = controls::ResolveTheme(mode);
        if (colors.highContrast)
            return;
        auto dc = GetDC(service);
        auto brush =
            reinterpret_cast<HBRUSH>(SendMessage(service, WM_CTLCOLORDLG, reinterpret_cast<WPARAM>(dc), 0));
        Check(brush && GetDCBrushColor(dc) == colors.background);
        SendMessage(service, WM_CTLCOLORLISTBOX, reinterpret_cast<WPARAM>(dc),
                    reinterpret_cast<LPARAM>(GetDlgItem(service, 401)));
        Check(GetTextColor(dc) == colors.ink && GetBkColor(dc) == colors.field);
        ReleaseDC(service, dc);
    };
    checkSurface(L"Light");
    settings::Preferences prefs;
    prefs.language = code;
    prefs.theme = L"Light";
    bool saved = false;
    settings::Language language(code);
    int edits = 0;
    settings::Window settings(
        {[&](const auto& draft, auto) {
             saved = !draft.bindings[0].enabled && draft.theme == L"Dark" &&
                     extensions::ReadProxy(draft.retained).mode == L"Custom";
             return shortcuts::Issues{};
         },
         [&](const auto& theme) {
             prefs.theme = theme;
             controls::SetTheme(theme);
         },
         {},
         [&](HWND, std::wstring& draft) {
             draft =
                 ++edits == 1
                     ? LR"({"ProxyMode":"Direct"})"
                     : LR"({"ProxyMode":"Custom","ProxyUrl":"http://127.0.0.1:8080","ProxyUsername":"private-user"})";
         }});
    settings.Open(prefs, {}, true, true);
    auto h = settings.Handle();
    RECT nav{}, key{};
    GetWindowRect(GetDlgItem(h, IDC_KEYS), &nav);
    GetWindowRect(GetDlgItem(h, IDC_KEY), &key);
    Check((nav.left > key.left) == (code == L"ar"));
    Page(h, IDC_KEYS);
    Preview(h, code + L"-light", false);
    SendMessage(GetDlgItem(h, IDC_FLAG), BM_CLICK, 0, 0);
    Page(h, IDC_GENERAL);
    auto modeIs = [&](const wchar_t* key) {
        wchar_t value[128]{};
        GetDlgItemText(h, IDC_PROXY_MODE, value, 128);
        Check(std::wstring_view(value) == language(key));
    };
    modeIs(L"系统代理");
    Preview(h, code + L"-general", false);
    SendDlgItemMessage(h, IDC_THEME, CB_SETCURSEL, 2, 0);
    SendMessage(h, WM_COMMAND, MAKEWPARAM(IDC_THEME, CBN_SELCHANGE), 0);
    Check(prefs.theme == L"Dark" && !saved && prefs.bindings[0].enabled);
    Flush();
    checkSurface(L"Dark");
    DestroyWindow(service);
    SendDlgItemMessage(h, IDC_PROXY, BM_CLICK, 0, 0);
    modeIs(L"不使用代理");
    SendDlgItemMessage(h, IDC_PROXY, BM_CLICK, 0, 0);
    modeIs(L"手动代理（HTTP）");
    Check(!saved && prefs.retained == L"{}");
    Preview(h, code + L"-dark-general", true);
    Page(h, IDC_KEYS);
    Check(!IsWindowEnabled(GetDlgItem(h, IDC_KEY)));
    Preview(h, code + L"-dark", true);
    SendMessage(h, WM_COMMAND, IDOK, 0);
    Check(saved);
    MINMAXINFO limits{};
    SendMessage(h, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&limits));
    auto size = limits.ptMinTrackSize;
    Check(SetWindowPos(h, nullptr, 0, 0, size.x, size.y, SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER) != 0);
    for (int id : {IDC_ABOUT, IDC_GENERAL, IDC_KEYS})
        Page(h, id);
    Forms(h, code);
    SendMessage(h, WM_CLOSE, 0, 0);
    Check(!settings.Handle());
}
} // namespace
int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--palette")
    {
        try
        {
            Palette();
            return 0;
        }
        catch (...)
        {
            return 1;
        }
    }
    requireContrast = argc >= 2 && std::string_view(argv[1]) == "--high-contrast";
    if (argc != 1 && !requireContrast)
        return 2;
    if (requireContrast && !controls::ReadSystemTheme().highContrast)
    {
        std::fputs("High contrast is not active. No system settings were changed.\n", stderr);
        return 3;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    InitCommonControls();
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 2;
    int rc = 1;
    try
    {
        std::filesystem::create_directories(requireContrast ? L"appearance/contrast" : L"appearance");
        settings::Language language(L"zh-CN");
        int checked = 0;
        for (int i = 0; i < 9; ++i)
        {
            auto code = language.Code(i);
            if (argc > 2)
            {
                bool selected = false;
                for (int arg = 2; arg < argc; ++arg)
                    selected |= code == std::wstring(argv[arg], argv[arg] + strlen(argv[arg]));
                if (!selected)
                    continue;
            }
            Verify(code);
            ++checked;
            std::printf("PASS locale %d\n", i);
            std::fflush(stdout);
        }
        Check(!layoutErrors && checked == (argc > 2 ? argc - 2 : 9));
        if (requireContrast)
        {
            Check(controls::ReadSystemTheme().highContrast);
            std::puts("PASS Windows high contrast remained active across selected locales");
        }
        std::puts(
            "PASS settings, services, plugin config, proxy, translation and OCR selected locales, RTL, theme "
            "refresh, draft "
            "preservation, minimum layout");
        rc = 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "%s\n", e.what());
    }
    CoUninitialize();
    return rc;
}
