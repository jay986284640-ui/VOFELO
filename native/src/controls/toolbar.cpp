#include <vofelo/controls/toolbar.hpp>
#include <vofelo/controls/appearance.hpp>
#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <array>
#include <span>

namespace vofelo::controls
{
namespace
{
std::span<const BYTE> Shape(Icon icon)
{
    if (icon == Icon::Apply)
        icon = Icon::Checkmark;
    if (icon == Icon::CopyPlain)
        icon = Icon::Copy;
    switch (icon)
    {
    case Icon::Swap: {
        static constexpr BYTE swap[] = {25,  65,  177, 65, 148, 36,  161, 23,  213, 75,  161, 127, 148,
                                        114, 177, 85,  25, 85,  255, 215, 155, 63,  155, 92,  126, 79,
                                        113, 27,  165, 79, 217, 92,  204, 63,  175, 215, 175, 255};
        return swap;
    }
    case Icon::Bookmark: {
        static constexpr BYTE bookmark[] = {46, 20, 194, 20,  194, 222, 120, 170, 46,  222, 255,
                                            65, 39, 65,  185, 120, 146, 175, 185, 175, 39,  255};
        return bookmark;
    }
    case Icon::StrokeWidth: {
        static constexpr BYTE strokes[] = {25,  40, 215, 40,  215, 52,  25,  52,  255, 25,  98, 215, 98, 215,
                                           122, 25, 122, 255, 25,  166, 215, 166, 215, 208, 25, 208, 255};
        return strokes;
    }
#include "icons.inc"
    default:
        return {};
    }
}
class Renderer
{
  public:
    Renderer()
    {
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&token_, &input, nullptr) != Gdiplus::Ok)
            token_ = 0;
    }
    ~Renderer()
    {
        if (token_)
            Gdiplus::GdiplusShutdown(token_);
    }
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    bool Paint(HDC dc, Icon icon, const RECT& r, int side, COLORREF ink) const
    {
        auto data = Shape(icon == Icon::Down || icon == Icon::Right ? Icon::ArrowUpRight : icon);
        if (!token_ || data.empty() || side < 1)
            return false;
        Gdiplus::GraphicsPath path(Gdiplus::FillModeWinding);
        // Paths use tenths of a 24-unit view box. 255 ends a closed contour.
        std::array<Gdiplus::Point, 512> points;
        int used = 0;
        for (size_t i = 0; i < data.size();)
        {
            int x = data[i++];
            if (x == 255)
            {
                if (used >= 3 && path.AddPolygon(points.data(), used) != Gdiplus::Ok)
                    return false;
                used = 0;
                continue;
            }
            if (i >= data.size() || used == int(points.size()))
                return false;
            points[used++] = {x, int(data[i++])};
        }
        Gdiplus::Graphics graphics(dc);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        graphics.TranslateTransform((r.left + r.right - side) / 2.f, (r.top + r.bottom - side) / 2.f);
        graphics.ScaleTransform(side / 240.f, side / 240.f);
        if (icon == Icon::Right || icon == Icon::Down)
        {
            graphics.TranslateTransform(120.f, 120.f);
            graphics.RotateTransform(icon == Icon::Right ? 45.f : 135.f);
            graphics.TranslateTransform(-120.f, -120.f);
        }
        Gdiplus::SolidBrush brush(Gdiplus::Color(GetRValue(ink), GetGValue(ink), GetBValue(ink)));
        return graphics.FillPath(&brush, &path) == Gdiplus::Ok;
    }

