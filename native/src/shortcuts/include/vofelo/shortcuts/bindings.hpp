#pragma once
#include <windows.h>
#include <array>
#include <string>
#include <optional>

namespace vofelo::shortcuts
{
enum class Action : unsigned
{
    Capture,
    Translate,
    Ocr,
    Delay
};
inline constexpr size_t kCount = 4;
struct Binding
{
    std::wstring name;
    bool enabled = true;
};
using Bindings = std::array<Binding, kCount>;
Bindings Defaults();
struct Key
{
    UINT code;
    UINT modifiers;
    bool operator==(const Key&) const = default;
};
std::wstring Format(Key key);
std::optional<Key> Parse(std::wstring text);
bool IsModifier(UINT code);
Key FromKeyboard(UINT code);
enum class Issue
{
    None,
    Invalid,
    Conflict,
    Unavailable
};
using Issues = std::array<Issue, kCount>;
// The caller owns all registrations and releases them before applying a new snapshot.
template <class Register> Issues Apply(const Bindings& bindings, Register add)
{
    Issues issues{};
    std::array<std::optional<Key>, kCount> requested{};
    for (size_t i = 0; i < kCount; ++i)
    {
        const auto& binding = bindings[i];
        if (!binding.enabled || binding.name.empty())
            continue;
        auto key = Parse(binding.name);
        if (!key)
        {
            issues[i] = Issue::Invalid;
            continue;
        }
        requested[i] = key;
    }
    for (size_t i = 0; i < kCount; ++i)
    {
        if (!requested[i])
            continue;
        for (size_t j = 0; j < i; ++j)
            if (requested[j] == requested[i])
                issues[i] = Issue::Conflict;
        if (issues[i] == Issue::Conflict)
            continue;
        if (!add(static_cast<Action>(i), *requested[i]))
            issues[i] = Issue::Conflict;
    }
    return issues;
}

// Both WM_HOTKEY and key messages use the recording target first.
template <class Record, class Execute>
void Dispatch(Action action, const Bindings& active, Record record, Execute execute)
{
    auto index = static_cast<size_t>(action);
    if (index >= kCount || !active[index].enabled || active[index].name.empty())
        return;
    if (!record(active[index].name))
        execute(action);
}
} // namespace vofelo::shortcuts
