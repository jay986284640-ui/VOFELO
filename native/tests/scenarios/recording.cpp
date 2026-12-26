#include <vofelo/recording/session.hpp>
#include <dwmapi.h>
#include <array>
#include <string_view>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdio>
#include <stdexcept>

namespace
{
using namespace vofelo::recording;
using Microsoft::WRL::ComPtr;
void Require(bool ok, const char* what)
{
    if (!ok)
        throw std::runtime_error(what);
}
HWND Find(const wchar_t* name)
{
    HWND result = nullptr;
    while ((result = FindWindowEx(nullptr, result, name, nullptr)) != nullptr)
        if (GetWindowThreadProcessId(result, nullptr) == GetCurrentThreadId())
            return result;
    return nullptr;
}
bool quitPosted = false;
template <class T> void Wait(T ready, const char* what)
{
    auto start = GetTickCount64();
    while (GetTickCount64() - start < 5000)
    {
        MSG message{};
        while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
                quitPosted = true;
            TranslateMessage(&message);
            DispatchMessage(&message);
        }
        if (ready())
            return;
        Sleep(10);
    }
    throw std::runtime_error(what);
}
int answer = IDCANCEL;
void CALLBACK AnswerExit(HWND, UINT, UINT_PTR timer, DWORD)
{
    auto dialog = Find(L"#32770");
    if (dialog && GetWindow(dialog, GW_OWNER) == Find(L"VOFELO.Native.Recording"))
    {
        KillTimer(nullptr, timer);
        PostMessage(dialog, WM_COMMAND, answer, 0);
    }
}
struct TestPointer
{
    POINT original{};
    HCURSOR shape = nullptr;
    bool moved = false;

