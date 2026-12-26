#include <vofelo/recording/session.hpp>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdio>
#include <fstream>
using namespace vofelo::recording;
using Microsoft::WRL::ComPtr;
namespace
{
bool ReadGif(const wchar_t* file)
{
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(factory.GetAddressOf())));
    Check(factory->CreateDecoderFromFilename(file, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad,
                                             &decoder));
    UINT count = 0;
    Check(decoder->GetFrameCount(&count));
    if (count != 3)
        return false;
    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IWICBitmapFrameDecode> frame;
        Check(decoder->GetFrame(i, &frame));
        ComPtr<IWICMetadataQueryReader> reader;
        Check(frame->GetMetadataQueryReader(&reader));
        PROPVARIANT value{};
        Check(reader->GetMetadataByName(L"/grctlext/Delay", &value));
        if (value.vt != VT_UI2 || value.uiVal != 10)
            return false;
        UINT w = 0, h = 0;
        Check(frame->GetSize(&w, &h));
        if (w != 160 || h != 120)
            return false;
        ComPtr<IWICFormatConverter> converter;
        Check(factory->CreateFormatConverter(&converter));
        Check(converter->Initialize(frame.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone,
                                    nullptr, 0, WICBitmapPaletteTypeCustom));
        WICRect rect{80, 60, 1, 1};
        BYTE pixel[3]{};
        Check(converter->CopyPixels(&rect, 3, sizeof(pixel), pixel));
        if (pixel[i] != 255 || pixel[(i + 1) % 3] != 0 || pixel[(i + 2) % 3] != 0)
            return false;
    }
    return true;
}
bool ReadVideo(const wchar_t* file)
{
    ComPtr<IMFSourceReader> source;
    Check(MFCreateSourceReaderFromURL(file, nullptr, &source));
    constexpr auto stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    ComPtr<IMFMediaType> type;
    Check(MFCreateMediaType(&type));
    Check(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    Check(type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12));
    Check(source->SetCurrentMediaType(stream, nullptr, type.Get()));
    ComPtr<IMFMediaType> actual;
    Check(source->GetCurrentMediaType(stream, &actual));
    UINT32 width = 0, height = 0;
    Check(MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &width, &height));
    if (width != 160 || height != 120)
        return false;
    int count = 0;
    for (int i = 0; i < 20; ++i)
    {
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> sample;
        Check(source->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags,
                                 &time, &sample));
        if (sample)
        {
            if (count >= 3 || time != count * 1000000LL)
                return false;
            ComPtr<IMFMediaBuffer> buffer;
            Check(sample->ConvertToContiguousBuffer(&buffer));
            BYTE* data = nullptr;
            DWORD size = 0;
            Check(buffer->Lock(&data, nullptr, &size));
            // NV12 luma for blue, green, red. A white strip at the top checks scanline order.
            constexpr int expected[] = {41, 145, 81};
            bool matches = size >= width * height && data[4 * width + 80] > 215 &&
                           abs(int(data[60 * width + 80]) - expected[count]) < 20;
            Check(buffer->Unlock());
            if (!matches)
                return false;
            ++count;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
            break;
    }
    return count == 3;
}
template <class Predicate> Status Wait(Recorder& recorder, Predicate ready)
{
    auto start = GetTickCount64();
    while (GetTickCount64() - start < 8000)
    {
        auto status = recorder.Inspect();
        if (ready(status))
            return status;
        if (status.Done())
            break;
        Sleep(10);
    }
    throw E_FAIL;
}
class FullDisk final : public Writer
{
  public:
    explicit FullDisk(const wchar_t* file) : output_(std::filesystem::path(file), std::ios::binary) {}
    void Write(const Frame&, long long, long long) override
    {
        output_ << "partial";
    }
    void Finish() override
    {
        throw STG_E_MEDIUMFULL;
    }

