#include <vofelo/annotation/document.hpp>
#include <vofelo/editor/export.hpp>
#include <vofelo/editor/crop.hpp>
#include <vofelo/history/recent.hpp>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdio>
using namespace vofelo;
using Microsoft::WRL::ComPtr;
namespace
{
bool Matches(const std::filesystem::path& path, bool jpeg)
{
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    GUID container{};
    UINT width = 0, height = 0;
    BYTE bgr[3]{};
    WICRect sample{6, 6, 1, 1};
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(factory.GetAddressOf()))) &&
           SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                        WICDecodeMetadataCacheOnLoad, &decoder)) &&
           SUCCEEDED(decoder->GetContainerFormat(&container)) &&
           container == (jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng) &&
           SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&width, &height)) &&
           width == 20 && height == 16 && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
           SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone,
                                           nullptr, 0, WICBitmapPaletteTypeCustom)) &&
           SUCCEEDED(converter->CopyPixels(&sample, 3, 3, bgr)) && bgr[0] < 20 && bgr[1] < 20 && bgr[2] > 230;
}
bool CropGeometry()
{
    editor::CropFrame frame;
    RECT full{0, 0, 100, 100};
    frame.Reset(full);
    auto matches = [&](RECT expected) {
        auto b = frame.Bounds();
        return EqualRect(&b, &expected) != FALSE;
    };
    auto drag = [&](POINT start, POINT end) {
        frame.Begin(start, 3, 3);
        frame.Drag(end);
        frame.End();
    };
    const RECT windows[] = {{24, 20, 72, 75}, {-10, 0, 90, 88}};
    if (!frame.Recommend({5, 15}, windows) || !matches({0, 0, 90, 88}) ||
        !frame.Recommend({40, 40}, windows) || !matches(windows[0]))
        return false;
    frame.Begin({40, 40}, 3, 3);
    if (frame.Recommend({95, 95}, windows) || !matches(windows[0]))
        return false;
    frame.Reset(full);
    frame.Recommend({40, 40}, windows);
    if (!frame.Recommend({95, 95}, windows) || !matches(full))
        return false;
    drag({0, 0}, {15, 25});
    drag({100, 100}, {60, 75});
    if (!matches({15, 25, 60, 75}))
        return false;
    frame.Begin({15, 55}, 3, 3);
    frame.Drag({70, 55});
    if (!matches({58, 25, 60, 75}))
        return false;
    frame.CancelDrag();
    drag({24, 45}, {-8, 152});
    if (!matches({0, 50, 45, 100}))
        return false;
    drag({84, 10}, {85, 11});
    if (!matches({0, 50, 45, 100}))
        return false;
    drag({75, 39}, {30, 15});
    if (!matches({30, 15, 75, 39}))
        return false;
    imaging::Bitmap surface(CreateBitmap(100, 100, 1, 32, nullptr), DeleteObject);
    imaging::View view(surface.get());
    PatBlt(view.get(), 0, 0, 100, 100, WHITENESS);
    frame.Paint(view.get(), full, frame.Bounds(), 96);
    auto outside = GetPixel(view.get(), 5, 5);
    return GetRValue(outside) > 0 && GetRValue(outside) < 255 && GetRValue(outside) == GetGValue(outside) &&
           GetGValue(outside) == GetBValue(outside) && GetPixel(view.get(), 45, 25) == RGB(255, 255, 255) &&
           GetPixel(view.get(), 30, 21) == RGB(255, 140, 0);
}
int Check()
{
    if (!CropGeometry())
        return 20;
    imaging::Image image(CreateBitmap(32, 24, 1, 32, nullptr), DeleteObject);
    {
        imaging::View view(image.get());
        if (!PatBlt(view.get(), 0, 0, 32, 24, WHITENESS))
            return 1;
    }
    annotation::Document doc(image);
    auto scene = doc.Current();
    scene.crop = {8, 4, 28, 20};
    annotation::Mark cover;
    cover.tool = annotation::Tool::Cover;
    cover.color = RGB(255, 0, 0);
    cover.points = {{8, 4}, {24, 20}};
    scene.marks.push_back(std::make_shared<annotation::Mark>(cover));
    doc.Commit(scene);
    doc.Undo(false);
    if (!doc.Current().marks.empty() || doc.Current().crop.left)
        return 2;
    doc.Undo(true);
    auto out = doc.Render();
    {
        imaging::View view(out.get());
        if (GetPixel(view.get(), 0, 0) != cover.color || GetPixel(view.get(), 19, 15) != RGB(255, 255, 255))
            return 3;
    }
    for (bool jpeg : {true, false})
    {
        auto path = std::filesystem::current_path() / (jpeg ? L"output-check.jpg" : L"output-check.png");
        if (!editor::Save(out.get(), path) || !Matches(path, jpeg))
            return 4;
        if (editor::Save(nullptr, path) || !Matches(path, jpeg))
            return 5;
        std::filesystem::remove(path);
    }
    doc.Reset(image);
    if (!doc.Current().marks.empty() || doc.Current().crop.left)
        return 6;
    annotation::Mark label;
    label.tool = annotation::Tool::Text;
    label.points = {{3, 2}, {3, 2}};
    label.text = L"VOFELO";
    label.font.lfHeight = -18;
    auto bounds = label.Bounds();
    if (bounds.left != 3 || bounds.top != 2 || bounds.right <= 10 || bounds.bottom <= 2)
        return 11;
    label.text = L"VOFELO\r\nVOFELO";
    auto multiline = label.Bounds();
    if (multiline.right != bounds.right ||
        multiline.bottom - multiline.top != 2 * (bounds.bottom - bounds.top))
        return 17;
    {
        imaging::View view(image.get());
        SetPixel(view.get(), 9, 5, RGB(0, 0, 0));
    }
    annotation::Mark mosaic;
    mosaic.tool = annotation::Tool::Mosaic;
    mosaic.points = {{0, 0}, {16, 12}};
    mosaic.width = 2;
    scene = doc.Current();
    scene.crop = {8, 4, 28, 20};
    scene.marks.push_back(std::make_shared<annotation::Mark>(mosaic));
    doc.Commit(scene);
    auto redacted = doc.Render();
    {
        imaging::View view(redacted.get());
        if (GetPixel(view.get(), 1, 1) != GetPixel(view.get(), 6, 6) ||
            GetPixel(view.get(), 9, 9) != RGB(255, 255, 255))
            return 12;
    }
    history::Recent recent;
    std::weak_ptr<annotation::Document> first;
    {
        auto saved = recent.Push(image);
        saved->Commit(scene);
        first = saved;
    }
    if (first.expired() || recent.Browse(0)->Current().marks.empty() ||
        recent.Browse(0)->Current().crop.left != 8)
        return 13;
    recent.Browse(0)->Undo(false);
    if (!recent.Browse(0)->Current().marks.empty())
        return 14;
    for (int i = 0; i < 30; i++)
        recent.Push(imaging::Image(CreateBitmap(1, 1, 1, 32, nullptr), DeleteObject));
    if (!first.expired())
        return 15;
    auto last = recent.Browse(0);
    for (int i = 0; i < 30; i++)
        if (recent.Browse(1)->Original() == image)
            return 7;
    if (recent.Browse(0) != last)
        return 8;
    first = last;
    last.reset();
    recent.Enable(false);
    if (!first.expired() || !recent.Push(image))
        return 16;
    recent.Enable(true);
    return recent.Browse(0) ? 9 : 0;
}
} // namespace
int main()
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 10;
    auto result = Check();
    CoUninitialize();
    if (result)
        std::fprintf(stderr, "Output check failed at step %d\n", result);
    return result;
}
