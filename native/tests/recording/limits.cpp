#include <vofelo/recording/recorder.hpp>
#include <dwmapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <chrono>
#include <cstdio>
#include <algorithm>
#include <string_view>

using namespace vofelo::recording;
using Microsoft::WRL::ComPtr;
namespace
{
unsigned long long Duration(const std::filesystem::path& file, bool video)
{
    if (video)
    {
        ComPtr<IMFSourceReader> source;
        Check(MFCreateSourceReaderFromURL(file.c_str(), nullptr, &source));
        PROPVARIANT value{};
        Check(source->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
                                               MF_PD_DURATION, &value));
        if (value.vt != VT_UI8)
            throw E_FAIL;
        return value.uhVal.QuadPart / 10000;
    }
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(factory.GetAddressOf())));
    Check(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                             WICDecodeMetadataCacheOnDemand, &decoder));
    UINT count = 0;
    Check(decoder->GetFrameCount(&count));
    unsigned long long total = 0;
    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IWICBitmapFrameDecode> frame;
        Check(decoder->GetFrame(i, &frame));
        ComPtr<IWICMetadataQueryReader> metadata;
        Check(frame->GetMetadataQueryReader(&metadata));
        PROPVARIANT value{};
        Check(metadata->GetMetadataByName(L"/grctlext/Delay", &value));
        if (value.vt != VT_UI2)
            throw E_FAIL;
        total += value.uiVal * 10;
    }
    return total;
}
// Explicit interactive load test. Only frames matching this two-color scene may reach disk.
struct DesktopScene
{
    HWND window = nullptr;
    vofelo::imaging::Bitmap pattern{nullptr, DeleteObject};
    std::unique_ptr<vofelo::imaging::View> view;
    static constexpr auto name = L"VOFELO.Test.RecordingLoad";
    static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM w, LPARAM l)
    {
        if (message == WM_NCCREATE)
        {
            auto cs = reinterpret_cast<CREATESTRUCT*>(l);
            SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        if (message == WM_PAINT)
        {
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(hwnd, &ps);
            int x = static_cast<int>((GetTickCount64() / 16) % 112) * 16;
            auto source = reinterpret_cast<HDC>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
            BitBlt(dc, 0, 0, 1920, 1080, source, 1792 - x, 0, SRCCOPY);
            EndPaint(hwnd, &ps);
            return 0;
        }
        if (message == WM_LBUTTONDOWN)
        {
            DestroyWindow(hwnd);
            return 0;
        }
        return DefWindowProc(hwnd, message, w, l);
    }
    void Open()
    {
        if (GetSystemMetrics(SM_CXSCREEN) < 1920 || GetSystemMetrics(SM_CYSCREEN) < 1080)
            throw E_FAIL;
        // Scroll over a prepainted pattern in one blit so a sample cannot land between two fills.
        {
            constexpr int stride = 1792 + 1920;
            Frame frame{stride, 1080, std::vector<uint32_t>(stride * 1080, 0x203048u)};
            for (int y = 120; y < 960; ++y)
                std::fill_n(frame.pixels.begin() + y * stride + 1792, 128, 0x60c000u);
            pattern = frame.Bitmap();
            view = std::make_unique<vofelo::imaging::View>(pattern.get());
            if (!view->get())
                throw E_FAIL;
        }
        WNDCLASS wc{};
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpfnWndProc = Proc;
        wc.lpszClassName = name;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        if (!RegisterClass(&wc))
            throw E_FAIL;
        window = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, name, L"",
                                WS_POPUP | WS_VISIBLE, 0, 0, 1920, 1080, nullptr, nullptr, wc.hInstance,
                                view->get());
        if (!window)
            throw E_FAIL;
        UpdateWindow(window);
        for (int i = 0; i < 20; ++i)
        {
            Check(DwmFlush());
            if (!Grab().pixels.empty())
                return;
        }
        std::fprintf(stderr, "Test window unavailable or obstructed\n");
        throw E_FAIL;
    }
    long long captureUs = 0, checkUs = 0;
    int lastX = -1, distinct = 0, samples = 0, duplicated = 0;
    Frame Grab(vofelo::screen_frames::RegionStream* stream = nullptr)
    {
        using namespace std::chrono;
        auto begin = steady_clock::now();
        auto frame = stream ? stream->Next(false) : vofelo::screen_frames::Capture({0, 0, 1920, 1080}, false);
        auto captured = steady_clock::now();
        captureUs += duration_cast<microseconds>(captured - begin).count();
        auto reject = [&]() -> Frame {
            if (stream)
            {
                bool twoColors = std::all_of(frame.pixels.begin(), frame.pixels.end(), [](uint32_t pixel) {
                    return pixel == 0x203048u || pixel == 0x60c000u;
                });
                auto reason = frame.pixels.size() != 1920 * 1080 ? "empty or wrong size"
                              : twoColors                        ? "incomplete pattern"
                                                                 : "unexpected colors";
                std::fprintf(stderr, "Rejected %s frame: %s\n", stream->UsedDuplication() ? "DXGI" : "GDI",
                             reason);
            }
            return {};
        };
        if (frame.pixels.size() != 1920 * 1080)
            return reject();
        auto first = frame.pixels.begin() + 120 * 1920;
        auto x = std::find(first, first + 1920, 0x60c000u) - first;
        if (x > 1792 || x % 16)
            return reject();
        for (int y = 0; y < 1080; ++y)
        {
            auto row = frame.pixels.begin() + y * 1920;
            auto start = y >= 120 && y < 960 ? x : 1920;
            auto end = start == 1920 ? start : start + 128;
            auto background = [](uint32_t pixel) { return pixel == 0x203048u; };
            if (!std::all_of(row, row + start, background) ||
                !std::all_of(row + start, row + end, [](uint32_t pixel) { return pixel == 0x60c000u; }) ||
                !std::all_of(row + end, row + 1920, background))
                return reject();
        }
        if (stream && stream->UsedDuplication())
            ++duplicated;
        ++samples;
        if (lastX != x)
        {
            ++distinct;
            lastX = int(x);
        }
        checkUs += duration_cast<microseconds>(steady_clock::now() - captured).count();
        return frame;
    }
    void Animate()
    {
        auto start = GetTickCount64();
        while (GetTickCount64() - start < 5000)
        {
            MSG message{};
            while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
                DispatchMessage(&message);
            if (!IsWindow(window))
            {
                std::fprintf(stderr, "Desktop fixture closed during recording\n");
                throw E_ABORT;
            }
            InvalidateRect(window, nullptr, FALSE);
            UpdateWindow(window);
            Check(DwmFlush());
        }
    }
    ~DesktopScene()
    {
        if (window)
        {
            DestroyWindow(window);
            UnregisterClass(name, GetModuleHandle(nullptr));
        }
    }
};
void Load(bool desktop)
{
    DesktopScene scene;
    if (desktop)
        scene.Open();
    auto directory =
        std::filesystem::current_path() / (L"recording-load-" + std::to_wstring(GetTickCount64()));
    if (!std::filesystem::create_directory(directory))
        throw E_FAIL;
    for (bool video : {false, true})
    {
        auto file = directory / (video ? L"load.mp4" : L"load.gif");
        int fps = video ? 60 : 30;
        scene.distinct = scene.duplicated = scene.samples = 0;
        scene.lastX = -1;
        scene.captureUs = scene.checkUs = 0;
        std::unique_ptr<vofelo::screen_frames::RegionStream> stream;
        Recorder recorder(file, 1920, 1080, fps, video, [desktop, &stream, &scene, index = 0]() mutable {
            if (desktop && !stream)
                stream = std::make_unique<vofelo::screen_frames::RegionStream>(RECT{0, 0, 1920, 1080});
            if (desktop)
                return scene.Grab(stream.get());
            Frame frame{1920, 1080, std::vector<uint32_t>(1920 * 1080, 0x203048u)};
            int x = (index++ * 16) % 1792;
            for (int y = 120; y < 960; ++y)
                std::fill_n(frame.pixels.begin() + 1920 * y + x, 128, 0x60c000u);
            return frame;
        });
        if (desktop)
            scene.Animate();
        else
            Sleep(5000);
        recorder.Stop();
        auto start = GetTickCount64();
        while (!recorder.Inspect().Done() && GetTickCount64() - start < 30000)
            Sleep(10);
        auto status = recorder.Inspect();
        if (status.state != State::Saved)
        {
            std::fprintf(stderr, "failed stage %d after %u frames\n", int(status.failure), status.frames);
            throw E_FAIL;
        }
        auto ms = Duration(file, video);
        std::printf(
            "%s 1920x1080 @ %d FPS, elapsed=%llu ms, decoded duration=%llu ms, frames=%u, finalize=%llu ms\n",
            video ? "MP4" : "GIF", fps, status.elapsed, ms, status.frames, GetTickCount64() - start);
        if (desktop)
        {
            std::printf(
                "DXGI samples %d of %d, distinct consecutive samples %d, capture %lld us, check %lld us\n",
                scene.duplicated, scene.samples, scene.distinct, scene.captureUs, scene.checkUs);
            if (scene.distinct < 2)
                throw E_FAIL;
        }
        if (ms + 10 < status.elapsed || ms > status.elapsed + 10)
            throw E_FAIL;
        std::filesystem::remove(file);
    }
    std::filesystem::remove(directory);
}
void Run()
{
    auto directory =
        std::filesystem::current_path() / (L"recording-limits-" + std::to_wstring(GetTickCount64()));
    if (!std::filesystem::create_directory(directory))
        throw E_FAIL;
    const auto source = [index = 0u]() mutable {
        return Frame{160, 120, std::vector<uint32_t>(160 * 120, (++index * 769u) & 0xffffff)};
    };
    auto gifFile = directory / L"limit.gif", videoFile = directory / L"limit.mp4";
    auto start = GetTickCount64();
    Recorder gif(gifFile, 160, 120, 30, false, source);
    Recorder video(videoFile, 160, 120, 10, true, source);
    bool checkedGif = false;
    for (;;)
    {
        Sleep(100);
        auto wall = GetTickCount64() - start;
        if (wall > 330000)
            throw E_FAIL;
        auto status = checkedGif ? video.Inspect() : gif.Inspect();
        if (!status.Done())
            continue;
        if (status.state != State::Saved)
            throw E_FAIL;
        auto ms = Duration(checkedGif ? videoFile : gifFile, checkedGif);
        std::printf("%s wall=%llu ms, timeline=%llu ms, decoded duration=%llu ms, frames=%u\n",
                    checkedGif ? "MP4" : "GIF", wall, status.elapsed, ms, status.frames);
        std::fflush(stdout);
        auto limit = Timeline::Limit(checkedGif);
        if (status.elapsed != limit || ms != limit || wall + 100 < limit || status.frames < 2)
            throw E_FAIL;
        if (checkedGif)
            break;
        checkedGif = true;
    }
    std::filesystem::remove(gifFile);
    std::filesystem::remove(videoFile);
    std::filesystem::remove(directory);
}
} // namespace
int main(int argc, char** argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) || FAILED(MFStartup(MF_VERSION)))
        return 1;
    int result = 0;
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--load")
            Load(false);
        else if (argc == 2 && std::string_view(argv[1]) == "--desktop-load")
            Load(true);
        else if (argc == 1)
            Run();
        else
            throw E_INVALIDARG;
    }
    catch (HRESULT hr)
    {
        std::fprintf(stderr, "FAIL recording check, HRESULT %08lx\n", hr);
        result = 2;
    }
    catch (...)
    {
        std::fprintf(stderr, "FAIL real-time recording limits\n");
        result = 2;
    }
    MFShutdown();
    CoUninitialize();
    return result;
}
