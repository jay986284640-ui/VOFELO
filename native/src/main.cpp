#include <vofelo/desktop/session.hpp>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <roapi.h>
#include <string_view>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_WIN95_CLASSES};
    if (!InitCommonControlsEx(&controls) || FAILED(RoInitialize(RO_INIT_SINGLETHREADED)))
        return 1;
    int result = 1;
    try
    {
        bool show = false, isolated = false;
        int count = 0;
        auto arguments = CommandLineToArgvW(GetCommandLine(), &count);
        if (!arguments)
            throw GetLastError();
        for (int i = 1; i < count; ++i)
        {
            auto argument = std::wstring_view(arguments[i]);
            show |= argument == L"--settings";
            isolated |= argument == L"--isolated";
        }
        LocalFree(arguments);
        result = vofelo::desktop::Run(show, isolated);
    }
    catch (...)
    {
        MessageBox(nullptr,
                   L"VOFELO 无法启动，请检查设置文件和目录权限。\nVOFELO could not start. Check the settings "
                   L"file and directory permissions.",
                   L"VOFELO Native", MB_ICONERROR);
    }
    RoUninitialize();
    return result;
}
