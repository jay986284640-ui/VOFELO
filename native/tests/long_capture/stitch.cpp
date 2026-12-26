#include <vofelo/long_capture/pacing.hpp>
#include <cstdio>
using namespace vofelo::long_capture;
Frame Sample(bool across, int offset, int extent = 80)
{
    Frame frame{across ? extent : 60, across ? 60 : extent, {}};
    for (int y = 0; y < frame.height; ++y)
        for (int x = 0; x < frame.width; ++x)
        {
            int a = across ? x : y, b = across ? y : x;
            frame.pixels.push_back(a < 5             ? 0xccccccu
                                   : a >= extent - 6 ? 0xaaaaffu
                                                     : uint32_t((a + offset) * 7919 + b * 19));
        }
    return frame;
}
int main()
{
    // Several shifts perfectly match a periodic viewport. Never guess which section to append.
    Frame stripe{40, 600, {}}, shifted{40, 600, {}};
    for (int y = 0; y < 600; ++y)
        for (int x = 0; x < 40; ++x)
        {
            stripe.pixels.push_back(((y & 255) << 8) + x);
            shifted.pixels.push_back((((y + 60) & 255) << 8) + x);
        }
    Stitch ambiguous(stripe);
    if (ambiguous.Append(shifted, Axis::Down) != Result::Unmatched || ambiguous.Output() != stripe)
        return 11;
    Pacing slow;
    if (slow.Observe(Result::Repeated, 100) != Action::Wheel ||
        slow.Observe(std::nullopt, 500) != Action::Wait ||
        slow.Observe(Result::Unmatched, 800) != Action::Align ||
        slow.Observe(Result::Unmatched, 1700) != Action::Wait ||
        slow.Observe(Result::Added, 2500) != Action::Wheel ||
        slow.Observe(Result::Repeated, 3299) != Action::Wait ||
        slow.Observe(Result::Repeated, 3300) != Action::Wheel ||
        slow.Observe(Result::Repeated, 4100) != Action::Wheel ||
        slow.Observe(Result::Repeated, 4900) != Action::Edge)
        return 8;
    Pacing lost;
    if (lost.Observe(Result::Repeated, 0) != Action::Wheel ||
        lost.Observe(Result::Unmatched, 300) != Action::Align ||
        lost.Observe(std::nullopt, 2099) != Action::Wait ||
        lost.Observe(Result::Unmatched, 2100) != Action::Lost)
        return 9;
    Pacing moving;
    if (moving.Observe(std::nullopt, 0) != Action::Wait ||
        moving.Observe(std::nullopt, 3000) != Action::Edge ||
        Pacing{}.Observe(Result::Unmatched, 10) != Action::Lost)
        return 10;
    for (bool across : {true, false})
    {
        auto initial = Sample(across, 0);
        Stitch stitch(initial);
        auto second = Sample(across, 21);
        if (stitch.Append(initial) != Result::Repeated || stitch.Undo())
        {
            std::fprintf(stderr, "stitch step 1 horizontal=%d\n", int(across));
            return 1;
        }
        if (stitch.Append(second) != Result::Added || stitch.Output() != Sample(across, 0, 101))
        {
            std::fprintf(stderr, "stitch step 2 horizontal=%d\n", int(across));
            return 2;
        }
        if (stitch.Append(Sample(across, 200)) != Result::Unmatched ||
            stitch.Output() != Sample(across, 0, 101))
        {
            std::fprintf(stderr, "stitch step 3 horizontal=%d\n", int(across));
            return 3;
        }
        if (stitch.Append(Sample(across, 39)) != Result::Added || stitch.Output() != Sample(across, 0, 119))
        {
            std::fprintf(stderr, "stitch step 4 horizontal=%d\n", int(across));
            return 4;
        }
        if (!stitch.Undo() || stitch.Output() != Sample(across, 0, 101))
        {
            std::fprintf(stderr, "stitch step 5 horizontal=%d\n", int(across));
            return 5;
        }
        if (stitch.Append(Sample(across, 39)) != Result::Unmatched ||
            stitch.Append(second) != Result::Repeated)
        {
            std::fprintf(stderr, "stitch step 6 horizontal=%d\n", int(across));
            return 6;
        }
        if (stitch.Append(Sample(across, 39)) != Result::Added || !stitch.Undo() || !stitch.Undo() ||
            stitch.Output() != initial)
        {
            std::fprintf(stderr, "stitch step 7 horizontal=%d\n", int(across));
            return 7;
        }
    }
    return 0;
}
