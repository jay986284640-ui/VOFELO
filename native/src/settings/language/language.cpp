#include <vofelo/settings/language.hpp>
#include <windows.h>
#include <sstream>
#include <stdexcept>
namespace vofelo::settings
{
Language::Language(const std::wstring& language)
{
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(201), RT_RCDATA);
    auto bytes = static_cast<int>(SizeofResource(nullptr, resource));
    auto data = static_cast<const char*>(LockResource(LoadResource(nullptr, resource)));
    std::wstring text(static_cast<size_t>(bytes), L' ');
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, bytes, text.data(), bytes);
    if (!count)
        throw std::runtime_error("Missing translations");
    text.resize(static_cast<size_t>(count));
    std::wistringstream lines(text);
    std::wstring line;
    while (std::getline(lines, line))
    {
        if (line.ends_with(L'\r'))
            line.pop_back();
        std::wistringstream row(line);
        std::vector<std::wstring> fields;
        std::wstring field;
        while (std::getline(row, field, L'\t'))
            fields.push_back(field);
        if (fields.size() != 9)
            throw std::runtime_error("Invalid resource row");
        if (codes_.empty())
        {
            codes_ = fields;
            for (size_t i = 0; i < codes_.size(); ++i)
                if (codes_[i] == language)
                    index_ = i;
        }
        else
            messages_.emplace(fields.front(), fields[index_]);
    }
}
const wchar_t* Language::operator()(const wchar_t* key) const
{
    auto it = messages_.find(key);
    return it == messages_.end() ? key : it->second.c_str();
}
} // namespace vofelo::settings
