#pragma once
#include <vofelo/imaging/image.hpp>
#include <vector>
#include <cstdint>
namespace vofelo::screen_frames
{
struct Frame
{
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;
    bool operator==(const Frame&) const = default;
    imaging::Bitmap Bitmap() const;
};
Frame Capture(RECT bounds, bool cursor);

// Fixed region for one recording. Read from a single sampling thread.
class RegionStream
{
  public:
    explicit RegionStream(RECT bounds);
    ~RegionStream();
    Frame Next(bool cursor);
    bool UsedDuplication() const
    {
        return usedDuplication_;
    }

  private:
    struct State;
    RECT bounds_;
    bool usedDuplication_ = false;
    std::unique_ptr<State> state_;
};
} // namespace vofelo::screen_frames
