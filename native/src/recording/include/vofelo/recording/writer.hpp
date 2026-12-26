#pragma once
#include <vofelo/screen_frames/frame.hpp>
#include <filesystem>
namespace vofelo::recording
{
using screen_frames::Frame;
class Writer
{
  public:
    virtual ~Writer() = default;
    virtual void Write(const Frame& frame, long long startMs, long long durationMs) = 0;
    virtual void Finish() = 0;
};
std::unique_ptr<Writer> Gif(const wchar_t* file, int width, int height);
std::unique_ptr<Writer> Mp4(const wchar_t* file, int width, int height, int fps);
inline void Check(HRESULT result)
{
    if (FAILED(result))
        throw result;
}
} // namespace vofelo::recording