  private:
    std::ofstream output_;
};
bool Lifecycle(const std::filesystem::path& directory)
{
    auto path = directory / L"existing.gif";
    std::ofstream(path) << "original";
    auto original = [&] {
        std::string line;
        std::ifstream input(path);
        return std::getline(input, line) && line == "original";
    };
    auto source = [] { return Frame{160, 120, std::vector<uint32_t>(160 * 120, 0xff00u)}; };
    auto complete = [](const Status& s) { return s.Done(); };
    {
        Recorder bad(path, 160, 120, 30, false,
                     [n = 0, source]() mutable { return ++n > 2 ? Frame{} : source(); });
        if (Wait(bad, complete).failure != Failure::Capture || !original())
            return false;
    }
    {
        Recorder missing(directory / L"missing" / L"test.gif", 160, 120, 30, false, source);
        if (Wait(missing, complete).failure != Failure::OpenWriter)
            return false;
    }
    {
        Recorder full(path, 160, 120, 30, false, source,
                      [](const wchar_t* file) { return std::make_unique<FullDisk>(file); });
        Wait(full, [](const Status& s) { return s.frames >= 3; });
        full.Stop();
        auto status = Wait(full, complete);
        if (status.state != State::Failed || status.failure != Failure::DiskFull || !original() ||
            std::distance(std::filesystem::directory_iterator(directory),
                          std::filesystem::directory_iterator{}) != 1)
            return false;
    }
    {
        HANDLE block =
            CreateFile(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (block == INVALID_HANDLE_VALUE)
            return false;
        std::unique_ptr<void, decltype(&CloseHandle)> close(block, CloseHandle);
        Recorder recording(path, 160, 120, 30, false, source);
        Wait(recording, [](const Status& s) { return s.frames >= 3; });
        recording.Toggle();
        auto paused = recording.Inspect();
        Sleep(150);
        auto after = recording.Inspect();
        if (after.elapsed != paused.elapsed || after.frames != paused.frames || after.state != State::Paused)
            return false;
        recording.Toggle();
        Wait(recording, [&](const Status& s) { return s.frames >= paused.frames + 3; });
        recording.Stop();
        recording.Stop();
        auto result = Wait(recording, complete);
        if (result.state != State::Recovered || !original() || result.recovery.parent_path() != directory)
            return false;
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmapDecoder> decoder;
        Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(factory.GetAddressOf())));
        Check(factory->CreateDecoderFromFilename(result.recovery.c_str(), nullptr, GENERIC_READ,
                                                 WICDecodeMetadataCacheOnLoad, &decoder));
        UINT count = 0;
        Check(decoder->GetFrameCount(&count));
        if (count != result.frames)
            return false;
        decoder.Reset();
        std::filesystem::remove(result.recovery);
    }
    {
        Recorder saved(path, 160, 120, 60, false, source);
        Wait(saved, [](const Status& s) { return s.frames >= 4; });
        saved.Toggle();
        saved.Stop();
        if (Wait(saved, complete).state != State::Saved || original())
            return false;
    }
    std::filesystem::remove(path);
    return std::filesystem::is_empty(directory);
}
bool Run()
{
    Timeline clock{1000};
    clock.Toggle(1500);
    if (clock.Elapsed(9000) != 500)
        return false;
    clock.Toggle(9500);
    if (clock.Elapsed(10000) != 1000 || clock.Limit(false) != 60000 || clock.Limit(true) != 300000)
        return false;
    auto directory = std::filesystem::current_path() / (L"recording-" + std::to_wstring(GetTickCount64()));
    if (!std::filesystem::create_directory(directory) || !Lifecycle(directory))
    {
        std::fprintf(stderr, "Lifecycle and file protection failed\n");
        return false;
    }
    for (bool video : {false, true})
    {
        auto path = directory / (video ? L"frames.mp4" : L"frames.gif");
        auto writer = video ? Mp4(path.c_str(), 160, 120, 10) : Gif(path.c_str(), 160, 120);
        for (int i = 0; i < 3; i++)
        {
            Frame frame{160, 120, std::vector<uint32_t>(160 * 120, 0xffu << (8 * i))};
            std::fill_n(frame.pixels.begin(), 160 * 16, 0xffffffu);
            writer->Write(frame, i * 100, 100);
        }
        writer->Finish();
        writer.reset();
        if (!(video ? ReadVideo(path.c_str()) : ReadGif(path.c_str())))
        {
            std::fprintf(stderr, "Frame decode failed, video=%d\n", int(video));
            return false;
        }
        std::filesystem::remove(path);
    }
    return std::filesystem::remove(directory);
}
} // namespace
int main()
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        return 1;
    if (FAILED(MFStartup(MF_VERSION)))
        return 2;
    bool ok = false;
    try
    {
        ok = Run();
    }
    catch (HRESULT hr)
    {
        std::fprintf(stderr, "Encoder HRESULT %08lx\n", hr);
    }
    MFShutdown();
    CoUninitialize();
    return ok ? 0 : 3;
}
