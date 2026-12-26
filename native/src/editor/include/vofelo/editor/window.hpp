#pragma once
#include <vofelo/annotation/document.hpp>
#include <vofelo/editor/crop.hpp>
namespace vofelo::editor
{
struct Actions
{
    imaging::Text text;
    std::function<void(imaging::Image)> pin;
    std::function<std::shared_ptr<annotation::Document>(int)> browse;
    std::function<void(imaging::Image)> recognize;
    std::function<void()> onPinEditClosed = {};
};
class Editor
{
  public:
    Editor() = default;
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;
    bool Open(std::shared_ptr<annotation::Document> document, Actions actions, RECT anchor = {});
    bool Active() const
    {
        return window_ != nullptr;
    }
    bool Filter(MSG& msg);

  private:
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Message(HWND, UINT, WPARAM, LPARAM);
    void Paint();
    void Pointer(UINT, POINT);
    void Command(int);
    void Layout();
    SIZE LayoutButtons(SIZE available);
    bool CreateButtons(HWND parent);
    bool CreateBar();
    static LRESULT CALLBACK Toolbar(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    HWND Buttons() const
    {
        return bar_ ? bar_ : window_;
    }
    RECT anchor_{};
    HWND bar_ = nullptr;
    void ShowProperties(int command, bool shapes);
    bool PropertiesKey(WPARAM key);
    const wchar_t* ToolLabel() const;
    void Dismiss();
    static LRESULT CALLBACK Properties(HWND, UINT, WPARAM, LPARAM);
    HWND properties_ = nullptr;
    int index_ = 0;
    bool shapes_ = false;
    void Refresh();
    void LayoutText(bool resize);
    void FinishText(bool apply);
    std::unique_ptr<std::remove_pointer_t<HFONT>, decltype(&DeleteObject)> draftFont_{nullptr, DeleteObject};
    RECT Viewport() const;
    HWND window_ = nullptr, canvas_ = nullptr, input_ = nullptr;
    std::shared_ptr<annotation::Document> doc_;
    Actions actions_;
    imaging::Bitmap preview_{nullptr, DeleteObject};
    annotation::Mark style_, gesture_;
    int selected_ = -1;
    POINT start_{};
    RECT workspace_{};
    CropFrame crop_;
    bool drawing_ = false;
};
} // namespace vofelo::editor
