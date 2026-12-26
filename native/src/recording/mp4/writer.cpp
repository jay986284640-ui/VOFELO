#include <vofelo/recording/writer.hpp>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
namespace vofelo::recording
{
namespace
{
using Microsoft::WRL::ComPtr;
struct Foundation
{
    Foundation()
    {
        Check(MFStartup(MF_VERSION));
    }
    ~Foundation()
    {
        MFShutdown();
    }
};
class Video final : public Writer
{
    Foundation mf_;
    ComPtr<IMFSinkWriter> sink_;
    DWORD index_ = 0;
    int w_, h_;

  public:
    Video(const wchar_t* file, int width, int height, int fps) : w_((width + 1) & ~1), h_((height + 1) & ~1)
    {
        Check(MFCreateSinkWriterFromURL(file, nullptr, nullptr, &sink_));
        auto type = [&](const GUID& format) {
            ComPtr<IMFMediaType> t;
            Check(MFCreateMediaType(&t));
            Check(t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
            Check(t->SetGUID(MF_MT_SUBTYPE, format));
            Check(MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, w_, h_));
            Check(MFSetAttributeRatio(t.Get(), MF_MT_FRAME_RATE, fps, 1));
            Check(MFSetAttributeRatio(t.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
            Check(t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
            return t;
        };
        auto output = type(MFVideoFormat_H264);
        Check(output->SetUINT32(MF_MT_AVG_BITRATE,
                                UINT32(std::clamp(1LL * w_ * h_ * fps / 4, 500000LL, 16000000LL))));
        Check(sink_->AddStream(output.Get(), &index_));
        auto input = type(MFVideoFormat_RGB32);
        Check(input->SetUINT32(MF_MT_DEFAULT_STRIDE, w_ * 4));
        Check(sink_->SetInputMediaType(index_, input.Get(), nullptr));
        Check(sink_->BeginWriting());
    }
    void Write(const Frame& frame, long long startMs, long long durationMs) override
    {
        if (frame.width > w_ || frame.height > h_ ||
            frame.pixels.size() != size_t(frame.width) * frame.height)
            throw E_INVALIDARG;
        DWORD length = w_ * h_ * 4;
        ComPtr<IMFMediaBuffer> buffer;
        Check(MFCreateMemoryBuffer(length, &buffer));
        BYTE* bytes = nullptr;
        Check(buffer->Lock(&bytes, nullptr, nullptr));
        memset(bytes, 0, length);
        for (int y = 0; y < frame.height; ++y)
            memcpy(bytes + size_t(y) * w_ * 4, frame.pixels.data() + size_t(y) * frame.width,
                   size_t(frame.width) * 4);
        Check(buffer->Unlock());
        Check(buffer->SetCurrentLength(length));
        ComPtr<IMFSample> sample;
        Check(MFCreateSample(&sample));
        Check(sample->AddBuffer(buffer.Get()));
        Check(sample->SetSampleTime(startMs * 10000));
        Check(sample->SetSampleDuration(durationMs * 10000));
        Check(sink_->WriteSample(index_, sample.Get()));
    }
    void Finish() override
    {
        Check(sink_->Finalize());
    }
};
} // namespace
std::unique_ptr<Writer> Mp4(const wchar_t* file, int w, int h, int fps)
{
    return std::make_unique<Video>(file, w, h, fps);
}
} // namespace vofelo::recording
