#include <vofelo/recording/ink.hpp>
#include <algorithm>

namespace vofelo::recording
{
using annotation::Tool;
namespace
{
bool Visible(const annotation::Mark& mark)
{
    if (mark.points.empty())
        return false;
    if (mark.tool == Tool::Pen)
        return true;
    auto start = mark.points.front(), end = mark.points.back();
    if (mark.tool == Tool::Rectangle || mark.tool == Tool::Ellipse)
        return start.x != end.x && start.y != end.y;
    return start.x != end.x || start.y != end.y;
}
} // namespace

void Ink::Begin(POINT point, Tool tool, COLORREF color, int width)
{
    gesture_ = {};
    gesture_.tool = tool;
    gesture_.color = color;
    gesture_.width = width;
    gesture_.points.push_back(point);
}
void Ink::Move(POINT point)
{
    if (!Active())
        return;
    auto& points = gesture_.points;
    if (points.back().x == point.x && points.back().y == point.y)
        return;
    if (gesture_.tool == Tool::Pen || points.size() == 1)
        points.push_back(point);
    else
        points.back() = point;
}
void Ink::Finish(POINT point)
{
    if (!Active())
        return;
    Move(point);
    auto mark = std::move(gesture_);
    gesture_ = {};
    if (Visible(mark))
        Commit(std::make_shared<const annotation::Mark>(std::move(mark)));
}
void Ink::Cancel()
{
    gesture_ = {};
}
void Ink::Commit(std::shared_ptr<const annotation::Mark> mark)
{
    history_.resize(applied_);
    history_.push_back(std::move(mark));
    ++applied_;
}
bool Ink::AddLabel(Tool tool, POINT point, SIZE canvas, COLORREF color, int height, std::wstring text)
{
    if (Active() || canvas.cx < 1 || canvas.cy < 1 || height <= 0)
        return false;
    if (tool == Tool::Number)
    {
        size_t number = 1;
        for (size_t i = applied_; i && history_[i - 1]; --i)
            if (history_[i - 1]->tool == Tool::Number)
                ++number;
        text = std::to_wstring(number);
    }
    else if (tool != Tool::Text || text.find_first_not_of(L" \t\r\n\u3000") == std::wstring::npos)
        return false;
    for (auto& c : text)
        if (c == L'\r' || c == L'\n' || c == L'\t')
            c = L' ';
    annotation::Mark mark;
    mark.tool = tool;
    mark.color = color;
    mark.text = std::move(text);
    mark.font.lfHeight = -height;
    mark.font.lfWeight = tool == Tool::Number ? FW_BOLD : FW_NORMAL;
    mark.font.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(mark.font.lfFaceName, L"Segoe UI");
    mark.points.push_back({0, 0});
    auto bounds = mark.Bounds();
    if (IsRectEmpty(&bounds))
        return false;
    mark.points.front() = {std::clamp(point.x, 0L, std::max(0L, canvas.cx - bounds.right)),
                           std::clamp(point.y, 0L, std::max(0L, canvas.cy - bounds.bottom))};
    Commit(std::make_shared<const annotation::Mark>(std::move(mark)));
    return true;
}
void Ink::Clear()
{
    if (CanClear())
        Commit(nullptr);
}
void Ink::Undo(bool redo)
{
    if (redo && CanRedo())
        ++applied_;
    else if (!redo && CanUndo())
        --applied_;
}
std::shared_ptr<const Ink::Strokes> Ink::Snapshot() const
{
    auto first = applied_;
    while (first && history_[first - 1])
        --first;
    auto scene = std::make_shared<Strokes>(history_.begin() + first, history_.begin() + applied_);
    if (Visible(gesture_))
        scene->push_back(std::make_shared<const annotation::Mark>(gesture_));
    return scene;
}
} // namespace vofelo::recording
