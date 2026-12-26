#pragma once
#include <vofelo/recording/recorder.hpp>
#include <vofelo/recording/ink.hpp>
#include <atomic>
namespace vofelo::recording
{
class Session
{
  public:
    // The file picker runs on the UI thread. The frame provider runs on the capture thread.
    using Picker = std::function<std::filesystem::path(HWND, bool)>;
    using Capture = std::function<Frame(RECT, bool)>;
    Session() = default;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session();
    bool Open(RECT area, imaging::Text text, Picker picker = {}, Capture capture = {});
    bool Filter(MSG& message);
    bool Active() const
    {
        return window_ != nullptr;
    }
    // Returns true while the user is choosing, cancels exit, or waits for the file to finish.
    bool DeferExit();

  private:
    struct Input
    {
        std::atomic<bool> cursor = false;
        std::atomic<std::shared_ptr<const Ink::Strokes>> strokes;
    };
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Message(HWND, UINT, WPARAM, LPARAM);
    void Start();
    void Tick();
    void Annotate();
    void Publish();
    void EnableInk(bool enabled);
    void BeginText(POINT point);
    void FinishText(bool apply);
    void ShowTextEntry(bool visible);
    SIZE CanvasSize() const
    {
        return {area_.right - area_.left, area_.bottom - area_.top};
    }
    void CreateControls();
    void Layout(RECT target, bool initial);
    void SelectStyle(int id);
    void PaintColor(const DRAWITEMSTRUCT& item) const;
    void ClipOverlay();
    HWND window_ = nullptr, overlay_ = nullptr;
    RECT area_{};
    imaging::Text text_;
    Picker picker_;
    Capture capture_;
    bool drawing_ = false;
    bool video_ = false, choosing_ = false, exiting_ = false, closing_ = false;
    std::shared_ptr<Input> input_;
    std::unique_ptr<Recorder> recorder_;
    Ink ink_;
    int tool_ = 0, color_ = 0, width_ = 1, textSize_ = 1;
    bool typing_ = false;
    POINT textPoint_{};
    std::unique_ptr<std::remove_pointer_t<HFONT>, decltype(&DeleteObject)> font_{nullptr, DeleteObject};
};
} // namespace vofelo::recording
