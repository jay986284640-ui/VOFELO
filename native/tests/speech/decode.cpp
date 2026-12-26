#include <vofelo/speech/playback.hpp>
#include <wincrypt.h>
#include <objbase.h>
#include <cstdio>
#include <string_view>
#include <utility>
namespace
{
std::vector<BYTE> RoundTrip(const std::vector<BYTE>& data)
{
    DWORD size = 0;
    constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    if (!CryptBinaryToString(data.data(), DWORD(data.size()), flags, nullptr, &size))
        throw E_FAIL;
    std::wstring encoded(size, 0);
    if (!CryptBinaryToString(data.data(), DWORD(data.size()), flags, encoded.data(), &size))
        throw E_FAIL;
    encoded.resize(size);
    return vofelo::speech::Decode(encoded);
}
int Run(bool play)
{
    using vofelo::speech::Decode;
    for (auto invalid : {L"", L"AQID", L"bm90LWEtV0FWRS1maWxl"})
    {
        try
        {
            Decode(invalid);
            return 1;
        }
        catch (...)
        {
        }
    }
    constexpr BYTE header[] =
        "RIFF\x64\x06\x00\x00WAVEfmt "
        "\x10\x00\x00\x00\x01\x00\x01\x00\x40\x1f\x00\x00\x80\x3e\x00\x00\x02\x00\x10\x00"
        "data\x40\x06\x00\x00";
    std::vector<BYTE> wave(1644);
    memcpy(wave.data(), header, 44);
    if (RoundTrip(wave) != wave)
        return 3;
    // MPEG-1 Layer III, 128 kb/s, 48 kHz, mono. Empty granules produce silence.
    constexpr BYTE frame[] = {0xff, 0xfb, 0x94, 0xc0};
    std::vector<BYTE> mp3(384 * 16);
    for (size_t i = 0; i < mp3.size(); i += 384)
        memcpy(mp3.data() + i, frame, sizeof(frame));
    auto pcm = RoundTrip(mp3);
    DWORD rate = 0;
    memcpy(&rate, pcm.data() + 24, sizeof(rate));
    if (pcm.size() < 44 + 1152 * 2 || memcmp(pcm.data(), "RIFF", 4) || rate != 48000)
        return 6;
    for (size_t i = 44; i < pcm.size(); ++i)
        if (pcm[i])
            return 7;
    if (play)
    {
        vofelo::speech::Playback player;
        player.Play(std::move(pcm));
        Sleep(40);
        player.Play(wave);
        Sleep(20);
        player.Stop();
        if (player.FinishIfDone())
            return 8;
        player.Play(std::move(wave));
        auto deadline = GetTickCount64() + 5000;
        while (!player.FinishIfDone())
        {
            if (GetTickCount64() >= deadline)
                return 9;
            Sleep(10);
        }
        if (player.FinishIfDone())
            return 10;
        std::puts("PASS silent MP3 and WAV playback switch, stop and natural completion");
    }
    return 0;
}
} // namespace
int main(int argc, char** argv)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        return 4;
    int result = 5;
    try
    {
        result = Run(argc == 2 && std::string_view(argv[1]) == "--play");
    }
    catch (HRESULT hr)
    {
        std::fprintf(stderr, "audio HRESULT %08lx\n", hr);
    }
    CoUninitialize();
    return result;
}
