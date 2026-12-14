using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;

namespace VOFELO;

internal sealed class RegionRecorder
{
    [DllImport("user32.dll")] private static extern nint GetDC(nint window);
    [DllImport("user32.dll")] private static extern int ReleaseDC(nint window,nint dc);
    [DllImport("gdi32.dll",SetLastError=true)] private static extern bool BitBlt(nint dest,int x,int y,int w,int h,nint source,int sx,int sy,uint operation);
    [DllImport("user32.dll")] private static extern bool GetCursorInfo(ref CursorInfo cursor);
    [DllImport("user32.dll")] private static extern bool DrawIconEx(nint dc,int x,int y,nint icon,int w,int h,uint step,nint brush,uint flags);
    [DllImport("user32.dll")] private static extern bool GetIconInfo(nint icon,out IconInfo info);
    [DllImport("gdi32.dll")] private static extern bool DeleteObject(nint obj);
    [StructLayout(LayoutKind.Sequential)] private struct IconInfo { public int IsIcon,HotX,HotY;public nint Mask,Color; }
    [StructLayout(LayoutKind.Sequential)] private struct CursorInfo { public int Size,Flags;public nint Handle;public Point Position; }
    private readonly object gate=new();
    private readonly Stopwatch clock=new();
    private bool stopped,paused;
    private readonly Rectangle region;
    private readonly int fps;
    private readonly bool gif,cursor;
    private readonly string path;
    private nint cursorHandle;
    private Point hotspot;
    internal TimeSpan Limit { get; }
    internal TimeSpan Elapsed { get { lock(gate)return TimeSpan.FromTicks(Math.Min(clock.Elapsed.Ticks,Limit.Ticks)); } }
    internal RegionRecorder(Rectangle region,string path,bool gif,int fps,bool cursor)
    {
        if(fps is <1 or >60 || region.Width<2 || region.Height<2)throw new ArgumentOutOfRangeException();
        this.region=region;this.path=path;this.gif=gif;this.fps=fps;this.cursor=cursor;
        Limit=TimeSpan.FromSeconds(gif?60:300);
    }
    internal void Pause(bool value)
    {
        lock(gate)
        {
            if(stopped)return;
            paused=value;
            if(value)clock.Stop();else clock.Start();
            Monitor.PulseAll(gate);
        }
    }
    internal void Stop()
    {
        lock(gate){stopped=true;clock.Stop();Monitor.PulseAll(gate);}
    }
    internal Task RunAsync()=>Task.Run(Record);
    private void Capture(Bitmap bitmap)
    {
        using var graphics=Graphics.FromImage(bitmap);
        var target=graphics.GetHdc();var desktop=GetDC(0);
        try
        {
            if(!BitBlt(target,0,0,bitmap.Width,bitmap.Height,desktop,region.X,region.Y,0x40CC0020))
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            if(cursor)
            {
                var info=new CursorInfo { Size=Marshal.SizeOf<CursorInfo>() };
                if(GetCursorInfo(ref info) && info.Flags==1 && region.Contains(info.Position))
                {
                    if(cursorHandle!=info.Handle && GetIconInfo(info.Handle,out var icon))
                    {
                        hotspot=new Point(icon.HotX,icon.HotY);cursorHandle=info.Handle;
                        if(icon.Mask!=0)DeleteObject(icon.Mask);
                        if(icon.Color!=0)DeleteObject(icon.Color);
                    }
                    DrawIconEx(target,info.Position.X-region.X-hotspot.X,info.Position.Y-region.Y-hotspot.Y,info.Handle,0,0,0,0,3);
                }
            }
        }
        finally { ReleaseDC(0,desktop);graphics.ReleaseHdc(target); }
    }
    private void Record()
    {
        var directory=Path.GetDirectoryName(Path.GetFullPath(path))!;
        var temp=Path.Combine(directory,$".vofelo-{Guid.NewGuid():N}"+(gif?".gif":".mp4"));
        bool finalized=false;
        try
        {
            double scale=Math.Min(1,Math.Min(1920d/Math.Max(region.Width,region.Height),1080d/Math.Min(region.Width,region.Height)));
            int Dimension(int size)=>gif?Math.Max(1,(int)Math.Round(size*scale)):Math.Max(2,(int)(size*scale)/2*2);
            int width=Dimension(region.Width),height=Dimension(region.Height);
            using(var source=new Bitmap(region.Width,region.Height,PixelFormat.Format32bppRgb))
            using(var pending=new Bitmap(width,height,PixelFormat.Format32bppRgb))
            using(var scaled=Graphics.FromImage(pending))
            using(var mp4=gif?null:new Mp4Writer(temp,width,height,fps))
            using(var animation=gif?new GifWriter(temp,width,height):null)
            {
                void Write(long t,long duration)
                {
                    if(animation!=null)animation.Write(pending,t,duration);
                    else mp4!.Write(pending,t,duration);
                }
                Capture(source);scaled.DrawImage(source,new Rectangle(0,0,width,height));scaled.Flush();
                long previous=0,interval=TimeSpan.TicksPerSecond/fps;
                lock(gate){if(!stopped && !paused)clock.Start();}
                while(true)
                {
                    long time;
                    lock(gate)
                    {
                        time=Math.Min(clock.Elapsed.Ticks,Limit.Ticks);
                        if(stopped || time>=Limit.Ticks)break;
                        if(paused){Monitor.Wait(gate);continue;}
                        long remaining=previous+interval-time;
                        if(remaining>0){Monitor.Wait(gate,Math.Max(1,(int)(remaining/TimeSpan.TicksPerMillisecond)));continue;}
                    }
                    Capture(source);
                    Write(previous,time-previous);
                    scaled.DrawImage(source,new Rectangle(0,0,width,height));scaled.Flush();
                    previous=time;
                }
                Write(previous,Math.Max(1,Elapsed.Ticks-previous));
            }
            finalized=true;
            try { File.Move(temp,path,true); }
            catch(Exception ex) when(ex is IOException or UnauthorizedAccessException)
            {throw new IOException(UiText.Format("录制已完成，无法替换目标文件。成片保存在 {0}", temp),ex);}
        }
        finally
        {
            Stop();
            if(!finalized && File.Exists(temp))File.Delete(temp);
        }
    }
}
