#pragma once
#include <vofelo/imaging/image.hpp>
#include <vector>
namespace vofelo::annotation
{
enum class Tool
{
    Select,
    Pen,
    Rectangle,
    Ellipse,
    Line,
    Arrow,
    Text,
    Number,
    Mosaic,
    Cover,
    Crop
};
struct Mark
{
    Tool tool = Tool::Pen;
    std::vector<POINT> points;
    COLORREF color = RGB(0, 160, 190);
    int width = 3;
    bool fill = false;
    LOGFONT font{};
    std::wstring text;
    RECT Bounds() const;
    void Draw(HDC dc) const;
};
struct Scene
{
    RECT crop{};
    std::vector<std::shared_ptr<const Mark>> marks;
};
class Document
{
  public:
    explicit Document(imaging::Image pixels, std::vector<RECT> windows = {})
    {
        Reset(std::move(pixels));
        windows_ = std::move(windows);
    }
    void Reset(imaging::Image pixels);
    void Commit(Scene scene);
    void Undo(bool redo);
    bool CanUndo() const
    {
        return !undo_.empty();
    }
    bool CanRedo() const
    {
        return !redo_.empty();
    }
    imaging::Bitmap Render() const;
    const Scene& Current() const
    {
        return current_;
    }
    const imaging::Image& Original() const
    {
        return pixels_;
    }
    const std::vector<RECT>& CropWindows() const
    {
        return windows_;
    }
    RECT Full() const
    {
        return full_;
    }

  private:
    imaging::Image pixels_;
    RECT full_{};
    std::vector<RECT> windows_;
    Scene current_;
    std::vector<Scene> undo_, redo_;
};
} // namespace vofelo::annotation
