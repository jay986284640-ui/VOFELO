#pragma once
#include <windows.h>
#include <optional>
#include <string>
namespace vofelo::translation
{
// UI thread only. A busy clipboard returns nullopt. An empty string opens manual input.
struct SelectionInput
{
    virtual ~SelectionInput() = default;
    virtual ULONGLONG Now() const = 0;
    virtual HWND Foreground() const = 0;
    virtual bool ModifiersDown() const = 0;
    virtual DWORD Sequence() const = 0;
    virtual bool Copy() const = 0;
    virtual std::optional<std::wstring> Read(HWND source, DWORD previous) const = 0;
};
class Selection
{
  public:
    enum class Result
    {
        Waiting,
        Cancelled,
        Open
    };
    Selection();
    explicit Selection(const SelectionInput& input) : input_(input) {}
    bool Begin();
    void Cancel();
    Result Poll(std::wstring& text);

  private:
    const SelectionInput& input_;
    HWND source_ = nullptr;
    DWORD serial_ = 0;
    ULONGLONG deadline_ = 0;
    bool sent_ = false;
    bool active_ = false;
};
} // namespace vofelo::translation
