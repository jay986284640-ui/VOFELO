#include <vofelo/history/recent.hpp>
namespace vofelo::history
{
void Recent::Enable(bool enabled)
{
    enabled_ = enabled;
    if (!enabled)
    {
        documents_.clear();
        index_ = -1;
    }
}
std::shared_ptr<annotation::Document> Recent::Push(imaging::Image image, std::vector<RECT> windows)
{
    if (!image)
        return {};
    auto document = std::make_shared<annotation::Document>(std::move(image), std::move(windows));
    if (enabled_)
    {
        documents_.push_front(document);
        if (documents_.size() > 30)
            documents_.pop_back();
        index_ = 0;
    }
    return document;
}
std::shared_ptr<annotation::Document> Recent::Browse(int step)
{
    if (documents_.empty())
        return {};
    int size = static_cast<int>(documents_.size());
    index_ = (index_ + size + step) % size;
    return documents_[index_];
}
} // namespace vofelo::history
