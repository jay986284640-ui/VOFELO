#include <vofelo/capture/selection.hpp>
#include "guide.hpp"
#include <string_view>

namespace vofelo::capture
{
namespace
{
struct Row
{
    std::wstring_view keys;
    const wchar_t* label;
    bool enabled;
};
} // namespace
// Draw only on the overlay DC. Neither the guidance nor the selection chrome enters Selected().
void Overlay::Guide(HDC dc, POINT client)
{
    bool selected = !IsRectEmpty(&region_);
    if (dragging_ && !selected)
        return;
    if (selected)
        client = {region_.left, region_.top};
    UINT dpi = 96;
    auto screen = Monitor(client, &dpi);
    auto layout =
        DrawGuide(dc, screen, dpi, client, region_, hint_, text, bool(browse), bool(scroll && record));
    guideAvoid_ = layout.avoid;
    guideAbove_ = layout.above;
}
GuidePlacement DrawGuide(HDC dc, RECT screen, UINT dpi, POINT pointer, const RECT& region,
                         const std::wstring& hint, const imaging::Text& text, bool history, bool modes)
{
    GuidePlacement layout;
    auto px = [dpi](int dip) { return MulDiv(dip, dpi, 96); };
    int available = screen.right - screen.left, height = screen.bottom - screen.top;
    int gap = px(8), pad = px(12), line = px(30);
    if (available < pad * 4 || height < 2 * line + 3 * gap)
        return {};
    auto saved = SaveDC(dc);
    if (!saved)
        return {};
    auto font =
        CreateFont(-px(14), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                   CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    if (font)
        SelectObject(dc, font);
    HIGHCONTRAST contrast{sizeof(contrast)};
    bool high = SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
                (contrast.dwFlags & HCF_HIGHCONTRASTON);
    auto foreground = high ? GetSysColor(COLOR_WINDOWTEXT) : RGB(244, 244, 245);
    SetTextColor(dc, foreground);
    SetBkMode(dc, TRANSPARENT);
    IntersectClipRect(dc, screen.left, screen.top, screen.right, screen.bottom);
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, high ? GetSysColor(COLOR_WINDOW) : RGB(28, 28, 30));
    SetDCPenColor(dc, high ? foreground : RGB(70, 70, 75));
    auto measure = [&](const std::wstring& str) {
        SIZE size{};
        GetTextExtentPoint32(dc, str.c_str(), static_cast<int>(str.size()), &size);
        return int(size.cx);
    };
    auto label = [&](const wchar_t* key) { return text ? text(key) : std::wstring(key); };
    if (!IsRectEmpty(&region))
    {
        auto size = std::to_wstring(region.right - region.left) + L" × " +
                    std::to_wstring(region.bottom - region.top);
        int width = std::min(available, measure(size) + 2 * pad);
        int x = std::min<int>(region.left, screen.right - width);
        int y = region.top - line - gap;
        if (y < screen.top)
            y = std::min<int>(region.top + gap, screen.bottom - line);
        RECT rect{x, y, x + width, y + line};
        layout.panel = rect;
        RoundRect(dc, x, y, rect.right, rect.bottom, gap, gap);
        DrawText(dc, size.c_str(), -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    else
    {
        const Row rows[] = {{L"WASD", L"移动鼠标", true},         {L"↑↓←→", L"移动选区", true},
                            {L",.", L"上张 / 下张历史", history}, {L"LG", L"截长图 / 录制", modes},
                            {L"`", L"显示 / 隐藏鼠标指针", true}, {L"F", L"全屏截图", true}};
        int key = px(26), column = key * 4 + gap;
        int width = std::max(px(300), measure(hint) + pad * 2), count = 0;
        for (const auto& row : rows)
            if (row.enabled)
            {
                width = std::max(width, column + measure(label(row.label)) + pad * 2);
                ++count;
            }
        width = std::min({width, available - gap * 2, px(530)});
        RECT description{0, 0, width - 2 * pad, 0};
        DrawText(dc, hint.c_str(), -1, &description, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        int header = description.bottom + pad * 2;
        // Reserve room for the panel at either edge. Large fonts on short screens can
        // leave no safe position for all rows, so keep just the wrapped instruction.
        int limit = (height - 3 * gap) / 2;
        bool compact = header > limit;
        if (compact)
            header = line;
        bool expanded = !compact && header + count * line + gap <= limit && width > column + 3 * pad;
        int total = header + (expanded ? count * line + gap : 0);
        int x = screen.left + gap, y = screen.bottom - gap - total;
        layout.avoid = {screen.left, y - gap, x + width + gap, screen.bottom};
        layout.above = PtInRect(&layout.avoid, pointer) != FALSE;
        if (layout.above)
            y = screen.top + gap;
        layout.panel = {x, y, x + width, y + total};
        RoundRect(dc, x, y, x + width, y + total, pad, pad);
        int inset = compact ? 0 : pad;
        RECT rect{x + pad, y + inset, x + width - pad, y + header - inset};
        DrawText(dc, hint.c_str(), -1, &rect,
                 DT_NOPREFIX | (compact ? DT_SINGLELINE | DT_END_ELLIPSIS | DT_VCENTER : DT_WORDBREAK));
        y += header;
        if (expanded)
        {
            SetDCPenColor(dc, high ? foreground : RGB(177, 177, 186));
            SetDCBrushColor(dc, high ? GetSysColor(COLOR_WINDOW) : RGB(50, 50, 54));
            auto outlined = [&](const wchar_t* str, int length, RECT area, UINT flags) {
                if (!high)
                {
                    SetTextColor(dc, RGB(8, 8, 10));
                    for (POINT d : {POINT{-1, 0}, POINT{1, 0}, POINT{0, -1}, POINT{0, 1}})
                    {
                        RECT edge = area;
                        OffsetRect(&edge, d.x, d.y);
                        DrawText(dc, str, length, &edge, flags);
                    }
                    SetTextColor(dc, foreground);
                }
                DrawText(dc, str, length, &area, flags);
            };
            for (const auto& row : rows)
            {
                if (!row.enabled)
                    continue;
                ++layout.rows;
                int left = x + pad + (4 - int(row.keys.size())) * key;
                for (auto letter : row.keys)
                {
                    RECT cap{left, y + px(2), left + key - px(4), y + line - px(4)};
                    RoundRect(dc, cap.left, cap.top, cap.right, cap.bottom, gap, gap);
                    outlined(&letter, 1, cap, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
                    left += key;
                }
                RECT caption{x + pad + column, y, x + width - pad, y + line};
                outlined(label(row.label).c_str(), -1, caption,
                         DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                y += line;
            }
        }
    }
    RestoreDC(dc, saved);
    if (font)
        DeleteObject(font);
    return layout;
}
} // namespace vofelo::capture
