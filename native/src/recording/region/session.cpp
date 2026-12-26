#include <vofelo/controls/appearance.hpp>
#include <vofelo/controls/toolbar.hpp>
#include <vofelo/recording/session.hpp>
#include "controls.hpp"
#include <windowsx.h>
#include <objbase.h>
#include <commdlg.h>
#include <algorithm>
namespace vofelo::recording
{
namespace
{
constexpr auto kBar = L"VOFELO.Native.Recording", kInk = L"VOFELO.Native.Ink";

std::filesystem::path ChooseFile(HWND window, bool video)
{
    wchar_t name[32768] = L"VOFELO";
    OPENFILENAME f{sizeof(f)};
    f.lpstrFile = name;
    f.nMaxFile = 32768;
    f.hwndOwner = window;
    f.lpstrFilter = video ? L"MP4 (*.mp4)\0*.mp4\0" : L"GIF (*.gif)\0*.gif\0";
    f.lpstrDefExt = video ? L"mp4" : L"gif";
    f.Flags = OFN_NOCHANGEDIR | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileName(&f))
        return {};

    return name;
}
std::wstring Time(ULONGLONG ms)
{
    wchar_t result[24]{};
    swprintf_s(result, L"%02llu:%02llu", ms / 60000, (ms / 1000) % 60);
    return result;
}
} // namespace
Session::~Session()
{
    if (window_)
        DestroyWindow(window_);
}
bool Session::DeferExit()
{
    if (choosing_ || exiting_)
        return true;
    if (!recorder_)
        return false;
    auto state = recorder_->Inspect().state;
    if (state == State::Recording || state == State::Paused)
    {
        // Exclude the exit prompt and restore the prior pause state on cancellation.
        if (state == State::Recording)
            recorder_->Toggle();
        if (MessageBox(window_, text_(L"停止并保存录制后退出？").c_str(), L"VOFELO",
                       MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
        {
            if (recorder_ && state == State::Recording)
                recorder_->Toggle();
            return true;
        }
    }
    if (!recorder_)
        return false;
    exiting_ = true;
    recorder_->Stop();
    return true;
}
void Session::Start()
{
    if (recorder_ || choosing_)
        return;
    video_ = SendDlgItemMessage(window_, Format, CB_GETCURSEL, 0, 0) == 1;
    constexpr int rates[] = {10, 15, 24, 30, 60};
    auto index = SendDlgItemMessage(window_, Rate, CB_GETCURSEL, 0, 0);
    if (index < 0 || index >= 5)
        return;
    choosing_ = true;
    auto target = picker_(window_, video_);
    choosing_ = false;
    if (!window_)
        return;
    if (closing_)
    {
        DestroyWindow(window_);
        return;
    }
    if (target.empty())
        return;
    input_ = std::make_shared<Input>();
    input_->cursor = IsDlgButtonChecked(window_, Cursor) == BST_CHECKED;
    auto capture = capture_;
    if (!capture)
    {
        capture = [stream = std::shared_ptr<screen_frames::RegionStream>{}](RECT area, bool cursor) mutable {
            if (!stream)
                stream = std::make_shared<screen_frames::RegionStream>(area);
            return stream->Next(cursor);
        };
    }
    auto source = [area = area_, capture = std::move(capture), input = input_] {
        auto frame = capture(area, input->cursor.load());
        auto strokes = input->strokes.load();
        if (strokes && !strokes->empty())
        {
            auto bitmap = frame.Bitmap();
            imaging::View view(bitmap.get());
            if (!view.get())
                throw E_FAIL;
            for (const auto& mark : *strokes)
                mark->Draw(view.get());
            GdiFlush();
            BITMAP info{};
            if (!GetObject(bitmap.get(), sizeof(info), &info) || !info.bmBits)
                throw E_FAIL;
            memcpy(frame.pixels.data(), info.bmBits, frame.pixels.size() * 4);
        }
        return frame;
    };
    if (!SetTimer(window_, 1, 50, nullptr))
        throw E_FAIL;
    recorder_ = std::make_unique<Recorder>(target, area_.right - area_.left, area_.bottom - area_.top,
                                           rates[index], video_, std::move(source));
    EnableWindow(GetDlgItem(window_, Format), FALSE);
    EnableWindow(GetDlgItem(window_, Rate), FALSE);
    EnableWindow(GetDlgItem(window_, Pause), TRUE);
    EnableInk(true);
    controls::ToolButton(GetDlgItem(window_, StartStop), controls::Icon::Stop);
    SetDlgItemText(window_, StartStop, text_(L"停止并保存").c_str());
    Tick();
}
void Session::Tick()
{
    if (!recorder_)
        return;
    auto status = recorder_->Inspect();
    if ((status.Done() || status.state == State::Saving) && typing_)
        FinishText(false);
    if (status.Done())
    {
        KillTimer(window_, 1);
        recorder_.reset();
        if (overlay_)
            DestroyWindow(overlay_);
        input_.reset();
        ink_ = {};
        if (status.state == State::Recovered)
        {
            auto message = text_(L"无法替换目标文件，成片已另存") + L"\n" + status.recovery.wstring();
            MessageBox(window_, message.c_str(), L"VOFELO", MB_ICONWARNING);
        }
        else if (status.state == State::Failed)
        {
            auto reason = status.failure == Failure::DiskFull  ? L"磁盘空间不足，录制未保存"
                          : status.failure == Failure::Capture ? L"截图失败"
                          : status.failure == Failure::OpenWriter
                              ? L"无法创建录制文件，请检查保存位置或切换格式"
                              : L"录制失败";
            MessageBox(window_, text_(reason).c_str(), L"VOFELO", MB_ICONWARNING);
        }
        if (exiting_ || closing_ || status.state != State::Failed)
        {
            DestroyWindow(window_);
            if (exiting_)
                PostQuitMessage(0);
            return;
        }
        for (int id : {Format, Rate, StartStop, Cursor})
            EnableWindow(GetDlgItem(window_, id), TRUE);
        EnableWindow(GetDlgItem(window_, Pause), FALSE);
        EnableInk(false);
        controls::ToolButton(GetDlgItem(window_, StartStop), controls::Icon::Record);
        controls::ToolButton(GetDlgItem(window_, Pause), controls::Icon::Pause);
        controls::ToolButton(GetDlgItem(window_, Draw), controls::Icon::Edit);
        SetDlgItemText(window_, StartStop, text_(L"开始录制").c_str());
        SetDlgItemText(window_, Draw, text_(L"标注").c_str());
        SetDlgItemText(window_, Pause, text_(L"暂停录制").c_str());
        SetWindowText(window_, text_(L"区域录制").c_str());
        return;
    }
    if (status.state == State::Saving)
    {
        if (overlay_)
            DestroyWindow(overlay_);
        EnableInk(false);
        for (int id : {StartStop, Pause, Cursor})
            EnableWindow(GetDlgItem(window_, id), FALSE);
    }
    auto title = text_(status.state == State::Saving   ? L"正在保存录制"
                       : status.state == State::Paused ? L"已暂停"
                                                       : L"区域录制") +
                 L" · " + Time(status.elapsed) + L" / " + Time(Timeline::Limit(video_));
    SetWindowText(window_, title.c_str());
}
void Session::Publish()
{
    if (!input_)
        return;
    input_->strokes.store(ink_.Snapshot());
    EnableWindow(GetDlgItem(window_, UndoInk), ink_.CanUndo());
    EnableWindow(GetDlgItem(window_, RedoInk), ink_.CanRedo());
    EnableWindow(GetDlgItem(window_, ClearInk), ink_.CanClear());
    if (overlay_)
        InvalidateRect(overlay_, nullptr, TRUE);
}
void Session::ClipOverlay()
{
    RECT controls{};
    if (!overlay_ || !GetWindowRect(window_, &controls))
        return;
    OffsetRect(&controls, -area_.left, -area_.top);
    auto region = CreateRectRgn(0, 0, area_.right - area_.left, area_.bottom - area_.top);
    auto bar = CreateRectRgnIndirect(&controls);
    if (region &&
        (!bar || CombineRgn(region, region, bar, RGN_DIFF) == ERROR || !SetWindowRgn(overlay_, region, TRUE)))
        DeleteObject(region);
    if (bar)
        DeleteObject(bar);
}
void Session::Annotate()
{
    if (!overlay_ &&
        !CreateWindowEx(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kInk, L"", WS_POPUP, area_.left,
                        area_.top, area_.right - area_.left, area_.bottom - area_.top, window_, nullptr,
                        GetModuleHandle(nullptr), this))
        throw E_FAIL;
    drawing_ = !drawing_;
    if (GetCapture() == overlay_)
        ReleaseCapture();
    auto style = GetWindowLongPtr(overlay_, GWL_EXSTYLE);
    constexpr LONG_PTR passThrough = WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
    SetWindowLongPtr(overlay_, GWL_EXSTYLE, drawing_ ? style & ~passThrough : style | passThrough);
    // Keep committed marks visible after Esc without intercepting the target's mouse events.
    if (!SetLayeredWindowAttributes(overlay_, GetSysColor(COLOR_BTNFACE), drawing_ ? 48 : 255,
                                    drawing_ ? LWA_ALPHA : LWA_COLORKEY) ||
        !SetWindowDisplayAffinity(overlay_, WDA_EXCLUDEFROMCAPTURE))
    {
        DestroyWindow(overlay_);
        throw E_FAIL;
    }
    ClipOverlay();
    ShowWindow(overlay_, drawing_ ? SW_SHOW : SW_SHOWNOACTIVATE);
    InvalidateRect(overlay_, nullptr, TRUE);
    SetFocus(drawing_ ? overlay_ : window_);
    controls::ToolButton(GetDlgItem(window_, Draw),
                         drawing_ ? controls::Icon::Checkmark : controls::Icon::Edit);
    SetDlgItemText(window_, Draw, text_(drawing_ ? L"完成" : L"标注").c_str());
}
bool Session::Open(RECT area, imaging::Text text, Picker picker, Capture capture)
{
    if (window_)
        return false;
    text_ = std::move(text);
    area_ = area;
    picker_ = picker ? std::move(picker) : ChooseFile;
    capture_ = std::move(capture);
    drawing_ = exiting_ = closing_ = choosing_ = false;
    ink_ = {};
    WNDCLASS wc{};
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpfnWndProc = Proc;
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    for (auto name : {kBar, kInk})
    {
        wc.lpszClassName = name;
        wc.hCursor = LoadCursor(nullptr, name == kBar ? IDC_ARROW : IDC_CROSS);
        if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
    }
    if (!CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kBar, text_(L"区域录制").c_str(),
                        WS_CAPTION | WS_SYSMENU, area.left, area.top, 1, 1, nullptr, nullptr, wc.hInstance,
                        this))
        return false;
    try
    {
        if (!SetWindowDisplayAffinity(window_, WDA_EXCLUDEFROMCAPTURE))
            throw E_FAIL;
        CreateControls();
        controls::ThemeWindow(window_);
        controls::Toolbar(
            window_, true,
            {{UndoInk, L"Ctrl+Z"}, {RedoInk, L"Ctrl+Y"}, {AddText, L"Enter"}, {CancelText, L"Esc"}});
        Layout(area, true);
    }
    catch (...)
    {
        DestroyWindow(window_);
        return false;
    }
    ShowWindow(window_, SW_SHOW);
    return true;
}
LRESULT CALLBACK Session::Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_NCCREATE)
    {
        auto cs = reinterpret_cast<CREATESTRUCT*>(l);
        auto self = static_cast<Session*>(cs->lpCreateParams);
        if (cs->hwndParent)
            self->overlay_ = hwnd;
        else
            self->window_ = hwnd;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto self = reinterpret_cast<Session*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (!self)
        return DefWindowProc(hwnd, msg, w, l);
    try
    {
        return self->Message(hwnd, msg, w, l);
    }
    catch (...)
    {
        self->choosing_ = false;
        if (self->recorder_)
            self->recorder_->Stop();
        else
        {
            KillTimer(hwnd, 1);
            MessageBox(hwnd, self->text_(L"录制失败").c_str(), L"VOFELO", MB_ICONWARNING);
        }
        return 0;
    }
}
LRESULT Session::Message(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (hwnd == overlay_)
    {
        switch (msg)
        {
        case WM_LBUTTONDOWN: {
            if (!drawing_)
                return 0;
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            auto tool = kTools[tool_];
            if (tool == annotation::Tool::Text)
            {
                BeginText(point);
                return 0;
            }
            SetFocus(hwnd);
            if (tool == annotation::Tool::Number)
            {
                if (ink_.AddLabel(tool, point, CanvasSize(), kColors[color_], kTextSizes[textSize_]))
                    Publish();
                return 0;
            }
            SetCapture(hwnd);
            if (GetCapture() == hwnd)
            {
                ink_.Begin(point, tool, kColors[color_], kWidths[width_]);
                Publish();
            }
            return 0;
        }
        case WM_MOUSEMOVE:
        case WM_LBUTTONUP:
            if (ink_.Active() && GetCapture() == hwnd)
            {
                POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                if (msg == WM_LBUTTONUP)
                {
                    ink_.Finish(point);
                    ReleaseCapture();
                }
                else
                    ink_.Move(point);
                Publish();
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (ink_.Active())
            {
                ink_.Cancel();
                Publish();
            }
            return 0;
        case WM_KEYDOWN:
            if (typing_)
            {
                if (w == VK_ESCAPE)
                    FinishText(false);
                return 0;
            }
            if (w == VK_ESCAPE && drawing_)
                Annotate();
            else if ((w == 'Z' || w == 'Y') && GetKeyState(VK_CONTROL) < 0)
            {
                ink_.Undo(w == 'Y');
                Publish();
            }
            return 0;
        case WM_RBUTTONUP:
            if (typing_)
                FinishText(false);
            else if (drawing_)
                Annotate();
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(hwnd, &ps);
            if (auto scene = input_ ? input_->strokes.load() : nullptr)
                for (const auto& mark : *scene)
                    mark->Draw(dc);
            if (typing_)
            {
                // The placement indicator is only painted on the excluded overlay.
                RECT marker{textPoint_.x, textPoint_.y, textPoint_.x + 2,
                            textPoint_.y + kTextSizes[textSize_]};
                FillRect(dc, &marker, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            overlay_ = nullptr;
            drawing_ = false;
            ink_.Cancel();
            Publish();
            break;
        }
    }
    else
    {
        switch (msg)
        {
        case WM_DRAWITEM:
            if (w >= Red && w <= Yellow)
            {
                PaintColor(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));
                return TRUE;
            }
            break;
        case WM_DPICHANGED: {
            auto rect = reinterpret_cast<const RECT*>(l);
            if (GetDlgItem(hwnd, CancelText))
                Layout(*rect, false);
            return 0;
        }
        case WM_TIMER:
            Tick();
            return 0;
        case WM_COMMAND:
            if (LOWORD(w) == StartStop)
            {
                if (recorder_)
                {
                    recorder_->Stop();
                    Tick();
                }
                else
                    Start();
                return 0;
            }
            if (!recorder_ || recorder_->Inspect().state == State::Saving || recorder_->Inspect().Done())
                return 0;
            if (typing_ && LOWORD(w) != Pause && LOWORD(w) != Cursor)
            {
                if (LOWORD(w) == AddText || LOWORD(w) == CancelText)
                    FinishText(LOWORD(w) == AddText);
                return 0;
            }
            if (LOWORD(w) >= Pen && LOWORD(w) <= Thick && HIWORD(w) == BN_CLICKED)
            {
                SelectStyle(LOWORD(w));
                if (!drawing_)
                    Annotate();
                return 0;
            }
            switch (LOWORD(w))
            {
            case Pause:
                recorder_->Toggle();
                controls::ToolButton(GetDlgItem(hwnd, Pause), recorder_->Inspect().state == State::Paused
                                                                  ? controls::Icon::Play
                                                                  : controls::Icon::Pause);
                SetDlgItemText(
                    hwnd, Pause,
                    text_(recorder_->Inspect().state == State::Paused ? L"继续录制" : L"暂停录制").c_str());
                Tick();
                break;
            case Cursor:
                input_->cursor = IsDlgButtonChecked(hwnd, Cursor) == BST_CHECKED;
                break;
            case Draw:
                Annotate();
                break;
            case UndoInk:
            case RedoInk:
                ink_.Undo(LOWORD(w) == RedoInk);
                Publish();
                break;
            case ClearInk:
                ink_.Clear();
                Publish();
                break;
            }
            return 0;
        case WM_MOVE:
            ClipOverlay();
            break;
        case WM_CLOSE:
        case WM_DISPLAYCHANGE:
            if (recorder_)
            {
                closing_ = true;
                recorder_->Stop();
                Tick();
            }
            else if (choosing_)
                closing_ = true;
            else
                DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, 1);
            recorder_.reset();
            break;
        case WM_NCDESTROY:
            window_ = nullptr;
            typing_ = false;
            input_.reset();
            font_.reset();
            ink_ = {};
            break;
        }
    }
    return DefWindowProc(hwnd, msg, w, l);
}
} // namespace vofelo::recording
