#include <vofelo/translation/selection.hpp>
#include <cstdio>
namespace
{
using namespace vofelo::translation;
struct Input final : SelectionInput
{
    ULONGLONG now = 0;
    HWND source = HWND_TOPMOST;
    bool held = true, allowed = true, busy = false;
    DWORD serial = 12;
    mutable int copies = 0, reads = 0;
    std::wstring content = L"previous";
    ULONGLONG Now() const override
    {
        return now;
    }
    HWND Foreground() const override
    {
        return source;
    }
    bool ModifiersDown() const override
    {
        return held;
    }
    DWORD Sequence() const override
    {
        return serial;
    }
    bool Copy() const override
    {
        ++copies;
        return allowed;
    }
    std::optional<std::wstring> Read(HWND hwnd, DWORD before) const override
    {
        ++reads;
        if (busy || hwnd != source || before == serial)
            return std::nullopt;
        return content;
    }
};
} // namespace
int main()
{
    using enum Selection::Result;
    Input input;
    Selection selection(input);
    std::wstring text = L"stale";
    selection.Begin();
    input.now = 1490;
    if (selection.Begin() || selection.Poll(text) != Waiting || input.copies || !text.empty())
        return 1;
    input.now = 1500;
    if (selection.Poll(text) != Open || !text.empty() || input.copies)
        return 2;
    input.held = false;
    selection.Begin();
    if (selection.Poll(text) != Waiting || selection.Begin() || input.copies != 1)
        return 3;
    input.now += 649;
    if (selection.Poll(text) != Waiting || input.reads)
        return 4;
    ++input.now;
    if (selection.Poll(text) != Open || !text.empty() || input.reads)
        return 5;
    selection.Begin();
    selection.Poll(text);
    input.source = HWND_BOTTOM;
    ++input.serial;
    if (selection.Poll(text) != Cancelled || input.reads || !text.empty())
        return 6;
    selection.Begin();
    selection.Poll(text);
    input.content = L"new";
    input.busy = true;
    ++input.serial;
    if (selection.Poll(text) != Waiting)
        return 7;
    input.busy = false;
    if (selection.Poll(text) != Open || text != input.content || input.copies != 3)
        return 8;
    if (selection.Poll(text) != Cancelled || !text.empty())
        return 9;
    selection.Begin();
    selection.Cancel();
    if (selection.Poll(text) != Cancelled || input.copies != 3)
        return 10;
    input.allowed = false;
    selection.Begin();
    if (selection.Poll(text) != Open || !text.empty())
        return 11;
    input.allowed = true;
    selection.Begin();
    selection.Poll(text);
    input.content.clear();
    ++input.serial;
    if (selection.Poll(text) != Open || !text.empty())
        return 12;
    std::puts(
        "PASS held modifiers, repeated hotkeys, timeout, focus loss, cancellation, busy and empty clipboard");
    return 0;
}
