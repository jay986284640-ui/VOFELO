#include <vofelo/recording/recorder.hpp>
#include <objbase.h>
#include <algorithm>
#include <chrono>
namespace vofelo::recording
{
namespace
{
ULONGLONG Now()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
} // namespace
Recorder::Recorder(std::filesystem::path target, int width, int height, int fps, bool video, Source source,
                   OpenWriter openWriter)
    : target_(std::move(target)), width_(width), height_(height), fps_(fps), video_(video),
      source_(std::move(source)), openWriter_(std::move(openWriter))
{
    if (!source_ || width < 2 || height < 2 || size_t(width) * height > 32000000 || fps < 1 || fps > 60 ||
        _wcsicmp(target_.extension().c_str(), video ? L".mp4" : L".gif"))
        throw E_INVALIDARG;
    if (!openWriter_)
        openWriter_ = [width, height, fps, video](const wchar_t* file) {
            return video ? Mp4(file, width, height, fps) : Gif(file, width, height);
        };
    clock_.start = Now();
    worker_ = std::thread([this] { Run(); });
}
Recorder::~Recorder()
{
    Stop();
    worker_.join();
}
ULONGLONG Recorder::Elapsed() const
{
    return std::min(clock_.Elapsed(Now()), Timeline::Limit(video_));
}
Status Recorder::Inspect() const
{
    std::lock_guard lock(mutex_);
    auto value = status_;
    if (value.state == State::Recording || value.state == State::Paused)
        value.elapsed = Elapsed();
    return value;
}
void Recorder::Toggle()
{
    std::lock_guard lock(mutex_);
    if (status_.state != State::Paused && status_.state != State::Recording)
        return;
    clock_.Toggle(Now());
    status_.state = clock_.pause ? State::Paused : State::Recording;
    ready_.notify_all();
}
void Recorder::Stop()
{
    std::lock_guard lock(mutex_);
    if (status_.state == State::Paused || status_.state == State::Recording)
    {
        status_.elapsed = Elapsed();
        status_.state = State::Saving;
        ready_.notify_all();
    }
}
void Recorder::Sample(std::stop_token stop) noexcept
{
    using namespace std::chrono;
    try
    {
        ULONGLONG deadline = 0;
        std::unique_lock lock(mutex_);
        while (!stop.stop_requested())
        {
            auto elapsed = Elapsed();
            if (status_.state == State::Saving || elapsed == Timeline::Limit(video_))
            {
                if (status_.state != State::Saving)
                {
                    status_.elapsed = elapsed;
                    status_.state = State::Saving;
                }
                break;
            }
            if (clock_.pause)
            {
                ready_.wait(lock, stop, [this] { return status_.state != State::Paused; });
                continue;
            }
            if (elapsed < deadline)
            {
                ready_.wait_for(lock, stop, milliseconds(deadline - elapsed),
                                [this] { return status_.state != State::Recording; });
                continue;
            }
            // Use absolute frame deadlines so rounding and slow frames do not accumulate drift.
            auto slot = elapsed * fps_ / 1000;
            deadline = std::min(Timeline::Limit(video_), ((slot + 1) * 1000 + fps_ - 1) / fps_);
            if (queue_.size() >= 3)
                continue;
            lock.unlock();
            auto frame = source_();
            if (frame.width != width_ || frame.height != height_ ||
                frame.pixels.size() != size_t(width_) * height_)
                throw E_FAIL;
            lock.lock();
            if (clock_.pause || status_.state != State::Recording)
                continue;
            queue_.push_back({std::move(frame), status_.frames ? static_cast<long long>(elapsed) : 0LL});
            ++status_.frames;
            ready_.notify_all();
        }
    }
    catch (...)
    {
        std::lock_guard lock(mutex_);
        failed_ = true;
    }
    std::lock_guard lock(mutex_);
    inputDone_ = true;
    ready_.notify_all();
}
void Recorder::Encode(Writer& writer)
{
    Packet previous{};
    for (;;)
    {
        std::unique_lock lock(mutex_);
        ready_.wait(lock, [this] { return inputDone_ || !queue_.empty(); });
        if (failed_)
            throw E_FAIL;
        if (queue_.empty())
        {
            auto end = static_cast<long long>(status_.elapsed);
            lock.unlock();
            if (previous.frame.pixels.empty())
                throw E_FAIL;
            writer.Write(previous.frame, previous.time, std::max(1LL, end - previous.time));
            writer.Finish();
            return;
        }
        auto current = std::move(queue_.front());
        queue_.pop_front();
        lock.unlock();
        if (!previous.frame.pixels.empty())
            writer.Write(previous.frame, previous.time, current.time - previous.time);
        previous = std::move(current);
    }
}
void Recorder::Run() noexcept
{
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    State result = State::Failed;
    Failure failure = Failure::OpenWriter;
    std::filesystem::path temp;
    try
    {
        Check(init);
        GUID guid{};
        Check(CoCreateGuid(&guid));
        wchar_t key[40]{};
        StringFromGUID2(guid, key, 40);
        temp = target_.parent_path() / (std::wstring(L".vofelo-") + key + target_.extension().wstring());
        {
            std::jthread sampler([this](std::stop_token stop) { Sample(stop); });
            auto writer = openWriter_(temp.c_str());
            if (!writer)
                throw E_FAIL;
            failure = Failure::Encode;
            Encode(*writer);
            failure = Failure::None;
        }
        result = MoveFileEx(temp.c_str(), target_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                     ? State::Saved
                     : State::Recovered;
    }
    catch (HRESULT hr)
    {
        if (hr == STG_E_MEDIUMFULL || hr == HRESULT_FROM_WIN32(ERROR_DISK_FULL) ||
            hr == HRESULT_FROM_WIN32(ERROR_HANDLE_DISK_FULL))
            failure = Failure::DiskFull;
    }
    catch (...)
    {
        // Keep the failing stage for errors outside COM.
    }
    if (result == State::Failed && !temp.empty())
        DeleteFile(temp.c_str());
    if (SUCCEEDED(init))
        CoUninitialize();
    std::lock_guard lock(mutex_);
    queue_.clear();
    if (result == State::Recovered)
        status_.recovery = std::move(temp);
    status_.failure = failed_ ? Failure::Capture : failure;
    status_.state = result;
}
} // namespace vofelo::recording
