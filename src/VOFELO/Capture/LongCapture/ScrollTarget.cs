using System;
using System.Drawing;
using System.Runtime.InteropServices;

namespace VOFELO;

internal sealed class ScrollTarget
{
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] private static extern IntPtr GetAncestor(IntPtr window,uint flags);
    [DllImport("user32.dll")] private static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] private static extern uint SendInput(uint count,ref Input input,int size);
    [StructLayout(LayoutKind.Sequential)]
    private struct MouseInput { public int X,Y,Data; public uint Flags,Time; public UIntPtr ExtraInfo; }
    [StructLayout(LayoutKind.Sequential)]
    private struct Input { public uint Type; public MouseInput Mouse; }
    [DllImport("user32.dll",EntryPoint="PostMessageW")] private static extern bool PostMessage(IntPtr window,uint message,IntPtr wParam,IntPtr lParam);

    private readonly IntPtr rootWindow;
    private readonly Point point;
    private Point? previousCursor;

    private ScrollTarget(IntPtr rootWindow,Point point) { this.rootWindow=rootWindow; this.point=point; }

    internal static ScrollTarget? Find(Rectangle region,IntPtr panel,IntPtr outline,Point? preferred)
    {
        ScrollTarget? At(Point probe)
        {
            var root=GetAncestor(WindowFromPoint(probe),2);
            return root==IntPtr.Zero || root==panel || root==outline ? null : new ScrollTarget(root,probe);
        }
        if(preferred is Point p && region.Contains(p) && At(p) is ScrollTarget target)return target;
        foreach(int y in new[]{2,1,3})
            foreach(int x in new[]{2,1,3})
            {
                var point=new Point(region.Left+region.Width*x/4,region.Top+region.Height*y/4);
                if(At(point) is ScrollTarget candidate)return candidate;
            }
        return null;
    }

    internal void PrepareVertical()
    {
        previousCursor=System.Windows.Forms.Cursor.Position;
        SetForegroundWindow(rootWindow);
        System.Windows.Forms.Cursor.Position=point;
    }

    internal bool Scroll(ScrollAxis axis)
    {
        var window=WindowFromPoint(point);
        if(window==IntPtr.Zero || GetAncestor(window,2)!=rootWindow)return false;
        bool horizontal=axis==ScrollAxis.Horizontal;
        if(!horizontal)
        {
            if(System.Windows.Forms.Cursor.Position!=point || GetForegroundWindow()!=rootWindow)
                return PostMessage(window,0x020Au,new IntPtr(-120<<16),new IntPtr((point.X&0xffff) | (point.Y<<16)));
            var input=new Input { Mouse=new MouseInput { Data=-120, Flags=0x0800 } };
            return SendInput(1,ref input,Marshal.SizeOf<Input>())==1;
        }
        int coordinates=(point.X&0xffff) | (point.Y<<16);
        return PostMessage(window,0x020Eu,new IntPtr(120<<16),new IntPtr(coordinates));
    }

    internal void Release()
    {
        if(previousCursor is Point previous && System.Windows.Forms.Cursor.Position==point)
            System.Windows.Forms.Cursor.Position=previous;
    }
}
