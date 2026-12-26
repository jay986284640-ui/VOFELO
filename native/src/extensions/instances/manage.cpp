#include "configure.hpp"
#include <vofelo/controls/appearance.hpp>
#include <vofelo/controls/toolbar.hpp>
#include <vofelo/extensions/migration.hpp>
#include <objbase.h>
#include <windowsx.h>
#include <commdlg.h>
#include <algorithm>
#include <commctrl.h>
#include <utility>
#include <future>
namespace vofelo::extensions
{
using namespace winrt::Windows::Data::Json;
namespace
{
std::wstring NewKey()
{
    GUID id{};
    winrt::check_hresult(CoCreateGuid(&id));
    wchar_t name[40]{};
    StringFromGUID2(id, name, 40);
    return name;
}
struct PreviewDialog
{
    const Text& text;
    const LegacyPreview& preview;
    static INT_PTR CALLBACK Proc(HWND dlg, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_INITDIALOG)
        {
            controls::ThemeDialog(dlg);
            auto& self = *reinterpret_cast<PreviewDialog*>(l);
            try
            {
                SetWindowText(dlg, self.text(L"导入旧版服务设置").c_str());
                SetDlgItemText(dlg, IDOK, self.text(L"应用更改").c_str());
                SetDlgItemText(dlg, IDCANCEL, self.text(L"取消").c_str());
                EnableWindow(GetDlgItem(dlg, IDOK), self.preview.changed);
                if (!SetDlgItemText(dlg, 431, self.preview.report.c_str()))
                    throw E_FAIL;
                SetFocus(GetDlgItem(dlg, IDCANCEL));
            }
            catch (...)
            {
                EndDialog(dlg, IDCANCEL);
            }
            return FALSE;
        }
        if (msg == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL))
        {
            EndDialog(dlg, LOWORD(w));
            return TRUE;
        }
        return FALSE;
    }
};
struct Manager
{
    fs::path base;
    Text text;
    std::vector<Instance> list;
    int index = 0;
    int dragging = -1;
    static UINT DragMessage()
    {
        static const UINT value = RegisterWindowMessage(DRAGLISTMSGSTRING);
        return value;
    }
    void PreviewRow(HWND dlg, HWND box, POINT pointer)
    {
        RECT bounds{}, row{};
        if (dragging < 0 || ListBox_GetItemRect(box, dragging, &row) == LB_ERR ||
            !GetClientRect(box, &bounds))
            return;
        ScreenToClient(box, &pointer);
        auto preview = GetDlgItem(dlg, 420);
        if (!PtInRect(&bounds, pointer))
        {
            if (preview)
                ShowWindow(preview, SW_HIDE);
            return;
        }
        if (!preview)
        {
            auto length = ListBox_GetTextLen(box, dragging);
            if (length <= 0)
                return;
            std::wstring label(size_t(length) + 1, 0);
            ListBox_GetText(box, dragging, label.data());
            preview = CreateWindowEx(0, L"STATIC", label.c_str(),
                                     WS_CHILD | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 0, 0, 0,
                                     dlg, reinterpret_cast<HMENU>(420), GetModuleHandle(nullptr), nullptr);
            if (!preview)
                return;
            SendMessage(preview, WM_SETFONT, SendMessage(box, WM_GETFONT, 0, 0), FALSE);
        }
        auto height = std::min(row.bottom - row.top, bounds.bottom);
        auto y = std::clamp(pointer.y - height / 2, 0L, bounds.bottom - height);
        RECT at{0, y, bounds.right, y + height};
        MapWindowPoints(box, dlg, reinterpret_cast<POINT*>(&at), 2);
        SetWindowPos(preview, HWND_TOP, at.left, at.top, at.right - at.left, height,
                     SWP_SHOWWINDOW | SWP_NOACTIVATE);
    }
    INT_PTR Drag(HWND dlg, DRAGLISTINFO& drag)
    {
        auto box = GetDlgItem(dlg, 401);
        int row = LBItemFromPt(box, drag.ptCursor, drag.uNotification == DL_DRAGGING);
        LRESULT response = 0;
        switch (drag.uNotification)
        {
        case DL_BEGINDRAG:
            dragging = row;
            response = row >= 0;
            break;
        case DL_DRAGGING:
            DrawInsert(dlg, box, row);
            PreviewRow(dlg, box, drag.ptCursor);
            response = row >= 0 ? DL_MOVECURSOR : DL_STOPCURSOR;
            break;
        case DL_CANCELDRAG:
        case DL_DROPPED: {
            if (auto preview = GetDlgItem(dlg, 420))
                DestroyWindow(preview);
            DrawInsert(dlg, box, -1);
            int start = std::exchange(dragging, -1);
            if (drag.uNotification == DL_DROPPED)
                Move(dlg, start, row);
            break;
        }
        }
        SetWindowLongPtr(dlg, DWLP_MSGRESULT, response);
        return TRUE;
    }
    std::future<std::vector<Instance>> pending;
    void Label(HWND dialog, int id, const wchar_t* key)
    {
        SetDlgItemText(dialog, id, text(key).c_str());
    }
    static constexpr const wchar_t* kinds[] = {L"", L"translate", L"recognize", L"tts", L"collection"};
    static constexpr const wchar_t* categories[] = {L"全部", L"翻译", L"文字识别", L"语音合成", L"单词本"};
    int category = 0;
    // Filtered rows refer to slots in the full list. Hidden services retain their slots.
    std::vector<int> visible;
    std::wstring Kind(const Plugin& plugin) const
    {
        for (int i = 1; i < 5; ++i)
            if (plugin.kind == kinds[i])
                return text(categories[i]);
        return {};
    }
    std::wstring State(const Instance& item) const
    {
        return text(item.retained               ? L"已卸载，配置已保留"
                    : item.deferredEnabled      ? L"仅标准版可用"
                    : item.plugin.entry.empty() ? L"插件资源缺失或损坏"
                    : item.enabled              ? L"已启用"
                                                : L"已禁用");
    }
    void DrawRow(HWND dialog, const DRAWITEMSTRUCT& draw) const
    {
        if (draw.itemID >= visible.size() || visible[draw.itemID] >= int(list.size()))
            return;
        const auto& item = list.at(visible[draw.itemID]);
        auto status = State(item), detail = Kind(item.plugin);
        if (!detail.empty())
            detail += L"  ·  ";
        detail += item.plugin.version;
        auto c = controls::CurrentAppearance();
        bool selected = draw.itemState & ODS_SELECTED;
        bool rtl = GetWindowLongPtr(dialog, GWL_EXSTYLE) & WS_EX_LAYOUTRTL;
        auto dc = draw.hDC;
        auto saved = SaveDC(dc);
        auto px = [&](int v) { return MulDiv(v, GetDpiForWindow(dialog), 96); };
        auto r = draw.rcItem;
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, c.field);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        InflateRect(&r, -px(4), -px(3));
        auto accent = c.dark ? RGB(67, 200, 223) : RGB(0, 117, 136);
        auto ink = c.ink, muted = c.dark ? RGB(193, 193, 201) : RGB(91, 94, 101);
        auto face = c.dark ? RGB(39, 39, 42) : RGB(255, 255, 255);
        auto edge = c.dark ? RGB(70, 70, 75) : RGB(221, 224, 230);
        if (selected)
        {
            edge = accent;
            face = c.dark ? RGB(25, 62, 70) : RGB(221, 244, 247);
        }
        if (c.highContrast)
        {
            face = GetSysColor(selected ? COLOR_HIGHLIGHT : COLOR_WINDOW);
            ink = muted = accent = edge = GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT);
        }
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCBrushColor(dc, face);
        SetDCPenColor(dc, edge);
        RoundRect(dc, r.left, r.top, r.right, r.bottom, px(12), px(12));
        if ((draw.itemState & ODS_FOCUS) && !(draw.itemState & ODS_NOFOCUSRECT))
        {
            auto focus = r;
            InflateRect(&focus, -px(3), -px(3));
            DrawFocusRect(dc, &focus);
        }
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(draw.hwndItem, WM_GETFONT, 0, 0)));
        SetBkMode(dc, TRANSPARENT);
        int mid = (r.top + r.bottom) / 2, pad = px(15);
        SIZE size{};
        GetTextExtentPoint32(dc, status.c_str(), int(status.size()), &size);
        int reserve = std::min((r.right - r.left) * 2 / 3, size.cx + pad * 2);
        RECT state{rtl ? r.left + pad : r.right - reserve, r.top, rtl ? r.left + reserve : r.right - pad,
                   r.bottom};
        RECT name{rtl ? r.left + reserve : r.left + pad, r.top + px(2),
                  rtl ? r.right - pad : r.right - reserve, mid};
        RECT meta{name.left, mid, name.right, r.bottom - px(2)};
        UINT flags = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS;
        SetTextColor(dc, item.enabled ? accent : muted);
        DrawText(dc, status.c_str(), -1, &state, flags | (rtl ? DT_RTLREADING : DT_RIGHT));
        if (rtl)
            flags |= DT_RIGHT | DT_RTLREADING;
        SetTextColor(dc, ink);
        DrawText(dc, item.name.c_str(), -1, &name, flags);
        SetTextColor(dc, muted);
        DrawText(dc, detail.c_str(), -1, &meta, flags);
        RestoreDC(dc, saved);
    }
    void Refresh(HWND dlg)
    {
        auto box = GetDlgItem(dlg, 401);
        CheckRadioButton(dlg, 440, 444, 440 + category);
        ListBox_ResetContent(box);
        visible.clear();
        int selected = 0;
        for (int i = 0; i < int(list.size()); ++i)
        {
            const auto& item = list[i];
            if (category && item.plugin.kind != kinds[category])
                continue;
            if (i == index)
                selected = int(visible.size());
            visible.push_back(i);
            auto kind = Kind(item.plugin);
            auto name = State(item) + L" · " + (kind.empty() ? L"" : kind + L" · ") + item.name + L"   " +
                        item.plugin.version;
            if (ListBox_AddString(box, name.c_str()) < 0)
                throw E_FAIL;
        }
        index = visible.empty() ? -1 : visible[selected];
        ListBox_SetCurSel(box, visible.empty() ? -1 : selected);
        ShowWindow(box, visible.empty() ? SW_HIDE : SW_SHOWNA);
        ShowWindow(GetDlgItem(dlg, 445), visible.empty() ? SW_SHOWNA : SW_HIDE);
        Selection(dlg);
    }
    void Move(HWND dlg, int from, int to)
    {
        if (from < 0 || to < 0 || from >= int(visible.size()) || to >= int(visible.size()) || from == to)
            return;
        auto next = list;
        int step = to > from ? 1 : -1;
        for (int i = from; i != to; i += step)
            std::swap(next[visible[i]], next[visible[i + step]]);
        Save(base, next);
        list.swap(next);
        index = visible[to];
        Refresh(dlg);
    }
    bool Alternative(const Instance& other) const
    {
        const auto& active = list.at(index);
        return active.enabled && !other.enabled && !other.plugin.entry.empty() &&
               active.plugin.id == other.plugin.id && active.plugin.kind == other.plugin.kind &&
               active.plugin.version != other.plugin.version;
    }
    void Selection(HWND dlg)
    {
        bool selected = index >= 0 && index < int(list.size());
        bool available = selected && !list.at(index).plugin.entry.empty();
        for (int id : {403, 404, 407})
            EnableWindow(GetDlgItem(dlg, id), available);
        Label(dlg, 404, selected && list.at(index).enabled ? L"禁用" : L"启用");
        auto row = ListBox_GetCurSel(GetDlgItem(dlg, 401));
        EnableWindow(GetDlgItem(dlg, 405), selected && row > 0);
        EnableWindow(GetDlgItem(dlg, 406), selected && row + 1 < int(visible.size()));
        EnableWindow(GetDlgItem(dlg, 408), selected);
        EnableWindow(GetDlgItem(dlg, 409), index >= 0 && std::ranges::any_of(list, [&](const auto& other) {
                                               return Alternative(other);
                                           }));
    }
    void Switch(HWND dlg)
    {
        auto menu = CreatePopupMenu();
        if (!menu)
            throw E_FAIL;
        for (size_t i = 0; i < list.size(); ++i)
            if (Alternative(list[i]))
            {
                auto label = list[i].name + L" · " + list[i].plugin.version;
                AppendMenu(menu, MF_STRING, i + 1, label.c_str());
            }
        RECT r{};
        GetWindowRect(GetDlgItem(dlg, 409), &r);
        int choice =
            GetMenuItemCount(menu) == 1
                ? int(GetMenuItemID(menu, 0))
                : TrackPopupMenu(
                      menu,
                      TPM_RETURNCMD |
                          ((GetWindowLongPtr(dlg, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) ? TPM_LAYOUTRTL : 0),
                      r.left, r.bottom, 0, dlg, nullptr);
        DestroyMenu(menu);
        if (!choice)
            return;
        const auto& target = list.at(choice - 1);
        auto prompt = text(L"切换版本") + L"\n" + list.at(index).name + L" · " +
                      list.at(index).plugin.version + L" → " + target.name + L" · " + target.plugin.version +
                      L"\n" + text(L"各版本保留自己的配置和凭据。");
        if (MessageBox(dlg, prompt.c_str(), L"VOFELO", MB_YESNO | MB_DEFBUTTON2) != IDYES)
            return;
        if (!SetTimer(dlg, 1, 60, nullptr))
            throw E_FAIL;
        try
        {
            pending = std::async(std::launch::async,
                                 [items = list, root = base, from = index, to = choice - 1]() mutable {
                                     winrt::init_apartment();
                                     struct Apartment
                                     {
                                         ~Apartment()
                                         {
                                             winrt::uninit_apartment();
                                         }
                                     } apartment;
                                     SwitchVersion(root, items, from, to);
                                     return std::move(items);
                                 });
        }
        catch (...)
        {
            KillTimer(dlg, 1);
            throw;
        }
        EnableWindow(dlg, FALSE);
        SetWindowText(dlg, text(L"正在检查插件版本").c_str());
    }
    void Poll(HWND dlg)
    {
        if (!pending.valid() || pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        KillTimer(dlg, 1);
        EnableWindow(dlg, TRUE);
        SetWindowText(dlg, text(L"外接服务").c_str());
        try
        {
            list = pending.get();
        }
        catch (...)
        {
            MessageBox(dlg, text(L"版本切换失败，原服务保持不变").c_str(), L"VOFELO", MB_ICONWARNING);
        }
        Refresh(dlg);
    }
    void Import(HWND dlg)
    {
        wchar_t file[32768]{};
        OPENFILENAME f{sizeof(f)};
        f.hwndOwner = dlg;
        f.lpstrFile = file;
        f.nMaxFile = 32768;
        f.lpstrFilter = L"VOFELO (*.vofplugin)\0*.vofplugin\0Pot (*.potext)\0*.potext\0";
        f.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetOpenFileName(&f))
            return;
        if (_wcsicmp(fs::path(file).extension().c_str(), L".potext") == 0)
        {
            auto notice = text(L"旧版 .potext 无法安装。请使用 .vofplugin，或在标准版导入旧版服务设置。");
            MessageBox(dlg, notice.c_str(), L"VOFELO", MB_ICONINFORMATION);
            return;
        }
        Install(
            file, base,
            [&](const Plugin& p, size_t total) {
                auto detail = std::wstring(file) + L"\n" + p.id + L" · " + p.version + L" · " + p.runtime +
                              L" · " + std::to_wstring(total) + L" B\n";
                if (p.runtime == L"native")
                    detail += text(L"原生插件可以访问本机文件和网络。") + L"\n";
                for (auto& origin : p.origins)
                    detail += origin + L"\n";
                for (auto& dep : p.shared)
                    detail += dep.id + L" · " + dep.version + L" · win-x64 · +" +
                              std::to_wstring(dep.installed ? 0 : dep.bytes) + L" B\n";
                for (auto& dep : p.dependencies)
                    detail += dep + L"\n";
                detail += text(L"本地插件，来源未经验证。允许安装吗？");
                return MessageBox(dlg, detail.c_str(), L"VOFELO",
                                  MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES;
            },
            {},
            [&](const Plugin& plugin) {
                index = int(Publish(base, list, plugin, NewKey()));
                if (category && list.at(index).plugin.kind != kinds[category])
                    category = 0;
            });
    }
    void Command(HWND dlg, int id)
    {
        if (id == 402)
        {
            Import(dlg);
            Refresh(dlg);
            return;
        }
        if (id == 405 || id == 406)
        {
            int row = ListBox_GetCurSel(GetDlgItem(dlg, 401));
            Move(dlg, row, row + (id == 405 ? -1 : 1));
            return;
        }
        if (id == 409)
        {
            Switch(dlg);
            return;
        }
        if (id == 418)
        {
            auto preview = PreviewLegacy(base, list, text);
            PreviewDialog dialog{text, preview};
            auto answer = DialogBoxParam(GetModuleHandle(nullptr), MAKEINTRESOURCE(430), dlg,
                                         PreviewDialog::Proc, reinterpret_cast<LPARAM>(&dialog));
            if (answer == -1)
                throw E_FAIL;
            if (answer == IDOK && preview.changed)
            {
                Save(base, preview.proposed);
                list.swap(preview.proposed);
                Refresh(dlg);
            }
            return;
        }
        if (id == 419)
        {
            bool asked = false;
            CleanRuntimes(base, [&](size_t bytes) {
                asked = true;
                auto prompt = text(L"清理未使用的共享组件") + L" · " + std::to_wstring(bytes) + L" B?";
                return MessageBox(dlg, prompt.c_str(), L"VOFELO", MB_YESNO | MB_DEFBUTTON2) == IDYES;
            });
            if (!asked)
                MessageBox(dlg, text(L"没有可清理的共享组件").c_str(), L"VOFELO", MB_ICONINFORMATION);
            return;
        }
        if (index >= 0 && index < int(list.size()))
        {
            auto& item = list.at(index);
            if (item.plugin.entry.empty() && (id == 403 || id == 404 || id == 407))
                return;
            if (id == 403 && !ConfigureInstance(dlg, item, text))
                return;
            if (id == 404)
            {
                if (!item.enabled)
                {
                    if (item.plugin.entry.empty())
                        throw E_INVALIDARG;
                    auto config = JsonObject::Parse(item.config);
                    for (const auto& field : item.plugin.fields)
                        if (field.required && !config.HasKey(field.key))
                            throw E_INVALIDARG;
                }
                item.enabled = !item.enabled;
            }
            if (id == 407)
            {
                Instance copy{item.plugin, NewKey(), item.name + L" (2)", L"{}", false, item.bundled};
                list.push_back(std::move(copy));
                index = int(list.size()) - 1;
            }
            if (id == 408)
            {
                auto prompt = text(L"删除") + L" " + item.name + L" · " + item.plugin.version + L"?\n";
                const bool choice = CanRetain(list, index);
                prompt += choice ? text(L"保留设置和凭据吗？选择“否”将一并删除。")
                                 : text(L"此实例的设置和凭据也将删除。");
                const auto answer =
                    MessageBox(dlg, prompt.c_str(), L"VOFELO",
                               choice ? MB_YESNOCANCEL | MB_DEFBUTTON3 : MB_YESNO | MB_DEFBUTTON2);
                if (answer != IDYES && !(choice && answer == IDNO))
                    return;
                if (!Remove(base, list, index, choice && answer == IDYES))
                    MessageBox(dlg, text(L"插件正在使用，请稍后再试").c_str(), L"VOFELO", MB_ICONINFORMATION);
                Refresh(dlg);
                return;
            }
        }
        Save(base, list);
        Refresh(dlg);
    }
    static INT_PTR CALLBACK Proc(HWND dlg, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_INITDIALOG)
            SetWindowLongPtr(dlg, GWLP_USERDATA, l);
        auto self = reinterpret_cast<Manager*>(GetWindowLongPtr(dlg, GWLP_USERDATA));
        if (!self)
            return FALSE;
        try
        {
            if (self->pending.valid() && msg != WM_DRAWITEM)
            {
                if (msg == WM_TIMER)
                    self->Poll(dlg);
                return msg == WM_TIMER || msg == WM_CLOSE || msg == WM_COMMAND || msg == DragMessage();
            }
            if (msg == WM_CTLCOLORSTATIC && GetDlgCtrlID(reinterpret_cast<HWND>(l)) == 420)
            {
                auto dc = reinterpret_cast<HDC>(w);
                SetTextColor(dc, GetSysColor(COLOR_HIGHLIGHTTEXT));
                SetBkColor(dc, GetSysColor(COLOR_HIGHLIGHT));
                return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_HIGHLIGHT));
            }
            if (msg == WM_DRAWITEM && w == 401)
            {
                self->DrawRow(dlg, *reinterpret_cast<DRAWITEMSTRUCT*>(l));
                return TRUE;
            }
            if (msg == WM_INITDIALOG || msg == WM_SIZE)
                SendDlgItemMessage(dlg, 401, LB_SETITEMHEIGHT, 0, MulDiv(58, GetDpiForWindow(dlg), 96));
            if (msg == DragMessage())
                return self->Drag(dlg, *reinterpret_cast<DRAGLISTINFO*>(l));
            if (msg == WM_INITDIALOG)
            {
                controls::ThemeDialog(dlg, 420);
                MakeDragList(GetDlgItem(dlg, 401));
                for (int i = 0; i < 5; ++i)
                {
                    self->Label(dlg, 440 + i, categories[i]);
                    controls::HeaderButton(GetDlgItem(dlg, 440 + i), controls::Icon::Text);
                }
                controls::Toolbar(dlg);
                self->Label(dlg, 445, L"暂无服务，请添加插件");
                const wchar_t* labels[] = {L"添加插件", L"插件配置", L"启用", L"上移",
                                           L"下移",     L"新增实例", L"删除"};
                SetWindowText(dlg, self->text(L"外接服务").c_str());
                for (int i = 0; i < 7; ++i)
                    self->Label(dlg, 402 + i, labels[i]);
                self->Label(dlg, 409, L"切换版本");
                self->Label(dlg, 418, L"导入旧版服务设置");
                self->Label(dlg, 419, L"清理未使用的共享组件");
                self->Label(dlg, IDCANCEL, L"关闭");
                self->Refresh(dlg);
                return TRUE;
            }
            if (msg != WM_COMMAND)
                return FALSE;
            auto id = LOWORD(w);
            if (id == IDCANCEL)
            {
                EndDialog(dlg, 0);
                return TRUE;
            }
            if (id >= 440 && id <= 444 && HIWORD(w) == BN_CLICKED)
            {
                self->category = id - 440;
                self->Refresh(dlg);
                return TRUE;
            }
            if (id == 401 && (HIWORD(w) == LBN_SELCHANGE || HIWORD(w) == LBN_DBLCLK))
            {
                auto row = ListBox_GetCurSel(GetDlgItem(dlg, 401));
                if (row < 0 || row >= int(self->visible.size()))
                    return TRUE;
                self->index = self->visible[row];
                self->Selection(dlg);
                if (HIWORD(w) != LBN_DBLCLK || !IsWindowEnabled(GetDlgItem(dlg, 403)))
                    return TRUE;
                id = 403;
            }
            if ((id < 402 || id > 409) && id != 418 && id != 419)
                return FALSE;
            auto old = self->list;
            int previous = self->index;
            try
            {
                self->Command(dlg, id);
            }
            catch (...)
            {
                self->list = std::move(old);
                self->index = previous;
                self->Refresh(dlg);
                if (id != 402)
                    throw;
                MessageBox(dlg, self->text(L"插件包或依赖不可用，请检查版本和安装来源").c_str(), L"VOFELO",
                           MB_ICONWARNING);
            }
            return TRUE;
        }
        catch (...)
        {
            MessageBox(dlg, self->text(L"服务配置无效").c_str(), L"VOFELO", MB_ICONWARNING);
            return TRUE;
        }
    }
};
} // namespace
void Manage(HWND owner, const fs::path& base, Text text)
{
    Manager manager{base, text, Load(base)};
    DialogBoxParam(GetModuleHandle(nullptr), MAKEINTRESOURCE(400), owner, Manager::Proc,
                   reinterpret_cast<LPARAM>(&manager));
}
} // namespace vofelo::extensions
