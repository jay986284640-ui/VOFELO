#include <vofelo/speech/playback.hpp>
#include <wincrypt.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <shlwapi.h>
namespace vofelo::speech
{
namespace
{
using Microsoft::WRL::ComPtr;
void Check(HRESULT hr)
{
    if (FAILED(hr))
        throw hr;
}
struct Media
{
    Media()
    {
        Check(MFStartup(MF_VERSION));
    }
    ~Media()
    {
        MFShutdown();
    }
};
} // namespace
std::vector<BYTE> Decode(const std::wstring& audio)
{
    if (audio.empty() || audio.size() > 1048576)
        throw E_INVALIDARG;
    DWORD size = DWORD(audio.size());
    std::vector<BYTE> data(size);
    if (!CryptStringToBinary(audio.c_str(), DWORD(audio.size()), CRYPT_STRING_BASE64, data.data(), &size,
                             nullptr, nullptr) ||
        size < 12)
        throw E_INVALIDARG;
    bool wav = !memcmp(data.data(), "RIFF", 4) && !memcmp(data.data() + 8, "WAVE", 4);
    bool mp3 = !memcmp(data.data(), "ID3", 3) || (data[0] == 0xff && (data[1] & 0xe0) == 0xe0);
    if (!wav && !mp3)
        throw E_INVALIDARG;
    Media media;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(data.data(), size));
    if (!stream)
        throw E_OUTOFMEMORY;
    ComPtr<IMFByteStream> bytes;
    Check(MFCreateMFByteStreamOnStream(stream.Get(), &bytes));
    ComPtr<IMFAttributes> attributes;
    Check(bytes.As(&attributes));
    Check(attributes->SetString(MF_BYTESTREAM_CONTENT_TYPE, wav ? L"audio/wav" : L"audio/mpeg"));
    ComPtr<IMFSourceReader> reader;
    Check(MFCreateSourceReaderFromByteStream(bytes.Get(), nullptr, &reader));
    constexpr auto track = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    ComPtr<IMFMediaType> format;
    Check(MFCreateMediaType(&format));
    Check(format->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
    Check(format->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM));
    Check(format->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
    Check(reader->SetCurrentMediaType(track, nullptr, format.Get()));
    ComPtr<IMFMediaType> actual;
    Check(reader->GetCurrentMediaType(track, &actual));
    UINT32 channels = 0, rate = 0, bits = 0;
    Check(actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels));
    Check(actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate));
    Check(actual->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits));
    if (!channels || channels > 2 || bits != 16 || rate < 8000 || rate > 96000)
        throw E_INVALIDARG;
    DWORD block = channels * 2;
    std::vector<BYTE> out(44);
    for (int i = 0;; ++i)
    {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        Check(reader->ReadSample(track, 0, nullptr, &flags, nullptr, &sample));
        if (i >= 16384 || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)))
            throw E_INVALIDARG;
        if (sample)
        {
            ComPtr<IMFMediaBuffer> buffer;
            Check(sample->ConvertToContiguousBuffer(&buffer));
            DWORD count = 0;
            Check(buffer->GetCurrentLength(&count));
            if (count % block || out.size() + count > 44 + rate * block * 60)
                throw E_INVALIDARG;
            auto offset = out.size();
            out.resize(offset + count);
            BYTE* raw = nullptr;
            Check(buffer->Lock(&raw, nullptr, nullptr));
            memcpy(out.data() + offset, raw, count);
            Check(buffer->Unlock());
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
            break;
    }
    if (out.size() == 44)
        throw E_INVALIDARG;
    auto field = [&](int offset, DWORD value, size_t length = 4) {
        memcpy(out.data() + offset, &value, length);
    };
    memcpy(out.data(), "RIFF", 4);
    field(4, DWORD(out.size() - 8));
    memcpy(out.data() + 8, "WAVEfmt ", 8);
    field(16, 16);
    field(20, 1, 2);
    field(22, channels, 2);
    field(24, rate);
    field(28, rate * block);
    field(32, block, 2);
    field(34, bits, 2);
    memcpy(out.data() + 36, "data", 4);
    field(40, DWORD(out.size() - 44));
    return out;
}
void Playback::Play(std::vector<BYTE> sound)
{
    Stop();
    // Decode emits one canonical PCM chunk, with no variable-length WAV metadata.
    if (sound.size() <= 44 || sound.size() - 44 > MAXDWORD || memcmp(sound.data(), "RIFF", 4) ||
        memcmp(sound.data() + 8, "WAVEfmt ", 8) || memcmp(sound.data() + 36, "data", 4))
        throw E_INVALIDARG;
    WAVEFORMATEX format{};
    memcpy(&format, sound.data() + 20, 16);
    if (format.wFormatTag != WAVE_FORMAT_PCM || format.wBitsPerSample != 16 ||
        (format.nChannels != 1 && format.nChannels != 2) || format.nBlockAlign != format.nChannels * 2 ||
        format.nSamplesPerSec < 8000 || format.nSamplesPerSec > 96000 ||
        format.nAvgBytesPerSec != format.nSamplesPerSec * format.nBlockAlign ||
        (sound.size() - 44) % format.nBlockAlign)
        throw E_INVALIDARG;
    signal_ = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!signal_)
        throw E_FAIL;
    if (waveOutOpen(&device_, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(signal_), 0,
                    CALLBACK_EVENT) != MMSYSERR_NOERROR)
    {
        Stop();
        throw E_FAIL;
    }
    sound_ = std::move(sound);
    buffer_.lpData = reinterpret_cast<char*>(sound_.data() + 44);
    buffer_.dwBufferLength = DWORD(sound_.size() - 44);
    if (waveOutPrepareHeader(device_, &buffer_, sizeof(buffer_)) != MMSYSERR_NOERROR ||
        waveOutWrite(device_, &buffer_, sizeof(buffer_)) != MMSYSERR_NOERROR)
    {
        Stop();
        throw E_FAIL;
    }
}
bool Playback::FinishIfDone()
{
    // Opening the device can signal the event too. Only a returned buffer completes a clip.
    if (!signal_ || WaitForSingleObject(signal_, 0) != WAIT_OBJECT_0 || !(buffer_.dwFlags & WHDR_DONE))
        return false;
    Stop();
    return true;
}
void Playback::Stop()
{
    if (device_)
    {
        if (buffer_.dwFlags & WHDR_INQUEUE)
            waveOutReset(device_);
        if (buffer_.dwFlags & WHDR_PREPARED)
            waveOutUnprepareHeader(device_, &buffer_, sizeof(buffer_));
        waveOutClose(device_);
        device_ = nullptr;
    }
    if (signal_)
    {
        CloseHandle(signal_);
        signal_ = nullptr;
    }
    buffer_ = {};
    std::vector<BYTE>().swap(sound_);
}
} // namespace vofelo::speech
