#include "guide.hpp"
#include <vofelo/settings/language.hpp>
#include <cstdio>
#include <stdexcept>
#include <source_location>

namespace
{
void Check(bool ok, std::source_location at = std::source_location::current())
{
    if (!ok)
        throw std::runtime_error("capture guide line " + std::to_string(at.line()));
}
void Exercise(HDC dc)
{
    using namespace vofelo;
    settings::Language languages(L"zh-CN");
    for (size_t i = 0; i < 9; ++i)
    {
        settings::Language language(languages.Code(i));
        for (UINT dpi : {96, 120, 144, 192, 240})
        {
            auto render = [&](RECT screen, POINT pointer, bool history, bool modes, int rows) {
                auto hint = language(modes ? L"拖动选择或移动区域，Enter 编辑，Ctrl+C 复制，Esc 取消"
                                           : L"请选择文字识别区域");
                auto result =
                    capture::DrawGuide(dc, screen, dpi, pointer, {}, hint, language, history, modes);
                RECT visible{};
                Check(IntersectRect(&visible, &result.panel, &screen) && EqualRect(&visible, &result.panel));
                Check(!PtInRect(&result.panel, pointer) && result.rows == rows);
                return result;
            };
            RECT screen{16, 20, 2416, 1620};
            auto bottom = render(screen, {1800, 820}, true, true, 6);
            POINT over{bottom.panel.left + 20, bottom.panel.bottom - 20};
            Check(!bottom.above && PtInRect(&bottom.avoid, over));
            auto top = render(screen, over, true, true, 6);
            Check(top.above && top.panel.bottom < bottom.panel.top);
            render(screen, {1800, 820}, false, true, 5);
            render(screen, {1800, 820}, false, false, 4);
            RECT small{16, 20, 816, 420};
            auto shortPanel = render(small, {810, 21}, true, true, 0);
            Check(render(small, {25, 410}, true, true, 0).above && !shortPanel.above);
        }
    }
}
} // namespace
int main()
{
    auto dc = CreateCompatibleDC(nullptr);
    auto image = CreateBitmap(2432, 1640, 1, 32, nullptr);
    auto old = SelectObject(dc, image);
    int result = 1;
    try
    {
        Check(dc && image && old && old != HGDI_ERROR);
        Exercise(dc);
        std::puts("PASS 9 languages, 5 DPI scales, normal, no history, OCR and compact pointer avoidance");
        result = 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "%s\n", e.what());
    }
    SelectObject(dc, old);
    DeleteObject(image);
    DeleteDC(dc);
    return result;
}
