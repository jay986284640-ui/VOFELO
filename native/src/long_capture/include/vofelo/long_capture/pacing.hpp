#pragma once
#include <vofelo/long_capture/stitch.hpp>
#include <optional>
namespace vofelo::long_capture
{
enum class Action
{
    Wait,
    Wheel,
    Edge,
    Align,
    Lost
};
// Only stable samples have a stitch result. A changing page must not receive more wheel events.
class Pacing
{
  public:
    Action Observe(std::optional<Result> sample, ULONGLONG now);

  private:
    ULONGLONG nextWheel_ = 0, settleBy_ = 0;
    int attempts_ = 0;
    bool aligning_ = false;
};
} // namespace vofelo::long_capture
