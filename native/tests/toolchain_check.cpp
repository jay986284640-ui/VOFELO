#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdio>

#if !defined(_M_X64) || defined(_DLL)
#error Expected Windows x64 and a statically linked MSVC runtime
#endif

namespace
{
using Microsoft::WRL::ComPtr;

HRESULT CheckGraphics()
{
    ComPtr<ID2D1Factory> drawing;
    HRESULT result = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.GetAddressOf());
    if (FAILED(result))
        return result;

    ComPtr<IDWriteFactory> text;
    result = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown**>(text.GetAddressOf()));
    if (FAILED(result))
        return result;

    ComPtr<IWICImagingFactory> imaging;
    result = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(imaging.GetAddressOf()));
    if (FAILED(result))
        return result;

    ComPtr<IWICBitmap> bitmap;
    return imaging->CreateBitmap(1, 1, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                 bitmap.GetAddressOf());
}
} // namespace

int main()
{
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(result))
    {
        result = CheckGraphics();
        CoUninitialize();
    }
    if (FAILED(result))
    {
        std::fprintf(stderr, "Graphics initialization failed (HRESULT 0x%08lX)\n",
                     static_cast<unsigned long>(result));
        return 1;
    }
    return 0;
}
