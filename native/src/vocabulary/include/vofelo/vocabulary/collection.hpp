#pragma once
#include <map>
#include <string>

namespace vofelo::vocabulary
{
enum class State
{
    Ready,
    Saving,
    Saved,
    Duplicate,
    Unconfirmed
};

// The owner resets this UI-thread state on each new translation or OCR request.
// All cards share the submitted source and languages, so equal results represent the same entry.
class Collection
{
  public:
    State Status(const std::wstring& result) const;
    bool CanSave(const std::wstring& result) const;
    bool Begin(const std::wstring& result);
    void Finish(State outcome);

  private:
    std::map<std::wstring, State> entries_;
    std::wstring pending_;
};
} // namespace vofelo::vocabulary
