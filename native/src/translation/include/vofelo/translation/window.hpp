#pragma once
#include <vofelo/extensions/manage.hpp>
#include <vofelo/imaging/image.hpp>
#include <future>
#include <vofelo/speech/playback.hpp>
#include <vofelo/vocabulary/collection.hpp>
namespace vofelo::translation
{
class Window
{
  public:
    Window() = default;
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    void Preferences(const std::wstring& settings);
    void Open(const std::filesystem::path& root, imaging::Text text, const std::wstring& source,
              imaging::Image image = {});
    bool Filter(MSG& message);

  private:
    static INT_PTR CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    INT_PTR Message(HWND, UINT, WPARAM, LPARAM);
    void Start(const std::wstring& kind);
    void Poll();
    void Cancel();
    void ResetResults();
    void UpdateInput();
    void CopyResult(bool source);
    void Configure();
    void Update();
    void Position();
    void RestoreChoices();
    void SaveChoices();
    void StopSpeech();
    void BuildCards();
    void ArrangeCards();
    void Resize();
    static void UpdateScroll(HWND edit);
    std::wstring LanguageCode(int id) const;
    static LRESULT CALLBACK Background(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    RECT sourceCard_{}, languageCard_{};
    void Paint(HDC dc) const;
    static LRESULT CALLBACK Panel(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    HWND panel_ = nullptr;
    std::vector<bool> folded_;
    int scroll_ = 0;
    SIZE Minimum(RECT work) const;
    bool configured_ = false;
    HMONITOR monitor_ = nullptr;
    struct Answer
    {
        std::wstring text;
        std::vector<BYTE> audio;
        vocabulary::State collection = vocabulary::State::Unconfirmed;
    };
    struct Job
    {
        std::future<Answer> answer;
        std::stop_source stop;
        size_t epoch;
        int slot;
        std::wstring kind;
    };
    std::vector<Job> jobs_;
    std::vector<std::wstring> results_;
    std::vector<extensions::Instance> services_;
    std::vector<bool> valid_;
    std::wstring ocrKey_, ocrLanguage_ = L"auto", model_;
    std::wstring submitted_, submittedFrom_, submittedTo_;
    bool modal_ = false;
    vocabulary::Collection collection_;
    size_t epoch_ = 0;
    std::filesystem::path root_;
    HWND window_ = nullptr;
    extensions::Proxy proxy_;
    std::wstring target_ = L"zh-CN";
    imaging::Text text_;
    imaging::Image image_;
    speech::Playback playback_;
};
} // namespace vofelo::translation
