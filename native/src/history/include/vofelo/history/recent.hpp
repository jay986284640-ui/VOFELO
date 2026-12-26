#pragma once
#include <vofelo/annotation/document.hpp>
#include <deque>
namespace vofelo::history
{
class Recent
{
  public:
    void Enable(bool enabled);
    std::shared_ptr<annotation::Document> Push(imaging::Image image, std::vector<RECT> windows = {});
    std::shared_ptr<annotation::Document> Browse(int step);

  private:
    std::deque<std::shared_ptr<annotation::Document>> documents_;
    int index_ = -1;
    bool enabled_ = true;
};
} // namespace vofelo::history
