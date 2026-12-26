#include <vofelo/editor/export.hpp>
#include <commdlg.h>
#include <wincodec.h>
#include <wrl/client.h>
namespace vofelo::editor
{
namespace
{
bool Encode(HBITMAP out, const wchar_t* name, bool jpeg)
{
    BITMAP info{};
    if (!GetObject(out, sizeof(info), &info))
        return false;
    using Microsoft::WRL::ComPtr;
    HRESULT hr = S_OK;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(factory.GetAddressOf()));
    if (SUCCEEDED(hr))
        hr = factory->CreateBitmapFromHBITMAP(out, nullptr, WICBitmapIgnoreAlpha, bitmap.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = factory->CreateStream(stream.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = stream->InitializeFromFilename(name, GENERIC_WRITE);
    if (SUCCEEDED(hr))
        hr = factory->CreateEncoder(jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr,
                                    encoder.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr))
        hr = encoder->CreateNewFrame(frame.GetAddressOf(), props.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = frame->Initialize(props.Get());
    if (SUCCEEDED(hr))
        hr = frame->SetSize(info.bmWidth, info.bmHeight);
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    if (SUCCEEDED(hr))
        hr = frame->SetPixelFormat(&format);
    ComPtr<IWICFormatConverter> converter;
    if (SUCCEEDED(hr))
        hr = factory->CreateFormatConverter(converter.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = converter->Initialize(bitmap.Get(), format, WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr))
        hr = frame->WriteSource(converter.Get(), nullptr);
    if (SUCCEEDED(hr))
        hr = frame->Commit();
    if (SUCCEEDED(hr))
        hr = encoder->Commit();

    return SUCCEEDED(hr);
}
} // namespace
bool Save(HBITMAP pixels, const std::filesystem::path& file)
{
    auto ext = file.extension().wstring();
    bool jpeg = !_wcsicmp(ext.c_str(), L".jpg") || !_wcsicmp(ext.c_str(), L".jpeg");
    if (!jpeg && _wcsicmp(ext.c_str(), L".png"))
        return false;
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileName(file.parent_path().c_str(), L"vof", 0, temp))
        return false;
    if (Encode(pixels, temp, jpeg) &&
        MoveFileEx(temp, file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFile(temp);
    return false;
}
bool SaveAs(HWND owner, HBITMAP pixels)
{
    wchar_t name[32768] = L"Screenshot";
    OPENFILENAME f{sizeof(f)};
    f.hwndOwner = owner;
    f.lpstrFile = name;
    f.nMaxFile = 32768;
    f.lpstrDefExt = L"png";
    f.lpstrFilter = L"PNG (*.png)\0*.png\0JPEG (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0";
    f.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileName(&f))
        return CommDlgExtendedError() == 0;
    return Save(pixels, name);
}
} // namespace vofelo::editor
