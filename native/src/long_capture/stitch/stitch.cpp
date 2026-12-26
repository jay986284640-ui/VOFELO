#include <vofelo/long_capture/stitch.hpp>
#include <algorithm>
#include <stdexcept>
namespace vofelo::long_capture
{
namespace
{
struct Match
{
    int shift = 0, tail = 0;
    Axis axis = Axis::Auto;
    double score = 0;
};
// Store undo corrections only where the new viewport replaces stationary trailing rows or columns.
size_t At(const Frame& f, bool across, int line, int lane)
{
    return across ? size_t(lane) * f.width + line : size_t(line) * f.width + lane;
}
Match Find(const Frame& old, const Frame& next, Axis requested)
{
    Match best{};
    double second = 0;
    for (auto axis : {Axis::Down, Axis::Right})
    {
        if (requested != Axis::Auto && requested != axis)
            continue;
        bool across = axis == Axis::Right;
        int extent = across ? old.width : old.height, lanes = across ? old.height : old.width;
        int head = extent, end = 0;
        std::vector<POINT> changes;
        for (int a = 0; a < extent; ++a)
        {
            int count = 0;
            for (int b = 0; b < lanes; ++b)
            {
                auto i = At(old, across, a, b);
                if (old.pixels[i] != next.pixels[i])
                {
                    if (count++ % std::max(1, lanes / 12) == 0)
                        changes.push_back({a, b});
                }
            }
            if (count > lanes / 100)
            {
                head = std::min(head, a);
                end = a + 1;
            }
        }
        if (end - head < 9)
            continue;
        auto stride = std::max<size_t>(1, changes.size() / 2048);
        for (int shift = 1; shift <= end - head - 8; ++shift)
        {
            int hits = 0, total = 0;
            for (size_t i = 0; i < changes.size(); i += stride)
            {
                auto [a, b] = changes[i];
                if (a < head || a + shift >= end)
                    continue;
                auto from = At(old, across, a + shift, b), to = At(old, across, a, b);
                ++total;
                hits += old.pixels[from] == next.pixels[to];
            }
            if (total < 12)
                continue;
            double score = double(hits) / total;
            if (score > best.score)
            {
                second = best.score;
                best = {shift, extent - end, axis, score};
            }
            else
                second = std::max(second, score);
        }
    }
    if (best.score < 0.80 || best.score - second < 0.05)
        return {};
    return best;
}
} // namespace
Stitch::Stitch(Frame first) : image_(std::move(first)), last_(image_)
{
    if (image_.width <= 0 || image_.height <= 0 ||
        image_.pixels.size() != size_t(image_.width) * image_.height || image_.pixels.size() > 32000000)
        throw std::invalid_argument("Frame");
}
Result Stitch::Append(const Frame& next, Axis requested)
{
    if (next.width != last_.width || next.height != last_.height || next.pixels.size() != last_.pixels.size())
        return Result::Unmatched;
    if (next == last_)
    {
        ignored_ = 0;
        return Result::Repeated;
    }
    auto match = Find(last_, next, direction_ == Axis::Auto ? requested : direction_);
    if (!match.shift || match.shift == ignored_)
        return Result::Unmatched;
    bool across = match.axis == Axis::Right;
    int w = image_.width + (across ? match.shift : 0), h = image_.height + (across ? 0 : match.shift);
    if (w > 30000 || h > 30000 || size_t(w) * h > 32000000)
        return Result::Limit;
    int lanes = across ? h : w, extent = across ? w : h;
    int seam = extent - match.shift - match.tail;
    Step step{match.shift, match.tail, {}, {}};
    size_t stored = size_t(match.tail) * lanes;
    for (auto& prior : steps_)
        stored += prior.displaced.size() + 4 * prior.reference.size();
    if (stored > 32000000)
        return Result::Limit;
    // Fixed headers appear in the matching viewport but only once in the composite.
    for (int y = 0; y < last_.height; ++y)
        for (int x = 0; x < last_.width; ++x)
        {
            auto i = size_t(y) * last_.width + x;
            auto j = size_t(y + image_.height - last_.height) * image_.width + x + image_.width - last_.width;
            if (last_.pixels[i] != image_.pixels[j])
            {
                if ((stored += 4) > 32000000)
                    return Result::Limit;
                step.reference.emplace_back(i, last_.pixels[i]);
            }
        }
    step.displaced.reserve(size_t(match.tail) * lanes);
    Frame output{w, h, std::vector<uint32_t>(size_t(w) * h)};
    for (int a = 0; a < extent; ++a)
        for (int b = 0; b < lanes; ++b)
        {
            if (a >= seam && a < extent - match.shift)
                step.displaced.push_back(image_.pixels[At(image_, across, a, b)]);
            output.pixels[At(output, across, a, b)] =
                a < seam ? image_.pixels[At(image_, across, a, b)]
                         : next.pixels[At(next, across, a - extent + (across ? next.width : next.height), b)];
        }
    steps_.push_back(std::move(step));
    image_ = std::move(output);
    last_ = next;
    direction_ = match.axis;
    ignored_ = 0;
    return Result::Added;
}
bool Stitch::Undo()
{
    if (steps_.empty())
        return false;
    auto& step = steps_.back();
    bool across = direction_ == Axis::Right;
    int w = image_.width - (across ? step.advance : 0), h = image_.height - (across ? 0 : step.advance);
    int lanes = across ? h : w, extent = across ? w : h, seam = extent - step.tail;
    Frame output{w, h, std::vector<uint32_t>(size_t(w) * h)};
    for (int a = 0; a < extent; ++a)
        for (int b = 0; b < lanes; ++b)
            output.pixels[At(output, across, a, b)] = a < seam ? image_.pixels[At(image_, across, a, b)]
                                                               : step.displaced[size_t(a - seam) * lanes + b];
    for (int y = 0; y < last_.height; ++y)
        std::copy_n(output.pixels.begin() + size_t(y + h - last_.height) * w + w - last_.width, last_.width,
                    last_.pixels.begin() + size_t(y) * last_.width);
    for (auto [index, pixel] : step.reference)
        last_.pixels[index] = pixel;
    image_ = std::move(output);
    ignored_ = step.advance;
    steps_.pop_back();
    if (steps_.empty())
        direction_ = Axis::Auto;
    return true;
}
} // namespace vofelo::long_capture
