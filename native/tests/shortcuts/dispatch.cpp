#include <vofelo/shortcuts/bindings.hpp>
#include <vofelo/capture/selection.hpp>
#include <cstdio>
#define CHECK(condition)                                                                                     \
    do                                                                                                       \
    {                                                                                                        \
        if (!(condition))                                                                                    \
        {                                                                                                    \
            std::fprintf(stderr, "failed at %d: %s\n", __LINE__, #condition);                                \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

int main()
{
    using namespace vofelo::shortcuts;
    CHECK(Parse(L"shift+ctrl+1") == Parse(L"Ctrl+Shift+D1"));
    CHECK(Parse(L"Ctrl+NumPad1") != Parse(L"Ctrl+D1"));
    CHECK(Parse(L"Snapshot") == Parse(L"PrintScreen"));
    CHECK(!Parse(L"Ctrl+Ctrl+U") && !Parse(L"Alt+") && !Parse(L"F25") && !Parse(L"Ctrl+Shift"));
    for (UINT code = 1; code < 256; code++)
    {
        Key key{code, MOD_WIN | MOD_CONTROL};
        auto name = Format(key);
        if (!name.empty())
            CHECK(Parse(name) == key);
    }
    auto bindings = Defaults();
    int calls = 0;
    auto add = [&](Action, Key) {
        ++calls;
        return true;
    };
    bindings[3].name = L"ctrl+1";
    auto issues = Apply(bindings, add);
    CHECK(issues[0] == Issue::None && issues[3] == Issue::Conflict && calls == 3);
    bindings[3].name = L"";
    bindings[0].enabled = false;
    Apply(bindings, add);
    CHECK(calls == 5);
    bindings = Defaults();
    issues = Apply(bindings, [](Action action, Key) { return action == Action::Delay; });
    CHECK(issues[0] == Issue::Conflict && issues[3] == Issue::None && issues[2] == Issue::Conflict);
    bindings[2].name = L"Ctrl+4";
    issues = Apply(bindings, [](Action, Key) { return true; });
    CHECK(issues[2] == Issue::None && issues[3] == Issue::Conflict);
    calls = 0;
    std::wstring recorded;
    auto execute = [&](Action) { ++calls; };
    Dispatch(
        Action::Capture, bindings,
        [&](auto key) {
            recorded = key;
            return true;
        },
        execute);
    CHECK(recorded == L"Ctrl+D1" && calls == 0);
    Dispatch(Action::Capture, bindings, [](auto) { return false; }, execute);
    CHECK(calls == 1);
    using vofelo::capture::Selection;
    auto rect = Selection({50, 70}, {-2, 20}, 40, 60);
    CHECK(rect.left == 0 && rect.top == 20 && rect.right == 40 && rect.bottom == 60);
    auto pixel = Selection({1, 1}, {0, 0}, 1, 1);
    CHECK(pixel.right == 1 && pixel.bottom == 1);
    return 0;
}
