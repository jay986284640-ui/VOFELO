#include <vofelo/shortcuts/bindings.hpp>
#include <algorithm>
#include <cwctype>
#include <string_view>

namespace vofelo::shortcuts
{
Bindings Defaults()
{
    return {{{L"Ctrl+D1"}, {L"Ctrl+D2"}, {L"Ctrl+D3"}, {L"Ctrl+D4"}}};
}

namespace
{
struct Name
{
    UINT code;
    const wchar_t* name;
};
constexpr Name kKeys[] = {{VK_SNAPSHOT, L"PrintScreen"},
                          {VK_PAUSE, L"Pause"},
                          {VK_HOME, L"Home"},
                          {VK_END, L"End"},
                          {VK_SPACE, L"Space"},
                          {VK_LEFT, L"Left"},
                          {VK_RIGHT, L"Right"},
                          {VK_UP, L"Up"},
                          {VK_DOWN, L"Down"},
                          {VK_PRIOR, L"PageUp"},
                          {VK_NEXT, L"PageDown"},
                          {VK_INSERT, L"Insert"},
                          {VK_RETURN, L"Enter"},
                          {VK_MULTIPLY, L"Multiply"},
                          {VK_DIVIDE, L"Divide"},
                          {VK_ADD, L"Add"},
                          {VK_SUBTRACT, L"Subtract"},
                          {VK_DECIMAL, L"Decimal"},
                          {VK_CAPITAL, L"CapsLock"},
                          {VK_SCROLL, L"Scroll"},
                          {VK_NUMLOCK, L"NumLock"},
                          {VK_OEM_PLUS, L"OemPlus"},
                          {VK_OEM_MINUS, L"OemMinus"},
                          {VK_OEM_COMMA, L"OemComma"},
                          {VK_OEM_PERIOD, L"OemPeriod"},
                          {VK_OEM_1, L"Oem1"},
                          {VK_OEM_2, L"Oem2"},
                          {VK_OEM_3, L"Oem3"},
                          {VK_OEM_4, L"Oem4"},
                          {VK_OEM_5, L"Oem5"},
                          {VK_OEM_6, L"Oem6"},
                          {VK_OEM_7, L"Oem7"},
                          {VK_SNAPSHOT, L"Snapshot"},
                          {VK_RETURN, L"Return"},
                          {VK_PRIOR, L"Prior"},
                          {VK_NEXT, L"Next"},
                          {VK_OEM_1, L"OemSemicolon"},
                          {VK_OEM_2, L"OemQuestion"},
                          {VK_OEM_3, L"OemTilde"},
                          {VK_OEM_4, L"OemOpenBrackets"},
                          {VK_OEM_5, L"OemPipe"},
                          {VK_OEM_6, L"OemCloseBrackets"},
                          {VK_OEM_7, L"OemQuotes"}};
std::wstring KeyName(UINT code)
{
    if (code >= 'A' && code <= 'Z')
        return std::wstring(1, static_cast<wchar_t>(code));
    if (code >= '0' && code <= '9')
        return L"D" + std::to_wstring(code - '0');
    if (code >= VK_F1 && code <= VK_F24)
        return L"F" + std::to_wstring(code - VK_F1 + 1);
    if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9)
        return L"NumPad" + std::to_wstring(code - VK_NUMPAD0);
    for (auto entry : kKeys)
        if (entry.code == code)
            return entry.name;
    return {};
}
} // namespace
bool IsModifier(UINT key)
{
    return key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU || key == VK_LWIN || key == VK_RWIN ||
           (key >= VK_LSHIFT && key <= VK_RMENU);
}
Key FromKeyboard(UINT code)
{
    auto down = [](int k) { return GetKeyState(k) < 0; };
    UINT mods = 0;
    if (down(VK_CONTROL))
        mods |= MOD_CONTROL;
    if (down(VK_MENU))
        mods |= MOD_ALT;
    if (down(VK_SHIFT))
        mods |= MOD_SHIFT;
    if (down(VK_LWIN) || down(VK_RWIN))
        mods |= MOD_WIN;
    return {code, mods};
}
std::wstring Format(Key key)
{
    auto suffix = KeyName(key.code);
    if (suffix.empty())
        return {};
    std::wstring text;
    if (key.modifiers & MOD_CONTROL)
        text += L"Ctrl+";
    if (key.modifiers & MOD_ALT)
        text += L"Alt+";
    if (key.modifiers & MOD_SHIFT)
        text += L"Shift+";
    if (key.modifiers & MOD_WIN)
        text += L"Win+";
    return text + suffix;
}
std::optional<Key> Parse(std::wstring text)
{
    std::erase_if(text, [](wchar_t c) { return iswspace(c) != 0; });
    UINT mods = 0;
    for (;;)
    {
        auto pos = text.find(L'+');
        if (pos == std::wstring::npos)
            break;
        auto prefix = text.substr(0, pos);
        UINT mod = 0;
        if (!_wcsicmp(prefix.c_str(), L"Ctrl"))
            mod = MOD_CONTROL;
        else if (!_wcsicmp(prefix.c_str(), L"Alt"))
            mod = MOD_ALT;
        else if (!_wcsicmp(prefix.c_str(), L"Shift"))
            mod = MOD_SHIFT;
        else if (!_wcsicmp(prefix.c_str(), L"Win"))
            mod = MOD_WIN;
        else
            return {};
        if (mods & mod)
            return {};
        mods |= mod;
        text.erase(0, pos + 1);
    }
    if (text.empty())
        return {};
    if (text.size() == 1 && text[0] >= L'0' && text[0] <= L'9')
        return Key{text[0], mods};
    for (auto entry : kKeys)
        if (!_wcsicmp(entry.name, text.c_str()))
            return Key{entry.code, mods};
    for (UINT code = '0'; code <= VK_F24; ++code)
        if (!_wcsicmp(KeyName(code).c_str(), text.c_str()))
            return Key{code, mods};
    return {};
}
} // namespace vofelo::shortcuts
