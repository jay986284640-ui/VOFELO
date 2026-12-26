#include <vofelo/controls/appearance.hpp>
#include <vofelo/extensions/manage.hpp>
#include <windowsx.h>
#include <commctrl.h>
#include <winhttp.h>
namespace vofelo::extensions
{
using namespace winrt::Windows::Data::Json;
Proxy ReadProxy(const std::wstring& settings)
{
    auto doc = JsonObject::Parse(settings);
    return {std::wstring(doc.GetNamedString(L"ProxyMode", L"System")),
            std::wstring(doc.GetNamedString(L"ProxyUrl", L"")),
            std::wstring(doc.GetNamedString(L"ProxyUsername", L"")),
            std::wstring(doc.GetNamedString(L"ProtectedProxyPassword", L""))};
}
std::wstring Proxy::Server() const
{
    if (mode == L"Direct" || mode == L"System")
        return {};
    URL_COMPONENTS c{sizeof(c)};
    c.dwHostNameLength = c.dwUrlPathLength = c.dwExtraInfoLength = DWORD(-1);
    if (mode != L"Custom" || address.empty() || address.find_first_of(L"@#?;=\\ \n\r\t") != address.npos ||
        address.find(L'\0') != address.npos || !WinHttpCrackUrl(address.c_str(), 0, 0, &c) ||
        c.nScheme != INTERNET_SCHEME_HTTP || !c.dwHostNameLength || !c.nPort || c.dwExtraInfoLength ||
        c.dwUrlPathLength > 1)
        throw E_INVALIDARG;
    return std::wstring(c.lpszHostName, c.dwHostNameLength) + L":" + std::to_wstring(c.nPort);
}
namespace
{
struct Form
{
    std::wstring& settings;
    Text text;
    Proxy value;
    static INT_PTR CALLBACK Dialog(HWND dlg, UINT msg, WPARAM w, LPARAM l)
    {
        if (msg == WM_INITDIALOG)
            SetWindowLongPtr(dlg, DWLP_USER, l);
        auto self = reinterpret_cast<Form*>(GetWindowLongPtr(dlg, DWLP_USER));
        if (!self)
            return FALSE;
        auto& p = self->value;
        auto box = GetDlgItem(dlg, 421);
        auto refresh = [&] {
            for (int i = 422; i <= 427; ++i)
                EnableWindow(GetDlgItem(dlg, i), ComboBox_GetCurSel(box) == 2);
        };
        try
        {
            if (msg == WM_INITDIALOG)
            {
                controls::ThemeDialog(dlg);
                auto label = [&](int id, const wchar_t* key) {
                    SetDlgItemText(dlg, id, self->text(key).c_str());
                };
                SetWindowText(dlg, self->text(L"网络代理").c_str());
                label(424, L"用户名（可选）");
                label(426, L"密码（可选）");
                label(428, L"连接方式");
                label(429, L"点击“保存全部配置”后生效");
                label(IDOK, L"应用更改");
                label(IDCANCEL, L"取消");
                ComboBox_AddString(box, self->text(L"系统代理").c_str());
                ComboBox_AddString(box, self->text(L"不使用代理").c_str());
                ComboBox_AddString(box, self->text(L"手动代理（HTTP）").c_str());
                ComboBox_SetCurSel(box, p.mode == L"Direct" ? 1 : p.mode == L"System" ? 0 : 2);
                SetDlgItemText(dlg, 423, p.address.c_str());
                SetDlgItemText(dlg, 425, p.user.c_str());
                SendDlgItemMessage(dlg, 423, EM_SETCUEBANNER, 0,
                                   reinterpret_cast<LPARAM>(L"http://127.0.0.1:8080"));
                if (!p.password.empty())
                    SendDlgItemMessage(dlg, 427, EM_SETCUEBANNER, 0,
                                       reinterpret_cast<LPARAM>(self->text(L"已配置，留空保留原值").c_str()));
                refresh();
                return TRUE;
            }
            if (msg != WM_COMMAND)
                return FALSE;
            if (LOWORD(w) == IDCANCEL)
            {
                EndDialog(dlg, 0);
                return TRUE;
            }
            if (LOWORD(w) == 421)
            {
                refresh();
                return TRUE;
            }
            if (LOWORD(w) != IDOK)
                return FALSE;
            auto read = [&](int id) {
                auto edit = GetDlgItem(dlg, id);
                std::wstring s(size_t(GetWindowTextLength(edit)) + 1, 0);
                s.resize(GetWindowText(edit, s.data(), int(s.size())));
                return s;
            };
            int index = ComboBox_GetCurSel(box);
            Proxy next = p;
            next.mode = index == 0 ? L"System" : index == 1 ? L"Direct" : L"Custom";
            if (index == 2)
            {
                next.address = read(423);
                next.user = read(425);
                auto password = read(427);
                next.Server();
                if (next.user.empty() && !password.empty())
                {
                    MessageBox(dlg, self->text(L"请填写代理用户名，或清空密码以使用匿名代理。").c_str(),
                               L"VOFELO", MB_ICONWARNING);
                    return TRUE;
                }
                if (next.user.empty() || next.user != p.user || next.address != p.address ||
                    !password.empty())
                    next.password = Protect(password, true, true);
            }
            auto doc = JsonObject::Parse(self->settings);
            auto put = [&](auto key, const auto& v) {
                doc.SetNamedValue(key, JsonValue::CreateStringValue(v));
            };
            put(L"ProxyMode", next.mode);
            put(L"ProxyUrl", next.address);
            put(L"ProxyUsername", next.user);
            put(L"ProtectedProxyPassword", next.password);
            self->settings = doc.Stringify();
            EndDialog(dlg, 1);
            return TRUE;
        }
        catch (...)
        {
            MessageBox(dlg, L"HTTP  ·  http://127.0.0.1:8080", L"VOFELO", MB_ICONWARNING);
            return TRUE;
        }
    }
};
} // namespace
void EditProxy(HWND owner, std::wstring& retained, Text text)
{
    Form form{retained, text, ReadProxy(retained)};
    DialogBoxParam(GetModuleHandle(nullptr), MAKEINTRESOURCE(420), owner, Form::Dialog,
                   reinterpret_cast<LPARAM>(&form));
}
} // namespace vofelo::extensions