  private:
    ULONG_PTR token_ = 0;
};
constexpr DWORD_PTR kSelected = 0x100, kHeader = 0x200;
LRESULT CALLBACK Button(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, Button, id);
    return DefSubclassProc(h, msg, w, l);
}
COLORREF Base(const Appearance& palette)
{
    return palette.highContrast ? GetSysColor(COLOR_WINDOW)
           : palette.dark       ? RGB(39, 39, 42)
                                : RGB(255, 255, 255);
}
bool Draw(const NMCUSTOMDRAW& draw)
{
    auto h = draw.hdr.hwndFrom;
    DWORD_PTR data{};
    if (draw.dwDrawStage != CDDS_PREPAINT || !GetWindowSubclass(h, Button, 1, &data))
        return false;
    auto icon = Icon(data & 0xff);
    auto palette = CurrentAppearance();
    auto r = draw.rc;
    auto side = std::min(r.right - r.left, r.bottom - r.top);
    // The capture overlay can span displays, so use the actual button height.
    int inset = std::max(1L, side / 18);
    bool disabled = !IsWindowEnabled(h);
    bool down = (draw.uItemState & CDIS_SELECTED) != 0;
    bool hot = !disabled && (down || (draw.uItemState & CDIS_HOT));
    bool selected = (data & kSelected) || SendMessage(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
    bool primary = icon == Icon::Checkmark || icon == Icon::Copy;
    bool recording = icon == Icon::Record || icon == Icon::Stop;
    auto dc = draw.hdc;
    auto saved = SaveDC(dc);
    auto edge = palette.dark ? RGB(72, 73, 78) : RGB(217, 220, 227);
    auto face = palette.field;
    auto ink = palette.ink;
    auto base = data & kHeader ? palette.background : Base(palette);
    if ((data & kHeader) && !hot && !selected)
        edge = face = base;
    auto accent = palette.dark ? RGB(67, 200, 223) : RGB(0, 117, 136);
    if (hot)
        face = palette.dark ? RGB(61, 62, 69) : RGB(233, 237, 242);
    if (selected || down)
    {
        ink = edge = accent;
        face = palette.dark ? RGB(25, 62, 70) : RGB(221, 244, 247);
    }
    if (primary && !disabled)
    {
        edge = face = hot ? (palette.dark ? RGB(98, 217, 236) : RGB(0, 104, 120)) : accent;
        ink = palette.dark ? RGB(16, 34, 38) : RGB(255, 255, 255);
    }
    if (icon == Icon::Apply)
        ink = edge = accent;
    if (recording)
        ink = palette.dark ? RGB(255, 118, 118) : RGB(197, 39, 49);
    if (disabled)
    {
        ink = palette.dark ? RGB(139, 139, 147) : RGB(140, 143, 152);
        if (icon == Icon::Apply)
            edge = ink;
    }
    if (palette.highContrast)
    {
        bool highlight = !disabled && (selected || hot);
        face = GetSysColor(highlight ? COLOR_HIGHLIGHT : COLOR_BTNFACE);
        ink = GetSysColor(disabled ? COLOR_GRAYTEXT : highlight ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT);
        edge = GetSysColor(COLOR_WINDOWTEXT);
    }
    SelectObject(dc, GetStockObject(DC_PEN));
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, base);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    InflateRect(&r, -inset, -inset);
    SetDCBrushColor(dc, face);
    SetDCPenColor(dc, edge);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, side / 3, side / 3);
    if (draw.uItemState & CDIS_FOCUS)
    {
        RECT focus = r;
        InflateRect(&focus, -inset, -inset);
        DrawFocusRect(dc, &focus);
    }
    if (down)
        OffsetRect(&r, 0, std::max(1, inset / 2));
    static thread_local Renderer renderer;
    bool painted = renderer.Paint(dc, icon, r, MulDiv(side, 20, 40), ink);
    if (!painted)
    {
        wchar_t title[128]{};
        GetWindowText(h, title, 128);
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessage(h, WM_GETFONT, 0, 0)));
        SetTextColor(dc, ink);
        SetBkMode(dc, TRANSPARENT);
        DrawText(dc, title, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    RestoreDC(dc, saved);
    return true;
}
LRESULT CALLBACK Bar(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, Bar, id);
    if (msg == WM_NOTIFY && l && reinterpret_cast<NMHDR*>(l)->code == NM_CUSTOMDRAW &&
        Draw(*reinterpret_cast<NMCUSTOMDRAW*>(l)))
        return CDRF_SKIPDEFAULT;
    return DefSubclassProc(h, msg, w, l);
}
} // namespace
void DrawGrip(HDC dc, RECT r, int width)
{
    auto palette = CurrentAppearance();
    auto saved = SaveDC(dc);
    auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, Base(palette));
    FillRect(dc, &r, brush);
    r.right = r.left + width;
    SetDCBrushColor(dc, palette.ink);
    int dot = std::max(2L, std::min((r.bottom - r.top) / 14, (r.right - r.left) / 8));
    for (int dx : {-2, 1})
        for (int dy : {-3, 0, 3})
        {
            int x = (r.left + r.right) / 2 + dx * dot, y = (r.top + r.bottom - dot) / 2 + dy * dot;
            RECT mark{x, y, x + dot, y + dot};
            FillRect(dc, &mark, brush);
        }
    RestoreDC(dc, saved);
}
bool ToolbarKey(HWND owner, const MSG& message, HWND companion)
{
    if (!owner || !message.hwnd || message.message != WM_KEYDOWN)
        return false;
    bool surface = message.hwnd == owner || message.hwnd == companion;
    if (!surface && !IsChild(owner, message.hwnd))
        return false;
    if (message.wParam == VK_TAB)
    {
        auto next = GetNextDlgTabItem(owner, surface ? nullptr : message.hwnd, GetKeyState(VK_SHIFT) < 0);
        if (next)
            SetFocus(next);
        return true;
    }
    if (surface || message.wParam != VK_RETURN || GetParent(message.hwnd) != owner)
        return false;
    wchar_t cls[16]{};
    GetClassName(message.hwnd, cls, ARRAYSIZE(cls));
    if (_wcsicmp(cls, L"Button"))
        return false;
    if (!(message.lParam & (1L << 30)) && IsWindowEnabled(message.hwnd) && IsWindowVisible(message.hwnd))
        SendMessage(message.hwnd, BM_CLICK, 0, 0);
    return true;
}
void HeaderButton(HWND button, Icon icon)
{
    SetWindowSubclass(button, Button, 1, DWORD_PTR(icon) | kHeader);
    InvalidateRect(button, nullptr, FALSE);
}
void ToolButton(HWND button, Icon icon, bool selected)
{
    if (!button)
        return;
    SetWindowSubclass(button, Button, 1, DWORD_PTR(icon) | (selected ? kSelected : 0));
    InvalidateRect(button, nullptr, FALSE);
}
void Toolbar(HWND h, bool excludeHints, std::initializer_list<KeyHint> shortcuts)
{
    SetWindowSubclass(h, Bar, 1, 0);
    ButtonHints(h, excludeHints, shortcuts);
}
} // namespace vofelo::controls
