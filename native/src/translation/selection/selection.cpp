#include <vofelo/translation/selection.hpp>
#include <algorithm>
#include <utility>
namespace vofelo::translation
{
namespace
{
class DesktopInput final : public SelectionInput
{
  public:
    ULONGLONG Now() const override
    {
        return GetTickCount64();
    }
    HWND Foreground() const override
    {
        return GetForegroundWindow();
    }
    bool ModifiersDown() const override
    {
        for (int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN})
            if (GetAsyncKeyState(key) < 0)
                return true;
        return false;
    }
    DWORD Sequence() const override
    {
        return GetClipboardSequenceNumber();
    }
    bool Copy() const override
    {
        INPUT keys[4]{};
        for (auto& key : keys)
            key.type = INPUT_KEYBOARD;
        keys[0].ki.wVk = keys[3].ki.wVk = VK_CONTROL;
        keys[1].ki.wVk = keys[2].ki.wVk = 'C';
        keys[2].ki.dwFlags = keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
        return SendInput(4, keys, sizeof(INPUT)) == 4;
    }
    std::optional<std::wstring> Read(HWND source, DWORD previous) const override
    {
        if (!OpenClipboard(nullptr))
            return std::nullopt;
        struct Close
        {
            ~Close()
            {
                CloseClipboard();
            }
        } close;
        DWORD owner = 0, pid = 0;
        GetWindowThreadProcessId(GetClipboardOwner(), &owner);
        GetWindowThreadProcessId(source, &pid);
        auto current = Sequence();
        if (!owner || owner != pid || !current || current == previous || source != Foreground())
            return L"";
        auto data = GetClipboardData(CF_UNICODETEXT);
        auto p = data ? static_cast<const wchar_t*>(GlobalLock(data)) : nullptr;
        if (!p)
            return L"";
        struct Unlock
        {
            HANDLE data;
            ~Unlock()
            {
                GlobalUnlock(data);
            }
        } unlock{data};
        return std::wstring(p, wcsnlen_s(p, std::min<size_t>(GlobalSize(data) / sizeof(wchar_t), 65536)));
    }
};
const DesktopInput desktop;
} // namespace
Selection::Selection() : Selection(desktop) {}
bool Selection::Begin()
{
    auto source = input_.Foreground();
    // Coalesce repeated hotkeys until this copy completes, including the modifier wait.
    if (active_ && source_ == source)
        return false;
    active_ = true;
    source_ = source;
    sent_ = false;
    deadline_ = input_.Now() + 1500;
    return true;
}
void Selection::Cancel()
{
    active_ = false;
    source_ = nullptr;
}
Selection::Result Selection::Poll(std::wstring& text)
{
    text.clear();
    if (!active_ || (source_ && input_.Foreground() != source_))
    {
        Cancel();
        return Result::Cancelled;
    }
    auto now = input_.Now();
    if (!source_ || now >= deadline_)
    {
        Cancel();
        return Result::Open;
    }
    if (!sent_)
    {
        if (input_.ModifiersDown())
            return Result::Waiting;
        serial_ = input_.Sequence();
        if (!serial_ || !input_.Copy())
        {
            Cancel();
            return Result::Open;
        }
        sent_ = true;
        deadline_ = now + 650;
        return Result::Waiting;
    }
    if (input_.Sequence() == serial_)
        return Result::Waiting;
    auto value = input_.Read(source_, serial_);
    if (!value)
        return Result::Waiting;
    if (input_.Foreground() != source_)
    {
        Cancel();
        return Result::Cancelled;
    }
    text = std::move(*value);
    Cancel();
    return Result::Open;
}
} // namespace vofelo::translation
