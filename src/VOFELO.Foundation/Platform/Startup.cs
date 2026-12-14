using System;
using System.IO;
using Microsoft.Win32;
namespace VOFELO;
public static class Startup
{
    private const string KeyPath=@"Software\Microsoft\Windows\CurrentVersion\Run";
    private const string Name="VOFELO";
    public static bool IsEnabled()
    {
        using var key=Registry.CurrentUser.OpenSubKey(KeyPath);
        return key?.GetValue(Name) is string;
    }
    public static void SetEnabled(bool enabled)
    {
        using var key=Registry.CurrentUser.CreateSubKey(KeyPath);
        if(!enabled) { key.DeleteValue(Name,false); return; }
        var executable=Environment.ProcessPath ?? throw new InvalidOperationException(UiText.Get("无法获取程序路径。"));
        if(!Path.GetFileName(executable).Equals("VOFELO.exe",StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException(UiText.Get("请通过 VOFELO.exe 运行程序后配置开机启动。"));
        
        key.SetValue(Name,"\""+executable+"\"",RegistryValueKind.String);
    }
}
