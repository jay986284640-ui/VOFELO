#include <vofelo/vocabulary/collection.hpp>
namespace vofelo::vocabulary
{
State Collection::Status(const std::wstring& result) const
{
    const auto found = entries_.find(result);
    return found == entries_.end() ? State::Ready : found->second;
}

bool Collection::CanSave(const std::wstring& result) const
{
    if (!pending_.empty() || result.find_first_not_of(L" \t\r\n\u3000") == result.npos)
        return false;
    auto state = Status(result);
    return state == State::Ready || state == State::Unconfirmed;
}

bool Collection::Begin(const std::wstring& result)
{
    if (!CanSave(result))
        return false;
    auto& state = entries_[result];
    pending_ = result;
    state = State::Saving;
    return true;
}

void Collection::Finish(State outcome)
{
    if (pending_.empty())
        return;
    entries_.at(pending_) =
        outcome == State::Saved || outcome == State::Duplicate ? outcome : State::Unconfirmed;
    pending_.clear();
}
} // namespace vofelo::vocabulary
