#pragma once
#include <vofelo/recording/writer.hpp>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
namespace vofelo::recording
{
struct Timeline
{
    ULONGLONG start = 0, pause = 0, excluded = 0;
    ULONGLONG Elapsed(ULONGLONG now) const
    {
        return (pause ? pause : now) - start - excluded;
    }
    void Toggle(ULONGLONG now)
    {
        if (pause)
        {
            excluded += now - pause;
            pause = 0;
        }
        else
            pause = now;
    }
    static constexpr ULONGLONG Limit(bool video)
    {
        return video ? 300000 : 60000;
    }
};
enum class State
{
    Recording,
    Paused,
    Saving,
    Saved,
    Recovered,
    Failed
};
enum class Failure
{
    None,
    Capture,
    OpenWriter,
    Encode,
    DiskFull
};
struct Status
{
    State state = State::Recording;
    ULONGLONG elapsed = 0;
    unsigned frames = 0;
    Failure failure = Failure::None;
    std::filesystem::path recovery;
    bool Done() const
    {
        return state == State::Saved || state == State::Recovered || state == State::Failed;
    }
};
class Recorder
{
  public:
    // The sampler calls source on a background thread. An empty frame aborts without publishing.
    using Source = std::function<Frame()>;
    // Custom writers receive only the temporary path. Publishing is owned by Recorder.
    using OpenWriter = std::function<std::unique_ptr<Writer>(const wchar_t*)>;
    Recorder(std::filesystem::path target, int width, int height, int fps, bool video, Source source,
             OpenWriter openWriter = {});
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;
    Status Inspect() const;
    void Toggle();
    // Asynchronous. Destruction waits until the last frame is finalized.
    void Stop();

  private:
    void Run() noexcept;
    void Sample(std::stop_token stop) noexcept;
    void Encode(Writer& writer);
    ULONGLONG Elapsed() const;
    struct Packet
    {
        Frame frame;
        long long time;
    };
    std::filesystem::path target_;
    int width_, height_, fps_;
    bool video_;
    Source source_;
    OpenWriter openWriter_;
    mutable std::mutex mutex_;
    std::condition_variable_any ready_;
    Timeline clock_;
    Status status_;
    std::deque<Packet> queue_;
    bool inputDone_ = false, failed_ = false;
    std::thread worker_;
};
} // namespace vofelo::recording
