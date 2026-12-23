#pragma once
#include <string>
#include <unordered_map>
#include <vector>
namespace vofelo::settings
{
class Language
{
  public:
    explicit Language(const std::wstring& language);
    const wchar_t* operator()(const wchar_t* key) const;
    size_t Index() const
    {
        return index_;
    }
    bool Rtl() const
    {
        return codes_[index_] == L"ar";
    }
    const std::wstring& Code(size_t index) const
    {
        return codes_.at(index);
    }

  private:
    size_t index_ = 0;
    std::vector<std::wstring> codes_;
    std::unordered_map<std::wstring, std::wstring> messages_;
};
} // namespace vofelo::settings
