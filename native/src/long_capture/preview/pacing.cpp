#include <vofelo/long_capture/pacing.hpp>
namespace vofelo::long_capture
{
Action Pacing::Observe(std::optional<Result> sample, ULONGLONG now)
{
    if (sample == Result::Limit)
        return Action::Lost;
    if (sample == Result::Added)
        *this = {};
    if (!sample || sample == Result::Unmatched)
    {
        if (sample && !aligning_)
        {
            if (!attempts_)
                return Action::Lost;
            aligning_ = true;
            settleBy_ = now + 1800;
            return Action::Align;
        }
        if (!settleBy_)
            settleBy_ = now + 3000;
        if (now >= settleBy_)
            return aligning_ ? Action::Lost : Action::Edge;
        return Action::Wait;
    }
    aligning_ = false;
    settleBy_ = 0;
    if (now < nextWheel_)
        return Action::Wait;
    if (attempts_ >= 3)
        return Action::Edge;
    ++attempts_;
    nextWheel_ = now + 800;
    return Action::Wheel;
}
} // namespace vofelo::long_capture
