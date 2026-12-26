#pragma once
#include <vofelo/annotation/document.hpp>

namespace vofelo::recording
{
// UI thread only. The recording thread receives immutable snapshots, never the live gesture.
class Ink
{
  public:
    using Strokes = std::vector<std::shared_ptr<const annotation::Mark>>;
    void Begin(POINT point, annotation::Tool tool, COLORREF color, int width);
    void Move(POINT point);
    void Finish(POINT point);
    void Cancel();
    // Image coordinates and font height are in output pixels. Number labels derive their own value.
    bool AddLabel(annotation::Tool tool, POINT point, SIZE canvas, COLORREF color, int height,
                  std::wstring text = {});
    void Clear();
    void Undo(bool redo);
    bool Active() const
    {
        return !gesture_.points.empty();
    }
    bool CanUndo() const
    {
        return !Active() && applied_ > 0;
    }
    bool CanRedo() const
    {
        return !Active() && applied_ < history_.size();
    }
    bool CanClear() const
    {
        return CanUndo() && history_[applied_ - 1] != nullptr;
    }
    std::shared_ptr<const Strokes> Snapshot() const;

  private:
    void Commit(std::shared_ptr<const annotation::Mark> mark);
    // A null entry starts a blank canvas. Undoing it restores the whole previous set in one step.
    Strokes history_;
    size_t applied_ = 0;
    annotation::Mark gesture_;
};
} // namespace vofelo::recording