    void Place(HWND target)
    {
        // One opaque black pixel at a nonzero hotspot on a transparent 32 x 32 cursor.
        std::array<BYTE, 128> mask{}, color{};
        mask.fill(0xff);
        mask[9 * 4] = 0xfe;
        shape = CreateCursor(GetModuleHandle(nullptr), 7, 9, 32, 32, mask.data(), color.data());
        Require(shape && GetCursorPos(&original), "cursor setup");
        SetClassLongPtr(target, GCLP_HCURSOR, reinterpret_cast<LONG_PTR>(shape));
        moved = SetCursorPos(150, 150) != FALSE;
        Require(moved && WindowFromPoint({150, 150}) == target, "cursor placement");
        // The pointer may already be at the test pixel, so no mouse move is guaranteed.
        SendMessage(target, WM_SETCURSOR, WPARAM(target), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
        Wait(
            [&] {
                CURSORINFO info{sizeof(info)};
                return GetCursorInfo(&info) && info.hCursor == shape && (info.flags & CURSOR_SHOWING) &&
                       info.ptScreenPos.x == 150 && info.ptScreenPos.y == 150;
            },
            "test cursor visibility");
    }
    ~TestPointer()
    {
        POINT now{};
        if (moved && GetCursorPos(&now) && now.x == 150 && now.y == 150)
            SetCursorPos(original.x, original.y);
        if (shape)
        {
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
            DestroyCursor(shape);
        }
    }
};
bool Matches(const Frame& frame, bool pointer)
{
    if (frame.width != 160 || frame.height != 120 || frame.pixels.size() != 160 * 120)
        return false;
    for (size_t i = 0; i < frame.pixels.size(); ++i)
        if (frame.pixels[i] != (pointer && i == 30 * 160 + 30 ? 0u : 0xffffffu))
            return false;
    return true;
}
void Verify(const std::filesystem::path& path)
{
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(factory.GetAddressOf())));
    Check(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                             WICDecodeMetadataCacheOnLoad, &decoder));
    UINT count = 0;
    Check(decoder->GetFrameCount(&count));
    Require(count >= 6, "encoded frame count");
    bool sawClear = false;
    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IWICBitmapFrameDecode> page;
        ComPtr<IWICFormatConverter> converter;
        Check(decoder->GetFrame(i, &page));
        Check(factory->CreateFormatConverter(&converter));
        Check(converter->Initialize(page.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr,
                                    0, WICBitmapPaletteTypeCustom));
        auto pixel = [&](int x, int y) {
            BYTE rgb[3]{};
            WICRect region{x, y, 1, 1};
            Check(converter->CopyPixels(&region, 3, 3, rgb));
            return RGB(rgb[2], rgb[1], rgb[0]);
        };
        constexpr auto white = RGB(255, 255, 255);
        auto inkPixels = [&](int x, int y, int width, int height, int channel) {
            std::vector<BYTE> regionPixels(size_t(width) * height * 3);
            WICRect region{x, y, width, height};
            Check(converter->CopyPixels(&region, UINT(width * 3), UINT(regionPixels.size()),
                                        regionPixels.data()));
            int total = 0;
            for (size_t j = 0; j < regionPixels.size(); j += 3)
            {
                if (channel < 0)
                    total +=
                        regionPixels[j] != 255 || regionPixels[j + 1] != 255 || regionPixels[j + 2] != 255;
                else
                    total += regionPixels[j + channel] > 180 && regionPixels[j + 2 - channel] < 170;
            }
            return total;
        };
        Require(!inkPixels(1, 54, 30, 21, -1), "draft or placement indicator in encoded frame");
        if (i == 0)
            Require(pixel(80, 60) == white && pixel(30, 30) == white, "clean first frame");
        if (pixel(30, 30) == RGB(0, 0, 0) && pixel(80, 60) == white && pixel(80, 22) == white &&
            pixel(15, 92) == white && pixel(115, 78) == white && pixel(80, 47) == white)
        {
            Require(!inkPixels(0, 0, 41, 18, -1), "clear removes all labels");
            sawClear = true;
        }
        if (i != count - 1)
            continue;
        Require(pixel(30, 30) == RGB(0, 0, 0), "cursor option in final frame");
        Require(inkPixels(3, 0, 13, 19, 0) > 4, "blue text");
        Require(inkPixels(17, 0, 11, 19, 2) > 4 && inkPixels(30, 0, 11, 19, 2) > 4, "two red numbers");
        Require(pixel(80, 60) == RGB(255, 36, 0), "red pen");
        Require(pixel(80, 22) == RGB(36, 109, 255) && pixel(113, 31) == pixel(80, 22) &&
                    pixel(80, 25) == pixel(80, 22),
                "thick blue arrow with head");
        Require(pixel(80, 47) == pixel(80, 22) && pixel(80, 50) == white, "thin straight line");
        Require(pixel(15, 92) == RGB(0, 182, 85) && pixel(40, 92) == white, "green rectangle outline");
        Require(pixel(115, 78) == RGB(255, 218, 0) && pixel(115, 93) == white, "yellow ellipse outline");
    }
    Require(sawClear, "clear reached the encoded frames");
}
void Run(bool desktop)
{
    auto directory = std::filesystem::current_path() / (L"ui-recording-" + std::to_wstring(GetTickCount64()));
    Require(std::filesystem::create_directory(directory), "isolated output");
    auto path = directory / L"test.gif";
    RECT area{120, 120, 280, 240};
    TestPointer pointerShape;
    WNDCLASS wc{};
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpfnWndProc = DefWindowProc;
    wc.lpszClassName = L"VOFELO.RecordingTest";
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    Require(RegisterClass(&wc) != 0, "register fixture");
    auto target =
        CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE,
                       area.left, area.top, 160, 120, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
    Require(target != nullptr, "target");
    if (desktop)
    {
        UpdateWindow(target);
        Check(DwmFlush());
        Require(WindowFromPoint({200, 180}) == target &&
                    Matches(vofelo::screen_frames::Capture(area, false), false),
                "solid test window");
    }
    std::unique_ptr<vofelo::screen_frames::RegionStream> stream;
    std::atomic<bool> mismatch = false;
    std::atomic<int> duplicated = 0;
    std::atomic<int> count = 0;
    std::atomic<bool> cursor = false;
    bool cancel = true;
    Session session;
    auto picker = [&](HWND, bool video) {
        if (video || cancel)
            return std::filesystem::path{};
        return path;
    };
    // Reject unexpected desktop contents before encoding. Never write arbitrary screen pixels.
    auto source = [&](RECT rect, bool pointer) {
        if (!EqualRect(&rect, &area))
            return Frame{};
        Frame frame;
        if (desktop)
        {
            if (!stream)
                stream = std::make_unique<vofelo::screen_frames::RegionStream>(rect);
            frame = stream->Next(pointer);
            if (stream->UsedDuplication())
                ++duplicated;
            if (!Matches(frame, pointer))
            {
                mismatch = true;
                frame = {};
            }
        }
        if (frame.pixels.empty())
        {
            frame = Frame{160, 120, std::vector<uint32_t>(160 * 120, 0xffffffu)};
            if (pointer)
                frame.pixels[30 * 160 + 30] = 0;
        }
        cursor = pointer;
        ++count;
        return frame;
    };
    Require(
        session.Open(area, [](const wchar_t* text) { return std::wstring(text); }, picker, source), "open");
    auto bar = Find(L"VOFELO.Native.Recording");
    DWORD affinity = 0;
    Require(bar && GetWindowDisplayAffinity(bar, &affinity) && affinity == WDA_EXCLUDEFROMCAPTURE,
            "toolbar affinity");
    auto tips = Find(L"tooltips_class32");
    Require(tips && GetWindow(tips, GW_OWNER) == bar && GetWindowDisplayAffinity(tips, &affinity) &&
                affinity == WDA_EXCLUDEFROMCAPTURE,
            "recording tooltip affinity");
    auto click = [&](int id) { SendDlgItemMessage(bar, id, BM_CLICK, 0, 0); };
    Require(SendDlgItemMessage(bar, 701, CB_GETCURSEL, 0, 0) == 0 &&
                SendDlgItemMessage(bar, 702, CB_GETCURSEL, 0, 0) == 3,
            "GIF 30 FPS");
    Require(!IsWindowEnabled(GetDlgItem(bar, 710)) && !IsWindowEnabled(GetDlgItem(bar, 709)) &&
                IsDlgButtonChecked(bar, 710) == BST_CHECKED && IsDlgButtonChecked(bar, 722) == BST_CHECKED,
            "default pen and width");
    RECT client{};
    GetClientRect(bar, &client);
    for (int id = 701; id <= 723; ++id)
    {
        RECT r{};
        auto button = GetDlgItem(bar, id);
        Require(button && IsWindowVisible(button) && GetWindowRect(button, &r), "toolbar control");
        MapWindowPoints(nullptr, bar, reinterpret_cast<POINT*>(&r), 2);
        Require(r.left >= 0 && r.top >= 0 && r.right <= client.right && r.bottom <= client.bottom,
                "toolbar control clipped");
    }
    click(703);
    Require(!count && !IsWindowEnabled(GetDlgItem(bar, 704)) && !std::filesystem::exists(path), "cancel");
    RECT initial{};
    if (desktop)
    {
        Require(GetWindowRect(bar, &initial) && SetWindowPos(bar, HWND_TOPMOST, 120, 130, 0, 0, SWP_NOSIZE),
                "overlap toolbar");
        UpdateWindow(bar);
        Check(DwmFlush());
        Require(GetAncestor(WindowFromPoint({200, 180}), GA_ROOT) == bar, "toolbar covers target");
    }
    cancel = false;
    click(703);
    Wait([&] { return count >= 4; }, "first frames");
    click(704);
    Sleep(75);
    auto paused = count.load();
    if (desktop)
    {
        Require(!mismatch && Matches(vofelo::screen_frames::Capture(area, false), false),
                "toolbar leaked into captured frame");
        Require(SetWindowPos(bar, HWND_TOPMOST, initial.left, initial.top, 0, 0, SWP_NOSIZE) != FALSE,
                "restore toolbar");
    }
    click(705);
    click(706);
    auto ink = Find(L"VOFELO.Native.Ink");
    Require(ink && GetWindowDisplayAffinity(ink, &affinity) && affinity == WDA_EXCLUDEFROMCAPTURE,
            "ink affinity");
    SendMessage(ink, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(40, 60));
    SendMessage(ink, WM_LBUTTONUP, 0, MAKELPARAM(120, 60));
    Require(IsWindowEnabled(GetDlgItem(bar, 707)) != FALSE, "undo enabled");
    click(707);
    Require(IsWindowEnabled(GetDlgItem(bar, 708)) != FALSE, "redo enabled");
    click(708);
    SendMessage(ink, WM_RBUTTONUP, 0, 0);
    Require((GetWindowLongPtr(ink, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0, "right click exits drawing");
    auto shape = [&](int tool, int color, int width, int x, int y, int right, int bottom) {
        click(tool);
        click(color);
        click(width);
        Require(IsDlgButtonChecked(bar, tool) == BST_CHECKED &&
                    IsDlgButtonChecked(bar, width) == BST_CHECKED &&
                    !(GetWindowLongPtr(ink, GWL_EXSTYLE) & WS_EX_TRANSPARENT),
                "tool activates drawing");
        SendMessage(ink, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessage(ink, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(80, 70));
        SendMessage(ink, WM_LBUTTONUP, 0, MAKELPARAM(right, bottom));
    };
    shape(712, 718, 723, 45, 22, 130, 22);
    shape(711, 718, 721, 15, 47, 145, 47);
    shape(713, 719, 721, 69, 110, 15, 80);
    shape(714, 720, 722, 85, 78, 145, 108);
    auto place = [&](int x, int y) {
        SendMessage(ink, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessage(ink, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    };
    click(715);
    click(718);
    click(721);
    wchar_t caption[32]{};
    GetDlgItemText(bar, 721, caption, 32);
    Require(std::wstring_view(caption) == L"16 px", "font sizes");
    place(3, 0);
    auto edit = GetDlgItem(bar, 724);
    Require(edit && IsWindowVisible(edit) && GetFocus() == edit && !IsWindowVisible(GetDlgItem(bar, 710)) &&
                !IsWindowEnabled(GetDlgItem(bar, 707)),
            "edit mode");
    SetWindowText(edit, L"A");
    MSG editKey{edit, WM_KEYDOWN, 'Z'};
    Require(!session.Filter(editKey), "text edit owns undo");
    editKey.wParam = VK_RETURN;
    Require(session.Filter(editKey) && !IsWindowVisible(edit), "enter applies text");
    click(716);
    click(717);
    place(17, 0);
    place(30, 0);
    click(707);
    click(708);
    click(710);
    GetDlgItemText(bar, 722, caption, 32);
    Require(std::wstring_view(caption) == L"4 px" && IsDlgButtonChecked(bar, 722) == BST_CHECKED,
            "preserve pen width independently");
    click(715);
    place(3, 56);
    SetWindowText(edit, L"AA");
    click(726);
    Require(!IsWindowVisible(edit), "cancel draft button");
    click(709);
    Require(!IsWindowEnabled(GetDlgItem(bar, 709)) && IsWindowEnabled(GetDlgItem(bar, 707)), "clear all");
    click(707);
    Require(IsWindowEnabled(GetDlgItem(bar, 709)) && IsWindowEnabled(GetDlgItem(bar, 708)), "undo clear");
    if (desktop)
    {
        UpdateWindow(ink);
        Check(DwmFlush());
        Require(WindowFromPoint({200, 180}) == ink &&
                    Matches(vofelo::screen_frames::Capture(area, false), false),
                "drawing layer excluded");
    }
    MSG escape{GetDlgItem(bar, 715), WM_KEYDOWN, VK_ESCAPE};
    Require(session.Filter(escape), "Escape with toolbar focus");
    Wait([&] { return WindowFromPoint({200, 180}) == target; }, "pointer passes through ink after Escape");
    if (desktop)
    {
        pointerShape.Place(target);
        UpdateWindow(ink);
        Check(DwmFlush());
        Require(Matches(vofelo::screen_frames::Capture(area, false), false), "committed ink excluded");
        Require(Matches(vofelo::screen_frames::Capture(area, true), true), "cursor hotspot");
        // A second stream for the same output may be denied by DXGI while the first is paused.
        vofelo::screen_frames::RegionStream second(area);
        Require(Matches(second.Next(false), false) && Matches(second.Next(true), true), "second stream");
        std::puts(second.UsedDuplication() ? "Second stream used DXGI" : "Second stream used GDI");
    }
    click(708);
    Require(!IsWindowEnabled(GetDlgItem(bar, 709)), "redo clear");
    Require(count == paused && !cursor, "pause while drawing");
    click(704);
    Wait([&] { return cursor && count >= paused + 4; }, "resume");
    click(707);
    auto restored = count.load();
    Wait([&] { return count >= restored + 4; }, "undo clear during recording");
    if (desktop)
    {
        click(705);
        auto beforeToggle = count.load();
        Wait([&] { return !cursor && count >= beforeToggle + 3; }, "disable cursor without residual pixels");
    }
    click(715);
    place(3, 56);
    Require(IsWindowVisible(edit) && !GetWindowTextLength(edit), "fresh draft");
    SetWindowText(edit, L"AA");
    auto draft = count.load();
    Wait([&] { return count >= draft + 4; }, "record while typing");
    editKey.wParam = VK_ESCAPE;
    Require(session.Filter(editKey) && !IsWindowVisible(edit) &&
                !(GetWindowLongPtr(ink, GWL_EXSTYLE) & WS_EX_TRANSPARENT),
            "escape cancels only the draft");
    SendMessage(ink, WM_KEYDOWN, VK_ESCAPE, 0);
    if (desktop)
    {
        Wait([&] { return Matches(vofelo::screen_frames::Capture(area, true), true); },
             "fixture cursor after draft");
        auto beforeToggle = count.load();
        click(705);
        Wait([&] { return cursor && count >= beforeToggle + 3; }, "restore cursor");
    }
    click(704);
    SendMessage(bar, WM_CLOSE, 0, 0);
    Wait([&] { return !session.Active(); }, "finalize after close");
    Require(!IsWindow(ink) && !IsWindow(bar), "release windows");
    if (desktop)
    {
        std::printf("DXGI samples %d of %d\n", duplicated.load(), count.load());
        stream.reset();
    }
    DestroyWindow(target);
    UnregisterClass(wc.lpszClassName, wc.hInstance);
    Require(!mismatch, "ink or pointer mismatch during recording");
    Verify(path);
    std::filesystem::remove(path);
    desktop = false;
    count = 0;
    Require(
        session.Open(area, [](const wchar_t* text) { return std::wstring(text); }, picker, source), "reopen");
    bar = Find(L"VOFELO.Native.Recording");
    Require(IsDlgButtonChecked(bar, 710) == BST_CHECKED && IsDlgButtonChecked(bar, 722) == BST_CHECKED &&
                !IsWindowEnabled(GetDlgItem(bar, 707)),
            "new session resets styles and undo");
    click(703);
    Wait([&] { return count >= 4; }, "second recording");
    answer = IDCANCEL;
    Require(SetTimer(nullptr, 0, 50, AnswerExit) && session.DeferExit(), "cancel app exit");
    auto before = count.load();
    Wait([&] { return count >= before + 3; }, "resume after canceled exit");
    Require(!quitPosted, "unexpected quit");
    answer = IDOK;
    Require(SetTimer(nullptr, 0, 50, AnswerExit) && session.DeferExit(), "confirm app exit");
    Wait([&] { return quitPosted && !session.Active(); }, "delayed quit");
    Require(std::filesystem::file_size(path) > 0, "save before quit");
    std::filesystem::remove(path);
    std::filesystem::remove(directory);
}
} // namespace
int main(int argc, char** argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 1;
    int result = 0;
    try
    {
        bool desktop = argc == 2 && std::string_view(argv[1]) == "--desktop";
        Require(argc == 1 || desktop, "usage: recording_ui_check [--desktop]");
        Run(desktop);
        if (desktop)
            std::puts("PASS desktop toolbar and ink exclusion, real cursor hotspot and decoded GIF");
        std::puts(
            "PASS cancel, GIF defaults, pause, pointer flag, text, numbering, draft exclusion, five shapes, "
            "colors, widths, clear/undo/redo, "
            "Esc pass-through, "
            "exclusion flags, close while paused, decoded pixels, exit cancellation and save before quit");
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL %s\n", e.what());
        result = 2;
    }
    catch (HRESULT hr)
    {
        std::fprintf(stderr, "FAIL HRESULT %08lx\n", hr);
        result = 3;
    }
    CoUninitialize();
    return result;
}
