#include <vofelo/annotation/document.hpp>
#include <algorithm>
#include <cmath>
namespace vofelo::annotation
{
RECT Mark::Bounds() const
{
    if (points.empty())
        return {};
    RECT r{points.front().x, points.front().y, points.front().x, points.front().y};
    if ((tool == Tool::Text || tool == Tool::Number) && !text.empty())
    {
        auto dc = CreateCompatibleDC(nullptr);
        auto face = CreateFontIndirect(&font);
        auto previous = SelectObject(dc, face);
        DrawText(dc, text.c_str(), -1, &r, DT_NOPREFIX | DT_CALCRECT | DT_EXPANDTABS);
        SelectObject(dc, previous);
        DeleteObject(face);
        DeleteDC(dc);
        return r;
    }
    for (auto p : points)
    {
        r.left = std::min(r.left, p.x);
        r.right = std::max(r.right, p.x);
        r.top = std::min(r.top, p.y);
        r.bottom = std::max(r.bottom, p.y);
    }
    return r;
}
void Mark::Draw(HDC dc) const
{
    if (points.empty())
        return;
    auto a = points.front(), b = points.back();
    auto r = Bounds();
    auto state = SaveDC(dc);
    auto pen = CreatePen(PS_SOLID, width, color);
    auto brush = CreateSolidBrush(color);
    SelectObject(dc, pen);
    SelectObject(dc, fill ? HGDIOBJ(brush) : GetStockObject(HOLLOW_BRUSH));
    switch (tool)
    {
    case Tool::Cover:
        if (!brush || !FillRect(dc, &r, brush))
            PatBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, BLACKNESS);
        break;
    case Tool::Mosaic: {
        RECT clip{};
        if (GetClipBox(dc, &clip) == ERROR)
        {
            PatBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, BLACKNESS);
            break;
        }
        if (!IntersectRect(&r, &r, &clip))
            break;
        int size = std::max(8, width * 4);
        auto sample = CreateCompatibleDC(dc);
        auto pixel = CreateCompatibleBitmap(dc, 1, 1);
        auto old = SelectObject(sample, pixel);
        SetStretchBltMode(sample, HALFTONE);
        for (int y = r.top; y < r.bottom; y += size)
            for (int x = r.left; x < r.right; x += size)
            {
                int dx = std::min<int>(size, r.right - x), dy = std::min<int>(size, r.bottom - y);
                if (!old || dx * dy < 4 || !StretchBlt(sample, 0, 0, 1, 1, dc, x, y, dx, dy, SRCCOPY) ||
                    !SetStretchBltMode(dc, COLORONCOLOR) ||
                    !StretchBlt(dc, x, y, dx, dy, sample, 0, 0, 1, 1, SRCCOPY))
                    PatBlt(dc, x, y, dx, dy, BLACKNESS);
            }
        SelectObject(sample, old);
        DeleteObject(pixel);
        DeleteDC(sample);
        break;
    }
    case Tool::Rectangle:
        Rectangle(dc, r.left, r.top, r.right, r.bottom);
        break;
    case Tool::Ellipse:
        Ellipse(dc, r.left, r.top, r.right, r.bottom);
        break;
    case Tool::Text:
    case Tool::Number: {
        auto face = CreateFontIndirect(&font);
        auto old = SelectObject(dc, face);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        DrawText(dc, text.c_str(), -1, &r, DT_NOPREFIX | DT_NOCLIP | DT_EXPANDTABS);
        SelectObject(dc, old);
        DeleteObject(face);
        break;
    }
    case Tool::Line:
    case Tool::Arrow:
    case Tool::Pen: {
        if (points.size() == 1 || (points.size() == 2 && a.x == b.x && a.y == b.y))
        {
            SelectObject(dc, brush);
            Ellipse(dc, a.x, a.y, a.x + 1, a.y + 1);
        }
        else
            Polyline(dc, points.data(), static_cast<int>(points.size()));
        if (tool == Tool::Arrow)
        {
            double angle = atan2(double(a.y - b.y), double(a.x - b.x));
            for (double d : {-0.5, 0.5})
            {
                MoveToEx(dc, b.x, b.y, nullptr);
                LineTo(dc, b.x + int(cos(angle + d) * (10 + width * 2)),
                       b.y + int(sin(angle + d) * (10 + width * 2)));
            }
        }
        break;
    }
    default:
        break;
    }
    RestoreDC(dc, state);
    DeleteObject(brush);
    DeleteObject(pen);
}
void Document::Reset(imaging::Image pixels)
{
    windows_.clear();
    pixels_ = std::move(pixels);
    BITMAP info{};
    if (pixels_)
        GetObject(pixels_.get(), sizeof(info), &info);
    full_ = {0, 0, info.bmWidth, info.bmHeight};
    current_ = {full_, {}};
    undo_.clear();
    redo_.clear();
}
void Document::Commit(Scene scene)
{
    RECT crop{};
    if (!IntersectRect(&crop, &full_, &scene.crop))
        return;
    scene.crop = crop;
    undo_.push_back(current_);
    redo_.clear();
    current_ = std::move(scene);
}
void Document::Undo(bool redo)
{
    auto& from = redo ? redo_ : undo_;
    auto& to = redo ? undo_ : redo_;
    if (from.empty())
        return;
    to.push_back(std::move(current_));
    current_ = std::move(from.back());
    from.pop_back();
}
imaging::Bitmap Document::Render() const
{
    imaging::View original(pixels_.get());
    auto out = imaging::CopyRegion(original.get(), current_.crop);
    if (out && !current_.marks.empty())
    {
        imaging::View dest(out.get());
        if (!dest.get() || !SetViewportOrgEx(dest.get(), -current_.crop.left, -current_.crop.top, nullptr))
            return {nullptr, DeleteObject};
        for (const auto& mark : current_.marks)
            mark->Draw(dest.get());
    }
    return out;
}
} // namespace vofelo::annotation
