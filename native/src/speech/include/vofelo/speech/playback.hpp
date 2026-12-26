#pragma once
#include <windows.h>
#include <mmsystem.h>
#include <string>
#include <vector>
namespace vofelo::speech
{
// Converts a short base64-encoded MP3 or WAV response to bounded 16-bit PCM.
std::vector<BYTE> Decode(const std::wstring& audio);
class Playback
{
  public:
    Playback() = default;
    ~Playback()
    {
        Stop();
    }
    Playback(const Playback&) = delete;
    Playback& operator=(const Playback&) = delete;
    void Play(std::vector<BYTE> sound);
    void Stop();
    // Returns true once when the submitted audio finishes naturally.
    bool FinishIfDone();

  private:
    HWAVEOUT device_ = nullptr;
    WAVEHDR buffer_{};
    HANDLE signal_ = nullptr;
    std::vector<BYTE> sound_;
};
} // namespace vofelo::speech
