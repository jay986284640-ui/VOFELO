#include <vofelo/recording/writer.hpp>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
namespace vofelo::recording
{
namespace
{
using Microsoft::WRL::ComPtr;
class Animation final : public Writer
{
    ComPtr<IWICImagingFactory> factory_;
    ComPtr<IWICStream> stream_;
    ComPtr<IWICBitmapEncoder> encoder_;
    ComPtr<IWICPalette> palette_;
    std::vector<BYTE> indices_;
    int width_, height_;

  public:
    Animation(const wchar_t* file, int width, int height)
        : indices_(size_t(width) * height), width_(width), height_(height)
    {
        Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(factory_.GetAddressOf())));
        Check(factory_->CreateStream(&stream_));
        Check(stream_->InitializeFromFilename(file, GENERIC_WRITE));
        Check(factory_->CreateEncoder(GUID_ContainerFormatGif, nullptr, &encoder_));
        Check(encoder_->Initialize(stream_.Get(), WICBitmapEncoderNoCache));
        Check(factory_->CreatePalette(&palette_));
        WICColor colors[256]{};
        for (unsigned i = 0; i < 256; ++i)
            colors[i] = 0xff000000u | ((i >> 5) * 255 / 7 << 16) | (((i >> 2) & 7) * 255 / 7 << 8) |
                        ((i & 3) * 255 / 3);
        Check(palette_->InitializeCustom(colors, 256));
        Check(encoder_->SetPalette(palette_.Get()));
        ComPtr<IWICMetadataQueryWriter> metadata;
        Check(encoder_->GetMetadataQueryWriter(&metadata));
        BYTE app[] = "NETSCAPE2.0";
        BYTE data[] = {3, 1, 0, 0};
        PROPVARIANT value{};
        value.vt = VT_UI1 | VT_VECTOR;
        value.caub = {11, app};
        Check(metadata->SetMetadataByName(L"/appext/application", &value));
        value.caub = {4, data};
        Check(metadata->SetMetadataByName(L"/appext/data", &value));
    }
    void Write(const Frame& frame, long long startMs, long long durationMs) override
    {
        if (frame.width != width_ || frame.height != height_ || frame.pixels.size() != indices_.size())
            throw E_INVALIDARG;
        for (size_t i = 0; i < indices_.size(); ++i)
        {
            auto color = frame.pixels[i];
            indices_[i] = BYTE(((color >> 16) & 0xe0) | ((color >> 11) & 0x1c) | ((color >> 6) & 3));
        }
        ComPtr<IWICBitmapFrameEncode> page;
        Check(encoder_->CreateNewFrame(&page, nullptr));
        Check(page->Initialize(nullptr));
        Check(page->SetSize(width_, height_));
        auto format = GUID_WICPixelFormat8bppIndexed;
        Check(page->SetPixelFormat(&format));
        if (format != GUID_WICPixelFormat8bppIndexed)
            throw E_FAIL;
        ComPtr<IWICMetadataQueryWriter> metadata;
        Check(page->GetMetadataQueryWriter(&metadata));
        PROPVARIANT delay{};
        delay.vt = VT_UI2;
        delay.uiVal = USHORT(std::clamp((startMs + durationMs + 5) / 10 - (startMs + 5) / 10, 1LL, 65535LL));
        Check(metadata->SetMetadataByName(L"/grctlext/Delay", &delay));
        Check(page->WritePixels(height_, width_, UINT(indices_.size()), indices_.data()));
        Check(page->Commit());
    }
    void Finish() override
    {
        Check(encoder_->Commit());
    }
};
} // namespace
std::unique_ptr<Writer> Gif(const wchar_t* file, int w, int h)
{
    return std::make_unique<Animation>(file, w, h);
}
} // namespace vofelo::recording
