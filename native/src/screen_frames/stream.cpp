#include <vofelo/screen_frames/frame.hpp>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

namespace vofelo::screen_frames
{
using Microsoft::WRL::ComPtr;
namespace
{
// Draw only the clipped cursor patch. Keep the cached desktop free of cursor and ink.
bool PaintCursor(Frame& frame, RECT area, const CURSORINFO& pointer)
{
    ICONINFO icon{};
    if (!GetIconInfo(pointer.hCursor, &icon))
        return false;
    imaging::Bitmap mask(icon.hbmMask, DeleteObject), color(icon.hbmColor, DeleteObject);
    BITMAP info{};
    if (!GetObject(mask.get(), sizeof(info), &info))
        return false;
    LONG x = pointer.ptScreenPos.x - LONG(icon.xHotspot);
    LONG y = pointer.ptScreenPos.y - LONG(icon.yHotspot);
    RECT rect{x, y, x + info.bmWidth, y + (color ? info.bmHeight : info.bmHeight / 2)};
    RECT clip{};
    if (!IntersectRect(&clip, &rect, &area))
        return true;
    Frame patch{clip.right - clip.left, clip.bottom - clip.top, {}};
    patch.pixels.resize(size_t(patch.width) * patch.height);
    auto row = [&](int i) {
        return frame.pixels.data() + size_t(clip.top - area.top + i) * frame.width + (clip.left - area.left);
    };
    for (int i = 0; i < patch.height; ++i)
        memcpy(patch.pixels.data() + size_t(i) * patch.width, row(i), size_t(patch.width) * 4);
    auto bitmap = patch.Bitmap();
    imaging::View view(bitmap.get());
    if (!view.get() ||
        !DrawIconEx(view.get(), x - clip.left, y - clip.top, pointer.hCursor, 0, 0, 0, nullptr, DI_NORMAL))
        return false;
    GdiFlush();
    if (!GetObject(bitmap.get(), sizeof(info), &info) || !info.bmBits)
        return false;
    for (int i = 0; i < patch.height; ++i)
    {
        auto source = static_cast<const uint32_t*>(info.bmBits) + size_t(i) * patch.width;
        for (int j = 0; j < patch.width; ++j)
            row(i)[j] = source[j] & 0xffffff;
    }
    return true;
}
} // namespace
struct RegionStream::State
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> source;
    ComPtr<ID3D11Texture2D> staging;
    D3D11_BOX box{};
    Frame previous;
    bool separatePointer = false;

    bool Open(RECT bounds)
    {
        auto monitor = MonitorFromRect(&bounds, MONITOR_DEFAULTTONULL);
        MONITORINFO mi{sizeof(mi)};
        RECT clipped{};
        if (!monitor || !GetMonitorInfo(monitor, &mi) || !IntersectRect(&clipped, &bounds, &mi.rcMonitor) ||
            !EqualRect(&bounds, &clipped))
            return false;
        int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        if (size_t(width) * height > 32000000)
            return false;
        ComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
            return false;
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, &adapter)); ++i)
        {
            ComPtr<IDXGIOutput> output;
            for (UINT j = 0; SUCCEEDED(adapter->EnumOutputs(j, &output)); ++j)
            {
                ComPtr<IDXGIOutput6> display;
                DXGI_OUTPUT_DESC1 info{};
                if (FAILED(output.As(&display)) || FAILED(display->GetDesc1(&info)) ||
                    info.Monitor != monitor)
                    continue;
                if (info.Rotation != DXGI_MODE_ROTATION_IDENTITY ||
                    info.ColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709 ||
                    !EqualRect(&mi.rcMonitor, &info.DesktopCoordinates))
                    return false;
                if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                                             D3D11_SDK_VERSION, &device, nullptr, &context)) ||
                    FAILED(display->DuplicateOutput(device.Get(), &source)))
                    return false;
                OffsetRect(&bounds, -mi.rcMonitor.left, -mi.rcMonitor.top);
                box = {UINT(bounds.left), UINT(bounds.top), 0, UINT(bounds.right), UINT(bounds.bottom), 1};
                D3D11_TEXTURE2D_DESC desc{};
                desc.Width = width;
                desc.Height = height;
                desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
                desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                desc.Usage = D3D11_USAGE_STAGING;
                desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging));
            }
        }
        return false;
    }
    bool Read()
    {
        ComPtr<IDXGIResource> resource;
        DXGI_OUTDUPL_FRAME_INFO info{};
        // A mouse-only notification can arrive before the first valid desktop texture.
        for (int attempt = 0;; ++attempt)
        {
            auto status = source->AcquireNextFrame(previous.pixels.empty() ? 40 : 5, &info, &resource);
            if (status == DXGI_ERROR_WAIT_TIMEOUT)
                return !previous.pixels.empty();
            if (FAILED(status))
                return false;
            if (info.LastMouseUpdateTime.QuadPart)
                separatePointer = info.PointerPosition.Visible != FALSE;
            if (info.LastPresentTime.QuadPart)
                break;
            resource.Reset();
            if (FAILED(source->ReleaseFrame()))
                return false;
            if (!previous.pixels.empty() || attempt >= 2)
                return !previous.pixels.empty();
        }
        struct Lease
        {
            IDXGIOutputDuplication* owner;
            ~Lease()
            {
                owner->ReleaseFrame();
            }
        } lease{source.Get()};
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(resource.As(&texture)))
            return false;
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        if (desc.Width < box.right || desc.Height < box.bottom || desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM)
            return false;
        // Only copy the selected rectangle to CPU memory.
        context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), 0, &box);
        previous.width = int(box.right - box.left);
        previous.height = int(box.bottom - box.top);
        previous.pixels.resize(size_t(previous.width) * previous.height);
        D3D11_MAPPED_SUBRESOURCE data{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &data)))
            return false;
        for (int y = 0; y < previous.height; ++y)
        {
            auto row = reinterpret_cast<const uint32_t*>(static_cast<const BYTE*>(data.pData) +
                                                         size_t(y) * data.RowPitch);
            auto dest = previous.pixels.data() + size_t(y) * previous.width;
            for (int x = 0; x < previous.width; ++x)
                dest[x] = row[x] & 0xffffff;
        }
        context->Unmap(staging.Get(), 0);
        return true;
    }
};

RegionStream::RegionStream(RECT bounds) : bounds_(bounds), state_(std::make_unique<State>())
{
    if (!state_->Open(bounds))
        state_.reset();
}
RegionStream::~RegionStream() = default;
Frame RegionStream::Next(bool cursor)
{
    usedDuplication_ = false;
    if (state_ && !state_->Read())
        state_.reset();
    CURSORINFO pointer{sizeof(pointer)};
    if (!state_ || !GetCursorInfo(&pointer))
        return Capture(bounds_, cursor);

    // When the driver blends the mouse into the texture we cannot reliably hide it or draw it twice.
    bool visible = (pointer.flags & CURSOR_SHOWING) != 0;
    if (visible && !state_->separatePointer &&
        MonitorFromPoint(pointer.ptScreenPos, MONITOR_DEFAULTTONULL) ==
            MonitorFromRect(&bounds_, MONITOR_DEFAULTTONULL))
        return Capture(bounds_, cursor);

    auto frame = state_->previous;
    if (cursor && visible && !PaintCursor(frame, bounds_, pointer))
        return Capture(bounds_, cursor);
    usedDuplication_ = true;
    return frame;
}
} // namespace vofelo::screen_frames
