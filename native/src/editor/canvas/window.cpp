#include <vofelo/controls/appearance.hpp>
#include <vofelo/controls/toolbar.hpp>
#include <vofelo/editor/window.hpp>
#include <vofelo/editor/toolbar.hpp>
#include <vofelo/editor/export.hpp>
#include <windowsx.h>
#include <commdlg.h>
#include <algorithm>
namespace vofelo::editor
{
using annotation::Mark;
using annotation::Tool;
namespace
{
constexpr auto kEditor = L"VOFELO.Native.Editor", kCanvas = L"VOFELO.Native.Editor.Canvas";
enum CommandId
{
    Undo = 501,
    Copy,
    Pen,
    Box,
    Crop,
    Reset,
    SaveImage,
    Close,
    Redo,
    Pin,
    Tools,
    Color,
    Width,
    Font,
    Fill,
    Apply,
    Recognize
};
using controls::Icon;
constexpr int order[] = {Pen,  Box,   Tools,     Color, Width,     Font,  Fill,  Undo, Redo,
                         Crop, Reset, SaveImage, Pin,   Recognize, Close, Apply, Copy};
constexpr Icon symbols[] = {
    Icon::ArrowUndo,      Icon::Copy,    Icon::Pen,         Icon::RectangleLandscape, Icon::Crop,
    Icon::ArrowClockwise, Icon::Save,    Icon::Dismiss,     Icon::ArrowRedo,          Icon::Pin,
    Icon::Grid,           Icon::Color,   Icon::StrokeWidth, Icon::TextFont,           Icon::PaintBucket,
    Icon::Apply,          Icon::ScanText};
static_assert(std::size(order) == std::size(symbols) && std::size(order) == Recognize - Undo + 1);
constexpr const wchar_t* labels[] = {L"撤销",     L"复制",     L"画笔", L"矩形",     L"裁剪",    L"重置裁剪",
                                     L"保存图像", L"关闭",     L"重做", L"贴图置顶", L"形状",    L"标注颜色",
                                     L"线条粗细", L"标注字体", L"填充", L"完成",     L"文字识别"};
} // namespace
Editor::~Editor()
{
    if (window_)
        DestroyWindow(window_);
}
bool Editor::Open(std::shared_ptr<annotation::Document> document, Actions actions, RECT anchor)
{
    if (window_)
    {
        SetForegroundWindow(window_);
        return false;
    }
    actions_ = std::move(actions);
    if (!document || !(preview_ = document->Render()))
        return false;
    style_ = {};
    style_.font.lfHeight = -24;
    wcscpy_s(style_.font.lfFaceName, L"Segoe UI");
    selected_ = -1;
    drawing_ = false;
    auto module = GetModuleHandle(nullptr);
    WNDCLASS wc{};
    wc.hInstance = module;
    wc.lpfnWndProc = Proc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    for (auto name : {kEditor, kCanvas})
    {
        wc.lpszClassName = name;
        if (!RegisterClass(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
    }
    auto title = actions_.text(L"截图编辑器");
    anchor_ = anchor;
    bool inPlace = !IsRectEmpty(&anchor_);
    if (!CreateWindowEx(inPlace ? WS_EX_TOOLWINDOW | WS_EX_TOPMOST : WS_EX_APPWINDOW, kEditor, title.c_str(),
                        (inPlace ? WS_POPUP : WS_OVERLAPPEDWINDOW) | WS_CLIPCHILDREN,
                        inPlace ? anchor.left : CW_USEDEFAULT, inPlace ? anchor.top : CW_USEDEFAULT,
                        inPlace ? anchor.right - anchor.left : 960,
                        inPlace ? anchor.bottom - anchor.top : 720, nullptr, nullptr, module, this))
        return false;
    doc_ = std::move(document);
    canvas_ = CreateWindow(kCanvas, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0, window_,
                           reinterpret_cast<HMENU>(500), module, this);
    if (!canvas_ || !(inPlace ? CreateBar() : CreateButtons(window_)))
    {
        DestroyWindow(window_);
        return false;
    }
    Layout();
    Refresh();
    ShowWindow(window_, SW_SHOW);
    if (bar_)
        ShowWindow(bar_, SW_SHOWNOACTIVATE);
    SetForegroundWindow(window_);
    SetFocus(canvas_);
    return true;
}
bool Editor::CreateButtons(HWND parent)
{
    for (int id : order)
    {
        auto button = CreateWindow(
            L"BUTTON",
            actions_.text(id == Pin && actions_.onPinEditClosed ? L"更新贴图" : labels[id - Undo]).c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_MULTILINE |
                (id == Fill                                              ? BS_AUTOCHECKBOX | BS_PUSHLIKE
                 : (id == Crop || id == Pen || id == Box || id == Tools) ? BS_CHECKBOX | BS_PUSHLIKE
                                                                         : BS_PUSHBUTTON),
            0, 0, 0, 0, parent, reinterpret_cast<HMENU>(UINT_PTR(id)), GetModuleHandle(nullptr), nullptr);
        if (!button)
            return false;
        controls::ToolButton(button, symbols[id - Undo]);
        SendMessage(button, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), FALSE);
    }
    controls::ThemeWindow(parent);
    controls::Toolbar(parent, parent != window_,
                      {{Undo, L"Ctrl+Z"}, {Redo, L"Ctrl+Y"}, {Copy, L"Ctrl+C"}, {SaveImage, L"Ctrl+S"}});
    return true;
}
ToolbarLayout ArrangeToolbar(SIZE available, UINT dpi, bool floating)
{
    ToolbarLayout layout;
    constexpr int count = int(std::size(order));
    static_assert(count == layout.buttons.size());
    int margin = MulDiv(4, dpi, 96);
    int grip = floating ? MulDiv(20, dpi, 96) : 0;
    int width = available.cx - grip - 2 * margin;
    int height = (floating ? available.cy : available.cy / 2 - MulDiv(6, dpi, 96)) - 2 * margin;
    int preferred = MulDiv(40, dpi, 96);
    // Keep full-size targets whenever possible. At high DPI a narrow, short
    // editor can run out of canvas space even after wrapping the buttons.
    int slot = 0, columns = 1;
    for (int rows = 1; rows <= count && slot < preferred; ++rows)
    {
        int across = (count + rows - 1) / rows;
        int candidate = std::min({preferred, width / across, height / rows});
        if (candidate > slot)
        {
            slot = candidate;
            columns = across;
        }
    }
    if (!slot)
        return layout;
    for (int i = 0; i < count; i++)
    {
        int x = grip + margin + (i % columns) * slot, y = margin + (i / columns) * slot;
        layout.buttons[i] = {x, y, x + slot, y + slot};
    }
    layout.size = {grip + columns * slot + 2 * margin, ((count + columns - 1) / columns) * slot + 2 * margin};
    return layout;
}
SIZE Editor::LayoutButtons(SIZE available)
{
    auto parent = Buttons();
    auto layout = ArrangeToolbar(available, GetDpiForWindow(parent), bar_ != nullptr);
    for (size_t i = 0; i < layout.buttons.size(); ++i)
    {
        auto r = layout.buttons[i];
        MoveWindow(GetDlgItem(parent, order[i]), r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    }
    return layout.size;
}
void Editor::Layout()
{
    if (!canvas_)
        return;
    RECT client{};
    GetClientRect(window_, &client);
    if (!IsRectEmpty(&anchor_))
    {
        MoveWindow(canvas_, 0, 0, client.right, client.bottom, TRUE);
        return;
    }
    auto size = LayoutButtons({client.right, client.bottom});
    int margin = MulDiv(6, GetDpiForWindow(window_), 96);
    MoveWindow(canvas_, margin, size.cy, std::max(1L, client.right - margin * 2),
               std::max(1L, client.bottom - size.cy - margin), TRUE);
}
RECT Editor::Viewport() const
{
    RECT client{};
    GetClientRect(canvas_, &client);
    auto crop = workspace_;
    int w = crop.right - crop.left, h = crop.bottom - crop.top;
    double scale = std::min(double(client.right) / w, double(client.bottom) / h);
    int iw = std::max(1, int(w * scale)), ih = std::max(1, int(h * scale));
    int x = (client.right - iw) / 2, y = (client.bottom - ih) / 2;
    return {x, y, x + iw, y + ih};
}
void Editor::Refresh()
{
    selected_ = -1;
    drawing_ = false;
    preview_ = doc_->Render();
    auto r = doc_->Current().crop;
    if (style_.tool == Tool::Crop && (r.right - r.left < 2 || r.bottom - r.top < 2))
        style_.tool = Tool::Select;
    crop_.Reset(r);
    CheckDlgButton(Buttons(), Crop, style_.tool == Tool::Crop ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(Buttons(), Undo), doc_->CanUndo());
    EnableWindow(GetDlgItem(Buttons(), Redo), doc_->CanRedo());
    EnableWindow(GetDlgItem(Buttons(), Apply), bar_ || style_.tool == Tool::Crop);
    // Native check state is available to assistive technology as well as the custom painter.
    CheckDlgButton(Buttons(), Pen, style_.tool == Tool::Pen ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(Buttons(), Box, style_.tool == Tool::Rectangle ? BST_CHECKED : BST_UNCHECKED);
    const bool other =
        style_.tool != Tool::Pen && style_.tool != Tool::Rectangle && style_.tool != Tool::Crop;
    CheckDlgButton(Buttons(), Tools, other ? BST_CHECKED : BST_UNCHECKED);
    workspace_ = r;
    if (style_.tool == Tool::Select)
    {
        // Leave a neutral workspace for marks outside the crop, without redisplaying discarded pixels.
        for (const auto& mark : doc_->Current().marks)
        {
            auto bounds = mark->Bounds();
            InflateRect(&bounds, 5, 5);
            UnionRect(&workspace_, &workspace_, &bounds);
        }
        auto full = doc_->Full();
        IntersectRect(&workspace_, &workspace_, &full);
    }
    auto title = actions_.text(L"截图编辑器") + L" · " + std::to_wstring(r.right - r.left) + L" × " +
                 std::to_wstring(r.bottom - r.top) + L" · " + actions_.text(ToolLabel());
    SetWindowText(window_, title.c_str());
    InvalidateRect(canvas_, nullptr, FALSE);
}
void Editor::Paint()
{
    PAINTSTRUCT ps{};
    auto dc = BeginPaint(canvas_, &ps);
    RECT client{};
    GetClientRect(canvas_, &client);
    FillRect(dc, &client, GetSysColorBrush(COLOR_APPWORKSPACE));
    auto r = Viewport(), c = doc_->Current().crop;
    int w = r.right - r.left, h = r.bottom - r.top;
    int cw = workspace_.right - workspace_.left, ch = workspace_.bottom - workspace_.top;
    auto toClient = [&](RECT box) {
        return RECT{r.left + MulDiv(box.left - workspace_.left, w, cw),
                    r.top + MulDiv(box.top - workspace_.top, h, ch),
                    r.left + MulDiv(box.right - workspace_.left, w, cw),
                    r.top + MulDiv(box.bottom - workspace_.top, h, ch)};
    };
    auto image = toClient(c);
    imaging::View src(preview_.get());
    if (src.get())
    {
        int saved = SaveDC(dc);
        SetStretchBltMode(dc, HALFTONE);
        StretchBlt(dc, image.left, image.top, image.right - image.left, image.bottom - image.top, src.get(),
                   0, 0, c.right - c.left, c.bottom - c.top, SRCCOPY);
        IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
        SetMapMode(dc, MM_ANISOTROPIC);
        SetWindowOrgEx(dc, workspace_.left, workspace_.top, nullptr);
        SetWindowExtEx(dc, cw, ch, nullptr);
        SetViewportOrgEx(dc, r.left, r.top, nullptr);
        SetViewportExtEx(dc, w, h, nullptr);
        if (!EqualRect(&workspace_, &c))
        {
            int outside = SaveDC(dc);
            ExcludeClipRect(dc, c.left, c.top, c.right, c.bottom);
            for (const auto& mark : doc_->Current().marks)
            {
                if (mark->tool == Tool::Mosaic)
                {
                    auto box = mark->Bounds();
                    FrameRect(dc, &box, GetSysColorBrush(COLOR_HIGHLIGHT));
                }
                else
                    mark->Draw(dc);
            }
            RestoreDC(dc, outside);
        }
        if (drawing_ && style_.tool != Tool::Crop && gesture_.tool != Tool::Mosaic)
            gesture_.Draw(dc);
        if (selected_ >= 0 || (drawing_ && style_.tool != Tool::Crop && gesture_.tool == Tool::Mosaic))
        {
            auto bounds = gesture_.Bounds();
            FrameRect(dc, &bounds, GetSysColorBrush(COLOR_HIGHLIGHT));
        }
        RestoreDC(dc, saved);
        if (style_.tool == Tool::Crop)
            crop_.Paint(dc, image, toClient(crop_.Bounds()), GetDpiForWindow(canvas_));
    }
    EndPaint(canvas_, &ps);
}
void Editor::LayoutText(bool resize)
{
    if (!input_)
        return;
    auto view = Viewport();
    auto crop = workspace_;
    auto start = gesture_.points.front();
    int width = view.right - view.left, height = view.bottom - view.top;
    int x = view.left + MulDiv(start.x - crop.left, width, crop.right - crop.left);
    int y = view.top + MulDiv(start.y - crop.top, height, crop.bottom - crop.top);
    auto dpi = GetDpiForWindow(canvas_);
    auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
    x = std::clamp<int>(x, view.left, std::max(view.left, view.right - px(120)));
    int available = view.right - x;
    if (resize)
    {
        auto font = gesture_.font;
        font.lfHeight = MulDiv(font.lfHeight, height, crop.bottom - crop.top);
        if (auto next = CreateFontIndirect(&font))
        {
            SendMessage(input_, WM_SETFONT, reinterpret_cast<WPARAM>(next), FALSE);
            draftFont_.reset(next);
        }
        // Width determines the edit control's soft line breaks.
        MoveWindow(input_, x, view.top, available, height, FALSE);
    }
    auto dc = GetDC(input_);
    auto old = SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(input_, WM_GETFONT, 0, 0)));
    TEXTMETRIC metrics{};
    GetTextMetrics(dc, &metrics);
    SelectObject(dc, old);
    ReleaseDC(input_, dc);
    int lines = int(SendMessage(input_, EM_GETLINECOUNT, 0, 0));
    int box = std::min(height, std::max(px(32), lines * int(metrics.tmHeight) + px(10)));
    y = std::clamp<int>(y, view.top, view.bottom - box);
    MoveWindow(input_, x, y, available, box, TRUE);
}
void Editor::FinishText(bool apply)
{
    if (!input_)
        return;
    if (apply)
    {
        // Persist visual line breaks so history, selection and export use the same rows.
        SendMessage(input_, EM_FMTLINES, TRUE, 0);
        std::wstring value(GetWindowTextLength(input_) + 1, L'\0');
        value.resize(GetWindowText(input_, value.data(), int(value.size())));
        for (auto pos = value.find(L"\r\r\n"); pos != value.npos; pos = value.find(L"\r\r\n", pos + 2))
            value.erase(pos, 1);
        gesture_.text = std::move(value);
    }
    DestroyWindow(input_);
    input_ = nullptr;
    draftFont_.reset();
    SetFocus(canvas_);
    if (apply && gesture_.text.find_first_not_of(L" \r\n\t") != gesture_.text.npos)
    {
        auto scene = doc_->Current();
        auto bounds = gesture_.Bounds();
        auto crop = scene.crop;
        int dx = std::max(crop.left - bounds.left, std::min(0L, crop.right - bounds.right));
        int dy = std::max(crop.top - bounds.top, std::min(0L, crop.bottom - bounds.bottom));
        for (auto& p : gesture_.points)
        {
            p.x += dx;
            p.y += dy;
        }
        scene.marks.push_back(std::make_shared<Mark>(gesture_));
        doc_->Commit(std::move(scene));
        Refresh();
    }
}
void Editor::Pointer(UINT msg, POINT pos)
{
    if (msg != WM_LBUTTONDOWN && !drawing_ && !(msg == WM_MOUSEMOVE && style_.tool == Tool::Crop))
        return;
    if (msg == WM_LBUTTONDOWN)
        FinishText(true);
    auto r = Viewport(), c = workspace_;
    POINT p{c.left + MulDiv(std::clamp(pos.x, r.left, r.right) - r.left, c.right - c.left, r.right - r.left),
            c.top + MulDiv(std::clamp(pos.y, r.top, r.bottom) - r.top, c.bottom - c.top, r.bottom - r.top)};
    if (!drawing_ && style_.tool == Tool::Crop)
    {
        if (PtInRect(&r, pos) && crop_.Recommend(p, doc_->CropWindows()))
            InvalidateRect(canvas_, nullptr, FALSE);
        if (msg == WM_MOUSEMOVE)
            return;
    }
    if (msg == WM_LBUTTONDOWN)
    {
        if (!PtInRect(&r, pos))
            return;
        SetFocus(canvas_);
        selected_ = -1;
        if (style_.tool == Tool::Crop)
        {
            int hit = MulDiv(6, GetDpiForWindow(canvas_), 96);
            crop_.Begin(p, MulDiv(hit, c.right - c.left, r.right - r.left),
                        MulDiv(hit, c.bottom - c.top, r.bottom - r.top));
            drawing_ = true;
            SetCapture(canvas_);
            return;
        }
        gesture_ = style_;
        gesture_.points = {p, p};
        start_ = p;
        auto& marks = doc_->Current().marks;
        if (style_.tool == Tool::Select)
        {
            for (int i = int(marks.size()) - 1; i >= 0; --i)
            {
                auto bounds = marks[i]->Bounds();
                InflateRect(&bounds, 5, 5);
                if (PtInRect(&bounds, p))
                {
                    selected_ = i;
                    gesture_ = *marks[i];
                    break;
                }
            }
            InvalidateRect(canvas_, nullptr, FALSE);
            if (selected_ < 0)
                return;
        }
        else if (style_.tool == Tool::Text)
        {
            Dismiss();
            input_ = CreateWindowEx(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL, 0,
                                    0, 1, 1, canvas_, nullptr, GetModuleHandle(nullptr), nullptr);
            if (input_)
            {
                SendMessage(input_, EM_SETLIMITTEXT, 4095, 0);
                LayoutText(true);
                SetFocus(input_);
            }
            return;
        }
        else if (style_.tool == Tool::Number)
        {
            gesture_.text = std::to_wstring(1 + std::count_if(marks.begin(), marks.end(), [](auto& m) {
                                                return m->tool == Tool::Number;
                                            }));
        }
        SetCapture(canvas_);
        drawing_ = true;
    }
    else if (style_.tool == Tool::Crop)
    {
        crop_.Drag(p);
        if (msg == WM_LBUTTONUP)
        {
            drawing_ = false;
            crop_.End();
            ReleaseCapture();
        }
    }
    else
    {
        if (selected_ >= 0)
        {
            gesture_ = *doc_->Current().marks[selected_];
            for (auto& point : gesture_.points)
            {
                point.x += p.x - start_.x;
                point.y += p.y - start_.y;
            }
        }
        else if (gesture_.tool == Tool::Pen)
            gesture_.points.push_back(p);
        else
            gesture_.points.back() = p;
        if (msg == WM_LBUTTONUP)
        {
            drawing_ = false;
            ReleaseCapture();
            if (selected_ < 0 || p.x != start_.x || p.y != start_.y)
            {
                auto scene = doc_->Current();
                auto mark = std::make_shared<Mark>(gesture_);
                int index = selected_;
                if (index >= 0)
                    scene.marks[index] = mark;
                else
                    scene.marks.push_back(mark);
                doc_->Commit(std::move(scene));
                Refresh();
                selected_ = index;
            }
        }
    }
    InvalidateRect(canvas_, nullptr, FALSE);
}
void Editor::Command(int id)
{
    if (drawing_)
        return;
    if (id != Tools && id != Width)
        Dismiss();
    FinishText(id != Close);
    if (id == Crop && style_.tool == Tool::Crop)
        id = Apply;
    auto scene = doc_->Current();
    switch (id)
    {
    case Close:
        DestroyWindow(window_);
        return;
    case Copy:
    case SaveImage:
    case Pin:
    case Recognize: {
        if (style_.tool == Tool::Crop)
            Command(Apply);
        auto result = doc_->Render();
        bool ok = bool(result);
        if (ok && id == Copy)
            ok = imaging::Copy(window_, result);
        else if (ok && id == SaveImage)
            ok = SaveAs(window_, result.get());
        else if (ok && id == Recognize)
            actions_.recognize(imaging::Image(std::move(result)));
        else if (ok && id == Pin)
        {
            actions_.pin(imaging::Image(std::move(result)));
            if (actions_.onPinEditClosed || bar_)
                DestroyWindow(window_);
        }
        if (ok && bar_ && id == Copy && !actions_.onPinEditClosed)
            DestroyWindow(window_);
        if (!ok)
            MessageBox(window_, actions_.text(id == Copy ? L"无法复制图像" : L"无法保存图像").c_str(),
                       L"VOFELO", MB_ICONWARNING);
        return;
    }
    case Undo:
    case Redo:
        doc_->Undo(id == Redo);
        break;
    case Reset:
        scene.crop = doc_->Full();
        doc_->Commit(std::move(scene));
        break;
    case Apply:
        if (bar_ && style_.tool != Tool::Crop)
        {
            Command(actions_.onPinEditClosed ? Pin : Copy);
            return;
        }
        if (style_.tool == Tool::Crop)
        {
            auto box = crop_.Bounds();
            if (!EqualRect(&scene.crop, &box))
            {
                scene.crop = box;
                doc_->Commit(std::move(scene));
            }
            style_.tool = Tool::Select;
        }
        break;
    case Pen:
        style_.tool = Tool::Pen;
        break;
    case Box:
        style_.tool = Tool::Rectangle;
        break;
    case Crop:
        style_.tool = Tool::Crop;
        break;
    case Tools:
    case Width:
        ShowProperties(id, id == Tools);
        return;
    case Color: {
        static COLORREF custom[16]{};
        CHOOSECOLOR picker{sizeof(picker)};
        picker.hwndOwner = window_;
        picker.rgbResult = style_.color;
        picker.lpCustColors = custom;
        picker.Flags = CC_RGBINIT | CC_FULLOPEN;
        if (ChooseColor(&picker))
            style_.color = picker.rgbResult;
        break;
    }
    case Font: {
        LOGFONT font = style_.font;
        CHOOSEFONT picker{sizeof(picker)};
        picker.hwndOwner = window_;
        picker.lpLogFont = &font;
        picker.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
        if (ChooseFont(&picker))
            style_.font = font;
        break;
    }
    case Fill:
        style_.fill = IsDlgButtonChecked(Buttons(), Fill) == BST_CHECKED;
        break;
    default:
        return;
    }
    Refresh();
}
bool Editor::Filter(MSG& msg)
{
    if (!window_ ||
        (msg.hwnd != window_ && !IsChild(window_, msg.hwnd) && !(bar_ && IsChild(bar_, msg.hwnd))) ||
        msg.message != WM_KEYDOWN)
        return false;
    auto key = msg.wParam;
    if (!drawing_ && PropertiesKey(key))
        return true;
    if (input_)
    {
        if (key != VK_ESCAPE && key != VK_RETURN)
            return false;
        if (key == VK_RETURN && GetKeyState(VK_SHIFT) < 0)
            SendMessage(input_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"\r\n"));
        else
            FinishText(key == VK_RETURN);
        return true;
    }
    if (key == VK_TAB && !drawing_)
    {
        Dismiss();
        auto parent = Buttons();
        // Follow the visual order, with the canvas as the final tab stop.
        constexpr int count = int(std::size(order));
        int current = 0;
        while (current < count && GetDlgItem(parent, order[current]) != msg.hwnd)
            ++current;
        int step = GetKeyState(VK_SHIFT) < 0 ? count : 1;
        do
        {
            current = (current + step) % (count + 1);
            auto next = current == count ? canvas_ : GetDlgItem(parent, order[current]);
            if (current == count || (IsWindowEnabled(next) && IsWindowVisible(next)))
            {
                SetFocus(next);
                break;
            }
        } while (true);
        return true;
    }
    if (key == VK_RETURN && IsChild(Buttons(), msg.hwnd) && msg.hwnd != canvas_)
    {
        if (!(msg.lParam & (1L << 30)) && IsWindowEnabled(msg.hwnd) && IsWindowVisible(msg.hwnd))
            SendMessage(msg.hwnd, BM_CLICK, 0, 0);
        return true;
    }
    if (key == VK_ESCAPE)
    {
        if (drawing_ || style_.tool == Tool::Crop || selected_ >= 0)
        {
            if (style_.tool == Tool::Crop)
                style_.tool = Tool::Select;
            drawing_ = false;
            if (GetCapture() == canvas_)
                ReleaseCapture();
            Refresh();
        }
        else
            Command(actions_.onPinEditClosed ? Pin : Close);
    }
    else if (drawing_)
        return false;
    else if (key == VK_RETURN && style_.tool == Tool::Crop)
        Command(Apply);
    else if (key == VK_DELETE && selected_ >= 0)
    {
        auto scene = doc_->Current();
        scene.marks.erase(scene.marks.begin() + selected_);
        doc_->Commit(std::move(scene));
        Refresh();
    }
    else if (actions_.browse && (key == VK_OEM_COMMA || key == VK_OEM_PERIOD))
    {
        if (auto document = actions_.browse(key == VK_OEM_COMMA ? 1 : -1); document && document != doc_)
        {
            doc_ = std::move(document);
            Refresh();
        }
    }
    else if (GetKeyState(VK_CONTROL) < 0)
    {
        if (key == 'C')
            Command(Copy);
        else if (key == 'S')
            Command(SaveImage);
        else if (key == 'Z')
            Command(Undo);
        else if (key == 'Y')
            Command(Redo);
        else
            return false;
    }
    else
        return false;
    return true;
}
LRESULT CALLBACK Editor::Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_NCCREATE)
    {
        auto self = static_cast<Editor*>(reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams);
        if (GetParent(hwnd))
            self->canvas_ = hwnd;
        else
            self->window_ = hwnd;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto self = reinterpret_cast<Editor*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    try
    {
        return self ? self->Message(hwnd, msg, w, l) : DefWindowProc(hwnd, msg, w, l);
    }
    catch (...)
    {
        MessageBox(hwnd, self->actions_.text(L"操作失败").c_str(), L"VOFELO", MB_ICONERROR);
        return 0;
    }
}
LRESULT Editor::Message(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (hwnd == canvas_)
    {
        switch (msg)
        {
        case WM_COMMAND:
            if (input_ && reinterpret_cast<HWND>(l) == input_ && HIWORD(w) == EN_CHANGE)
                LayoutText(false);
            return 0;
        case WM_SIZE:
            if (w != SIZE_MINIMIZED)
                LayoutText(true);
            return 0;
        case WM_PAINT:
            Paint();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_MOUSEMOVE:
            Pointer(msg, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            return 0;
        case WM_CAPTURECHANGED:
            if (drawing_ && style_.tool == Tool::Crop)
            {
                drawing_ = false;
                crop_.CancelDrag();
                InvalidateRect(canvas_, nullptr, FALSE);
            }
            else if (drawing_)
                Refresh();
            return 0;
        case WM_NCDESTROY:
            canvas_ = nullptr;
            input_ = nullptr;
            draftFont_.reset();
            break;
        }
    }
    else
    {
        switch (msg)
        {
        case WM_COMMAND:
            if (HIWORD(w) == BN_CLICKED)
                Command(LOWORD(w));
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE && (!properties_ || reinterpret_cast<HWND>(l) != properties_) &&
                (!bar_ || reinterpret_cast<HWND>(l) != bar_))
                Dismiss();
            break;
        case WM_ACTIVATEAPP:
        case WM_SHOWWINDOW:
            if (!w)
                Dismiss();
            break;
        case WM_MOVE:
        case WM_DESTROY:
            Dismiss();
            break;
        case WM_SIZE:
            Dismiss();
            Layout();
            return 0;
        case WM_DISPLAYCHANGE:
            if (bar_)
                DestroyWindow(hwnd);
            return 0;
        case WM_DPICHANGED: {
            if (!IsRectEmpty(&anchor_))
                return 0;
            auto r = reinterpret_cast<RECT*>(l);
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER);
            return 0;
        }
        case WM_GETMINMAXINFO:
            if (!IsRectEmpty(&anchor_))
                break;
            reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {700, 450};
            return 0;
        case WM_NCDESTROY:
            bar_ = nullptr;
            window_ = nullptr;
            doc_.reset();
            gesture_ = {};
            preview_.reset();
            if (auto closed = std::move(actions_.onPinEditClosed))
                closed();
            break;
        }
    }
    return DefWindowProc(hwnd, msg, w, l);
}
} // namespace vofelo::editor
