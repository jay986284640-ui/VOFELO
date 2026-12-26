#include "configure.hpp"
#include <vofelo/controls/appearance.hpp>
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>

namespace vofelo::extensions
{
namespace
{
using namespace winrt::Windows::Data::Json;
std::wstring Value(HWND input)
{
    std::wstring value(size_t(GetWindowTextLength(input)) + 1, 0);
    value.resize(GetWindowText(input, value.data(), int(value.size())));
    return value;
}
struct Row
{
    HWND label, input;
    bool combo, longLabel;
    int y{}, height{}, labelHeight{};
};
struct Configuration
{
    Instance& entry;
    const Text& text;
    std::wstring heading;
    HWND dialog{}, panel{}, invalid{};
    std::vector<Row> rows;
    int offset{}, extent{};
    int Px(int dip) const
    {
        return MulDiv(dip, GetDpiForWindow(dialog), 96);
    }
    HWND Child(int id, const wchar_t* type, DWORD style, const std::wstring& label)
    {
        auto h = CreateWindowEx(0, type, label.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, panel,
                                reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandle(nullptr), nullptr);
        winrt::check_bool(h);
        SendMessage(h, WM_SETFONT, SendMessage(dialog, WM_GETFONT, 0, 0), FALSE);
        return h;
    }
    int LabelHeight(const std::wstring& label, int width) const
    {
        auto dc = GetDC(dialog);
        auto old = SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(dialog, WM_GETFONT, 0, 0)));
        RECT r{0, 0, width, 0};
        DrawText(dc, label.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(dialog, dc);
        return r.right > width ? Px(90) : r.bottom;
    }
    void Add(const Field& f, const JsonObject& draft)
    {
        int id = 1000 + int(rows.size()) * 2;
        bool secret = f.type == L"secret", present = draft.HasKey(f.key);
        auto label = (f.label.empty() ? f.key : f.label) + (f.required ? L" *" : L"");
        if (secret && present)
            label += L"  " + text(L"已配置，留空保留原值");
        bool wide = LabelHeight(label, Px(164)) > Px(42);
        auto title = wide
                         ? Child(id, L"EDIT",
                                 ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP, label)
                         : Child(id, L"STATIC", SS_LEFT | SS_NOPREFIX, label);
        bool combo = f.type == L"enum" || f.type == L"boolean";
        HWND input{};
        if (combo)
        {
            input = Child(id + 1, L"COMBOBOX", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, L"");
            int selected = -1;
            if (f.type == L"boolean")
            {
                ComboBox_AddString(input, text(L"禁用").c_str());
                ComboBox_AddString(input, text(L"启用").c_str());
                if (present)
                    selected = draft.GetNamedBoolean(f.key) ? 1 : 0;
            }
            else
            {
                auto current = draft.GetNamedString(f.key, L"");
                for (const auto& [name, value] : f.options)
                {
                    int n = ComboBox_AddString(input, name.c_str());
                    if (present && current == value)
                        selected = n;
                }
            }
            ComboBox_SetCurSel(input, selected);
        }
        else
        {
            std::wstring value;
            if (!secret && present)
                value = f.type == L"number" ? draft.GetNamedValue(f.key).Stringify()
                                            : draft.GetNamedString(f.key);
            input = Child(id + 1, L"EDIT", WS_TABSTOP | ES_AUTOHSCROLL | (secret ? ES_PASSWORD : 0), value);
        }
        rows.push_back({title, input, combo, wide});
        winrt::check_bool(SetWindowSubclass(input, Wheel, 1, DWORD_PTR(combo)));
    }
    static LRESULT CALLBACK Wheel(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR combo)
    {
        if (msg == WM_NCDESTROY)
            RemoveWindowSubclass(h, Wheel, id);
        if (msg == WM_MOUSEWHEEL && !(combo && ComboBox_GetDroppedState(h)))
            return SendMessage(GetParent(h), msg, w, l);
        return DefSubclassProc(h, msg, w, l);
    }
    void Layout()
    {
        RECT client{};
        GetClientRect(dialog, &client);
        const int width = client.right, bottom = client.bottom, pad = Px(16), left = Px(30), split = Px(204);
        auto place = [&](int id, int x, int y, int w, int h) {
            MoveWindow(GetDlgItem(dialog, id), x, y, w, h, TRUE);
        };
        place(416, left, Px(24), width - 2 * left, Px(22));
        int caption = std::min(Px(42), LabelHeight(Value(GetDlgItem(dialog, 411)), split - left - Px(8)));
        place(411, left, Px(72) - caption / 2, split - left - Px(8), caption);
        place(412, split + Px(10), Px(61), width - split - left - Px(20), Px(22));
        place(IDCANCEL, width - Px(260), bottom - Px(56), Px(114), Px(40));
        place(IDOK, width - Px(136), bottom - Px(56), Px(120), Px(40));
        place(414, pad, bottom - Px(54), width - Px(290), Px(44));
        if (rows.empty())
            return;
        place(413, pad, Px(114), width - 2 * pad, std::max(Px(50), bottom - Px(186)));
        int y = Px(44);
        for (auto& row : rows)
        {
            row.y = y;
            if (!row.longLabel)
                row.labelHeight = std::min(Px(43), LabelHeight(Value(row.label), Px(164)));
            row.height = row.longLabel ? Px(144) : Px(50);
            y += row.height;
            SendMessage(row.label, WM_SETFONT, SendMessage(dialog, WM_GETFONT, 0, 0), FALSE);
            SendMessage(row.input, WM_SETFONT, SendMessage(dialog, WM_GETFONT, 0, 0), FALSE);
            if (row.combo)
                SendMessage(row.input, CB_SETITEMHEIGHT, WPARAM(-1), Px(32));
        }
        extent = y + Px(10);
        Scroll(offset);
    }
    void Scroll(int position)
    {
        RECT box{};
        GetClientRect(panel, &box);
        offset = std::clamp(position, 0, std::max(0, extent - int(box.bottom)));
        SCROLLINFO info{
            sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS, 0, extent - 1, UINT(box.bottom), offset, 0};
        SetScrollInfo(panel, SB_VERT, &info, TRUE);
        GetClientRect(panel, &box);
        int margin = Px(14);
        for (const auto& row : rows)
        {
            int y = row.y - offset, x = row.longLabel ? margin : Px(188);
            if (row.longLabel)
                MoveWindow(row.label, margin, y, box.right - 2 * margin, Px(90), TRUE);
            else
                MoveWindow(row.label, margin, y + Px(25) - row.labelHeight / 2, x - margin - Px(10),
                           row.labelHeight, TRUE);
            int center = y + row.height - Px(25);
            int width = box.right - x - margin;
            if (row.combo)
            {
                RECT r{};
                GetWindowRect(row.input, &r);
                MoveWindow(row.input, x, center - (r.bottom - r.top) / 2, width, Px(240), TRUE);
            }
            else
                MoveWindow(row.input, x + Px(10), center - Px(11), width - Px(20), Px(22), TRUE);
        }
        RedrawWindow(panel, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    void Reveal(HWND h)
    {
        if (!rows.empty() && rows.front().input == h && offset)
            return Scroll(0);
        RECT box{}, item{};
        if (!GetClientRect(panel, &box) || !GetWindowRect(h, &item))
            return;
        MapWindowPoints(nullptr, panel, reinterpret_cast<POINT*>(&item), 2);
        int delta = item.top < Px(10) ? item.top - Px(10) : std::max(0L, item.bottom + Px(10) - box.bottom);
        if (delta)
            Scroll(offset + delta);
    }
    void Paint(HWND h, HDC dc)
    {
        auto colors = controls::CurrentAppearance();
        COLORREF card = colors.highContrast ? colors.background
                        : colors.dark       ? RGB(39, 39, 42)
                                            : RGB(255, 255, 255);
        COLORREF edge = colors.highContrast ? colors.ink : colors.dark ? RGB(70, 70, 75) : RGB(220, 224, 230);
        int saved = SaveDC(dc);
        RECT r{};
        GetClientRect(h, &r);
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCBrushColor(dc, colors.background);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetDCPenColor(dc, edge);
        SetDCBrushColor(dc, card);
        auto frame = [&](HWND input, int x, int y, int width) {
            bool focused = GetFocus() == input;
            COLORREF border = focused ? (colors.dark ? RGB(67, 200, 223) : RGB(0, 117, 136)) : edge;
            if (invalid == input)
                border = colors.dark ? RGB(255, 146, 146) : RGB(185, 30, 30);
            SetDCPenColor(dc, colors.highContrast ? colors.ink : border);
            SetDCBrushColor(dc, colors.field);
            RoundRect(dc, x, y - Px(19), x + width, y + Px(19), Px(12), Px(12));
        };
        if (h == dialog)
        {
            RoundRect(dc, Px(16), Px(12), r.right - Px(16), Px(104), Px(16), Px(16));
            frame(GetDlgItem(h, 412), Px(204), Px(72), r.right - Px(234));
        }
        else
        {
            RoundRect(dc, 0, -offset, r.right, extent - offset, Px(16), Px(16));
            SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(dialog, WM_GETFONT, 0, 0)));
            SetTextColor(dc, colors.ink);
            SetBkMode(dc, TRANSPARENT);
            RECT title{Px(14), Px(10) - offset, r.right - Px(14), Px(40) - offset};

            DrawText(dc, heading.c_str(), -1, &title, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            for (const auto& row : rows)
                if (!row.combo)
                {
                    int x = row.longLabel ? Px(14) : Px(188);
                    frame(row.input, x, row.y - offset + row.height - Px(25), r.right - x - Px(14));
                }
        }
        RestoreDC(dc, saved);
    }
    static LRESULT CALLBACK Surface(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
    {
        auto& self = *reinterpret_cast<Configuration*>(data);
        if (msg == WM_NCDESTROY)
            RemoveWindowSubclass(h, Surface, id);
        bool pane = h == self.panel;
        if (msg == WM_ERASEBKGND || msg == WM_PRINTCLIENT)
        {
            self.Paint(h, reinterpret_cast<HDC>(w));
            return TRUE;
        }
        if (pane && msg == WM_PAINT)
        {
            PAINTSTRUCT paint{};
            auto dc = BeginPaint(h, &paint);
            self.Paint(h, dc);
            EndPaint(h, &paint);
            return 0;
        }
        if (msg == WM_CTLCOLORSTATIC)
        {
            auto c = controls::CurrentAppearance();
            auto dc = reinterpret_cast<HDC>(w);
            bool error = !pane && GetDlgCtrlID(reinterpret_cast<HWND>(l)) == 414;
            auto fill = error || c.highContrast ? c.background
                        : c.dark                ? RGB(39, 39, 42)
                                                : RGB(255, 255, 255);
            SetTextColor(dc, !error || c.highContrast ? c.ink
                             : c.dark                 ? RGB(255, 146, 146)
                                                      : RGB(185, 30, 30));
            SetDCBrushColor(dc, fill);
            SetBkColor(dc, fill);
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        if (msg == WM_MOUSEWHEEL && !self.rows.empty())
        {
            self.Scroll(self.offset - MulDiv(GET_WHEEL_DELTA_WPARAM(w), self.Px(50), WHEEL_DELTA));
            return 0;
        }
        if (pane && msg == WM_VSCROLL)
        {
            SCROLLINFO info{sizeof(info), SIF_ALL};
            GetScrollInfo(h, SB_VERT, &info);
            int next = self.offset;
            switch (LOWORD(w))
            {
            case SB_LINEUP:
                next -= self.Px(25);
                break;
            case SB_LINEDOWN:
                next += self.Px(25);
                break;
            case SB_PAGEUP:
                next -= int(info.nPage);
                break;
            case SB_PAGEDOWN:
                next += int(info.nPage);
                break;
            case SB_THUMBPOSITION:
            case SB_THUMBTRACK:
                next = info.nTrackPos;
                break;
            case SB_TOP:
                next = 0;
                break;
            case SB_BOTTOM:
                next = self.extent;
                break;
            default:
                return 0;
            }
            self.Scroll(next);
            return 0;
        }
        if (msg == WM_COMMAND && l)
        {
            auto child = reinterpret_cast<HWND>(l);
            int event = HIWORD(w);
            if (event == EN_SETFOCUS || event == CBN_SETFOCUS)
            {
                if (pane)
                    self.Reveal(child);
                InvalidateRect(h, nullptr, TRUE);
            }
            if (event == EN_KILLFOCUS)
                InvalidateRect(h, nullptr, TRUE);
            if (child == self.invalid && (event == EN_CHANGE || event == CBN_SELCHANGE))
            {
                self.invalid = nullptr;
                SetDlgItemText(self.dialog, 414, L"");
                InvalidateRect(h, nullptr, TRUE);
            }
        }
        return DefSubclassProc(h, msg, w, l);
    }
    void Init(HWND h)
    {
        dialog = h;
        heading = text(L"插件配置");
        panel = GetDlgItem(h, 413);
        controls::ThemeDialog(h);
        SetWindowText(h, (text(L"插件配置") + L" · " + entry.plugin.name).c_str());
        SetDlgItemText(h, 416, text(L"常规设置").c_str());
        SetDlgItemText(h, 411, text(L"VOFELO 中显示的名称").c_str());
        SetDlgItemText(h, 412, entry.name.c_str());
        SetDlgItemText(h, IDOK, text(L"保存").c_str());
        SetDlgItemText(h, IDCANCEL, text(L"取消").c_str());
        auto draft = JsonObject::Parse(entry.config);
        for (const auto& f : entry.plugin.fields)
            Add(f, draft);
        controls::ThemeDialog(panel);
        for (auto window : {dialog, panel})
            winrt::check_bool(SetWindowSubclass(window, Surface, 1, reinterpret_cast<DWORD_PTR>(this)));
        if (rows.empty())
            ShowWindow(panel, SW_HIDE);
        int height = rows.empty() ? 176 : 246;
        for (const auto& row : rows)
            height = std::min(600, height + (row.longLabel ? 144 : 50));
        RECT frame{0, 0, Px(620), Px(height)};
        AdjustWindowRectExForDpi(&frame, DWORD(GetWindowLongPtr(h, GWL_STYLE)), FALSE,
                                 DWORD(GetWindowLongPtr(h, GWL_EXSTYLE)), GetDpiForWindow(h));
        MONITORINFO monitor{sizeof(monitor)};
        winrt::check_bool(GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &monitor));
        auto work = monitor.rcWork;
        int width = std::min(frame.right - frame.left, work.right - work.left);
        int outer = std::min(frame.bottom - frame.top, work.bottom - work.top);
        SetWindowPos(h, nullptr, (work.left + work.right - width) / 2, (work.top + work.bottom - outer) / 2,
                     width, outer, SWP_NOZORDER | SWP_NOACTIVATE);
        Layout();
        SendDlgItemMessage(h, 412, EM_SETSEL, 0, 0);
        SetFocus(GetDlgItem(h, 412));
    }
    void Error(HWND input, const wchar_t* key)
    {
        invalid = input;
        SetDlgItemText(dialog, 414, text(key).c_str());
        SetFocus(input);
        if (GetParent(input) == panel)
            Reveal(input);
        RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    void Accept()
    {
        auto name = Value(GetDlgItem(dialog, 412));
        if (name.find_first_not_of(L" \t\r\n") == name.npos)
            return Error(GetDlgItem(dialog, 412), L"此项为必填项");
        // Recreate the draft on every attempt. A failed save must not retain a replacement secret.
        auto draft = JsonObject::Parse(entry.config);
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto& f = entry.plugin.fields[i];
            const auto& row = rows[i];
            if (row.combo)
            {
                int n = ComboBox_GetCurSel(row.input);
                if (n == CB_ERR)
                {
                    if (f.required)
                        return Error(row.input, L"此项为必填项");
                    continue;
                }
                if (f.type == L"boolean")
                    draft.SetNamedValue(f.key, JsonValue::CreateBooleanValue(n == 1));
                else
                    draft.SetNamedValue(f.key, JsonValue::CreateStringValue(f.options.at(n).second));
                continue;
            }
            auto value = Value(row.input);
            bool secret = f.type == L"secret";
            if (value.empty())
            {
                if (secret && draft.HasKey(f.key))
                    continue;
                if (f.required)
                    return Error(row.input, L"此项为必填项");
                if (draft.HasKey(f.key))
                    draft.Remove(f.key);
            }
            else if (f.type == L"number")
            {
                JsonValue number{nullptr};
                if (!JsonValue::TryParse(value, number) || number.ValueType() != JsonValueType::Number)
                    return Error(row.input, L"请输入有效数字");
                draft.SetNamedValue(f.key, number);
            }
            else
                draft.SetNamedValue(f.key,
                                    JsonValue::CreateStringValue(secret ? Protect(value, true) : value));
        }
        entry.config = draft.Stringify();
        entry.name = std::move(name);
        EndDialog(dialog, IDOK);
    }
    static INT_PTR CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_INITDIALOG)
            SetWindowLongPtr(h, GWLP_USERDATA, l);
        auto self = reinterpret_cast<Configuration*>(GetWindowLongPtr(h, GWLP_USERDATA));
        if (!self)
            return FALSE;
        try
        {
            if (msg == WM_INITDIALOG)
            {
                self->Init(h);
                return FALSE;
            }
            if (msg == WM_SIZE && self->panel && w != SIZE_MINIMIZED)
                self->Layout();
            if (msg == WM_COMMAND && LOWORD(w) == IDOK)
            {
                self->Accept();
                return TRUE;
            }
            if (msg == WM_COMMAND && LOWORD(w) == IDCANCEL)
            {
                EndDialog(h, IDCANCEL);
                return TRUE;
            }
        }
        catch (...)
        {
            if (msg == WM_INITDIALOG)
                EndDialog(h, -1);
            else
                SetDlgItemText(h, 414, self->text(L"服务配置无效").c_str());
            return TRUE;
        }
        return FALSE;
    }
};
} // namespace
bool ConfigureInstance(HWND owner, Instance& entry, const Text& text)
{
    Configuration edit{entry, text};
    auto result = DialogBoxParam(GetModuleHandle(nullptr), MAKEINTRESOURCE(410), owner, Configuration::Proc,
                                 reinterpret_cast<LPARAM>(&edit));
    if (result == -1)
        throw E_FAIL;
    return result == IDOK;
}
} // namespace vofelo::extensions
