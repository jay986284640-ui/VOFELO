#include <vofelo/recording/ink.hpp>
#include <cstdio>
#include <stdexcept>

namespace
{
using vofelo::annotation::Tool;
using vofelo::recording::Ink;
void Require(bool condition, const char* reason)
{
    if (!condition)
        throw std::runtime_error(reason);
}
void Labels()
{
    Ink ink;
    constexpr SIZE size{200, 100};
    constexpr auto blue = RGB(32, 108, 244);
    auto number = [&] { return ink.AddLabel(Tool::Number, {10, 5}, size, blue, 24); };
    Require(number(), "first number");
    Require(ink.AddLabel(Tool::Text, {199, 99}, size, blue, 16, L"中文 & A"), "text");
    auto labels = ink.Snapshot();
    auto note = labels->at(1);
    auto bounds = note->Bounds();
    Require(labels->at(0)->text == L"1" && note->text == L"中文 & A" && note->font.lfHeight == -16 &&
                note->color == blue && bounds.right <= size.cx && bounds.bottom <= size.cy,
            "label placement");
    Require(number() && ink.Snapshot()->back()->text == L"2", "text does not affect numbering");
    ink.Undo(false);
    Require(!ink.AddLabel(Tool::Text, {5, 6}, size, blue, 24, L"  \t\u3000") && ink.CanRedo(),
            "empty text preserves redo");
    Require(number() && !ink.CanRedo() && ink.Snapshot()->back()->text == L"2", "reuse undone number");
    ink.Clear();
    Require(number() && ink.Snapshot()->back()->text == L"1", "restart after clear");
    ink.Undo(false);
    ink.Undo(false);
    Require(number() && ink.Snapshot()->back()->text == L"3", "restore numbering after undo clear");
    for (int n = 4; n <= 10; ++n)
        Require(number() && ink.Snapshot()->back()->text == std::to_wstring(n), "multi digit labels");
    Require(labels->size() == 2 && labels->at(0)->text == L"1", "old labels unchanged");
}
void Run()
{
    Labels();
    Ink ink;
    Require(!ink.CanUndo() && !ink.CanRedo() && !ink.CanClear(), "initial state");
    ink.Begin({10, 12}, Tool::Pen, RGB(236, 55, 34), 4);
    ink.Move({30, 40});
    auto preview = ink.Snapshot();
    ink.Move({30, 40});
    ink.Finish({50, 18});
    auto pen = ink.Snapshot();
    Require(preview->at(0)->points.size() == 2 && pen->at(0)->points.size() == 3, "immutable pen preview");
    for (auto tool : {Tool::Line, Tool::Arrow, Tool::Rectangle, Tool::Ellipse})
    {
        ink.Begin({100, 90}, tool, RGB(32, 108, 244), 8);
        Require(ink.Snapshot()->size() == 1 && !ink.CanUndo() && !ink.CanClear(), "shape begins empty");
        ink.Move({60, 45});
        auto drag = ink.Snapshot();
        ink.Move({39, 32});
        ink.Finish({10, 15});
        auto scene = ink.Snapshot();
        auto shape = scene->at(1);
        Require(drag->at(1)->points.back().x == 60 && shape->points.size() == 2 &&
                    shape->points.back().x == 10 && shape->points.back().y == 15 && shape->tool == tool,
                "only endpoints retained");
        Require(shape->width == 8 && shape->color == RGB(32, 108, 244) && scene->at(0) == pen->front() &&
                    scene->at(0)->width == 4 && scene->at(0)->color == RGB(236, 55, 34),
                "independent styles");
        ink.Undo(false);
        ink.Begin({5, 5}, tool, 0, 2);
        ink.Finish({5, 5});
        Require(ink.CanRedo() && ink.Snapshot()->size() == 1, "empty gesture keeps redo");
    }
    ink.Begin({1, 2}, Tool::Rectangle, 0, 4);
    ink.Move({1, 10});
    Require(ink.Snapshot()->size() == 1, "no empty rectangle preview");
    ink.Finish({1, 10});
    Require(ink.CanRedo(), "zero width rectangle ignored");
    ink.Begin({1, 1}, Tool::Line, 0, 2);
    ink.Move({40, 1});
    ink.Cancel();
    Require(ink.CanRedo() && ink.Snapshot()->size() == 1, "cancel keeps redo");
    ink.Undo(true);
    auto original = ink.Snapshot();
    ink.Clear();
    ink.Clear();
    Require(ink.Snapshot()->empty() && !ink.CanClear() && ink.CanUndo(), "clear all once");
    ink.Undo(false);
    Require(*ink.Snapshot() == *original && ink.CanRedo(), "restore all marks");
    ink.Undo(true);
    ink.Begin({7, 8}, Tool::Line, RGB(10, 163, 83), 2);
    ink.Finish({7, 90});
    Require(ink.Snapshot()->size() == 1, "vertical line after clear");
    ink.Undo(false);
    ink.Undo(false);
    Require(*ink.Snapshot() == *original, "undo through clear");
    ink.Begin({8, 8}, Tool::Pen, 0, 2);
    ink.Finish({8, 8});
    Require(!ink.CanRedo() && ink.Snapshot()->size() == 3, "new dot discards redo");
}
} // namespace
int main()
{
    try
    {
        Run();
        std::puts("PASS recording text, numbering, gestures, snapshots, undo, redo and clear");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL %s\n", e.what());
        return 1;
    }
}
