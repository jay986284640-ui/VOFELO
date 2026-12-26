#pragma once
#include <vofelo/screen_frames/frame.hpp>
namespace vofelo::long_capture
{
using screen_frames::Frame;
enum class Axis
{
    Auto,
    Down,
    Right
};
enum class Result
{
    Added,
    Repeated,
    Unmatched,
    Limit
};
class Stitch
{
  public:
    explicit Stitch(Frame first);
    Result Append(const Frame& next, Axis requested = Axis::Auto);
    bool Undo();
    const Frame& Output() const
    {
        return image_;
    }
    Axis Direction() const
    {
        return direction_;
    }

  private:
    struct Step
    {
        int advance, tail;
        std::vector<uint32_t> displaced;
        std::vector<std::pair<size_t, uint32_t>> reference;
    };
    Frame image_, last_;
    Axis direction_ = Axis::Auto;
    std::vector<Step> steps_;
    int ignored_ = 0;
};
} // namespace vofelo::long_capture
