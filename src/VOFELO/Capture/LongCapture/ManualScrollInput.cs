using System;
using System.Drawing;
using System.Runtime.InteropServices;

namespace VOFELO;

// Detect the first manual scrolling gesture before inferring a direction from pixels.
internal sealed class ManualScrollInput : IDisposable
{
    private delegate IntPtr MouseHook(int code,IntPtr message,IntPtr data);
    [DllImport("user32.dll")] private static extern IntPtr SetWindowsHookExW(int kind,MouseHook callback,IntPtr module,uint thread);
    [DllImport("kernel32.dll")] private static extern IntPtr GetModuleHandleW(IntPtr name);
    [DllImport("user32.dll")] private static extern bool UnhookWindowsHookEx(IntPtr hook);
    [DllImport("user32.dll")] private static extern IntPtr CallNextHookEx(IntPtr hook,int code,IntPtr message,IntPtr data);
    [DllImport("user32.dll")] private static extern short GetAsyncKeyState(int key);
    private readonly MouseHook callback;
    private IntPtr hook;
    private bool started;
    private static readonly int[] scrollKeys={0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x28};

    internal ManualScrollInput(Rectangle region,Rectangle panel)
    {
        callback=(code,message,data)=>{
            if(code>=0 && message.ToInt32() is 0x020A or 0x020E or 0x0201 or 0x0207)
            {
                var point=Marshal.PtrToStructure<Point>(data);
                if(region.Contains(point) && !panel.Contains(point))started=true;
            }
            return CallNextHookEx(IntPtr.Zero,code,message,data);
        };
        hook=SetWindowsHookExW(14,callback,GetModuleHandleW(IntPtr.Zero),0);
    }

    internal bool Started => started || hook==IntPtr.Zero || Array.Exists(scrollKeys,key=>GetAsyncKeyState(key)<0);

    public void Dispose()
    {
        if(hook!=IntPtr.Zero)UnhookWindowsHookEx(hook);
        hook=IntPtr.Zero;
    }
}
