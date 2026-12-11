using System;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using VOFELO;
using Forms = System.Windows.Forms;
using PixelPoint = System.Drawing.Point;
using PixelRect = System.Drawing.Rectangle;

internal static class ExtendedCaptureCheck
{
    [DllImport("user32.dll")] private static extern void mouse_event(uint flags,uint x,uint y,uint data,nuint extra);
    [DllImport("user32.dll")] private static extern bool SetPhysicalCursorPos(int x,int y);
    [DllImport("user32.dll")] private static extern nint SetThreadDpiAwarenessContext(nint value);

    internal static void Run()
    {
        _=SetThreadDpiAwarenessContext(new nint(-4));
        var monitors=Forms.Screen.AllScreens;
        var primary=monitors.Single(screen=>screen.Primary);
        var extended=monitors.FirstOrDefault(screen=>!screen.Primary)
            ?? throw new InvalidOperationException("This check requires an extended screen.");
        var desktop=Forms.SystemInformation.VirtualScreen;
        var image=CaptureWindow.Grab(desktop);
        var original=CaptureWindow.PhysicalCursorPosition;
        _=new Application {ShutdownMode=ShutdownMode.OnExplicitShutdown};
        var start=new PixelPoint(extended.Bounds.Left+80,extended.Bounds.Top+80);
        try
        {
            Check(new PixelPoint(start.X+96,start.Y+64));
            var across=new PixelPoint(primary.Bounds.Left+primary.Bounds.Width/2,primary.Bounds.Top+primary.Bounds.Height/2);
            if(across.X==start.X)across.X+=32;
            if(across.Y==start.Y)across.Y+=32;
            Check(across);
        }
        finally
        {
            SetPhysicalCursorPos(original.X,original.Y);
        }

        void Check(PixelPoint end)
        {
            SetPhysicalCursorPos(start.X,start.Y);
            var overlay=new CaptureWindow(desktop,extended,image,selectForOcr:true);
            BitmapSource? cropped=null;
            overlay.Recognized+=bitmap=>cropped=bitmap;
            try
            {
                overlay.Show();
                Pump(160);
                var canvas=overlay.SelectionCanvas;
                var origin=canvas.PointToScreen(new Point());
                var corner=canvas.PointToScreen(new Point(canvas.Width,canvas.Height));
                if(Math.Abs(origin.X-desktop.Left)>1 || Math.Abs(origin.Y-desktop.Top)>1 ||
                    Math.Abs(corner.X-desktop.Right)>1 || Math.Abs(corner.Y-desktop.Bottom)>1)
                    throw new InvalidOperationException($"Overlay covers {origin} to {corner}; expected {desktop}.");
                var frame=(System.Windows.Shapes.Rectangle)canvas.Children[0];
                var recommended=new Rect(Canvas.GetLeft(frame)+desktop.Left,Canvas.GetTop(frame)+desktop.Top,frame.Width,frame.Height);
                var screen=extended.Bounds;
                if(!new Rect(screen.X,screen.Y,screen.Width,screen.Height).Contains(recommended) ||
                    !recommended.Contains(new Point(start.X,start.Y)))
                    throw new InvalidOperationException($"Automatic selection {recommended} misses the pointer or leaves {screen}.");
                mouse_event(2,0,0,0,0);
                Pump(35);
                SetPhysicalCursorPos(end.X,end.Y);
                Pump(80);
                Console.WriteLine($"Drag {start} to {end}; pointer {CaptureWindow.PhysicalCursorPosition}, frame {frame.Width}x{frame.Height}.");
                mouse_event(4,0,0,0,0);
                Pump(160);
                int width=Math.Abs(end.X-start.X),height=Math.Abs(end.Y-start.Y);
                if(cropped==null || Math.Abs(cropped.PixelWidth-width)>1 || Math.Abs(cropped.PixelHeight-height)>1)
                    throw new InvalidOperationException($"Expected a {width}x{height} crop; got {cropped?.PixelWidth}x{cropped?.PixelHeight}.");
                Console.WriteLine($"PASS extended monitor recommendation and manual crop: {cropped.PixelWidth}x{cropped.PixelHeight}");
            }
            finally
            {
                mouse_event(4,0,0,0,0);
                if(overlay.IsLoaded)overlay.Close();
            }
        }
    }

    private static void Pump(int milliseconds)
    {
        var frame=new DispatcherFrame();
        var timer=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(milliseconds)};
        timer.Tick+=(_,_)=>{timer.Stop();frame.Continue=false;};
        timer.Start();
        Dispatcher.PushFrame(frame);
    }
}
