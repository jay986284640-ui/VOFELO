using System;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using VOFELO;
internal static class Program
{
    [STAThread] static void Main()
    {
        void Check(bool condition,string label) { if(!condition)throw new Exception(label);Console.WriteLine("PASS "+label); }
        var leftMonitor=new Rect(0,180,1280,1024);
        var rightMonitor=new Rect(1280,0,1920,1080);
        var spanningWindow=new Rect(1100,250,500,300);
        Check(WindowRegions.Recommend(Array.Empty<Rect>(),new Point(100,400),leftMonitor)==leftMonitor,"empty desktop selects the pointer monitor");
        Check(WindowRegions.Recommend(new[]{new Rect(0,0,3200,1204)},new Point(1800,500),rightMonitor)==rightMonitor,"desktop shell window is limited to the pointer monitor");
        Check(WindowRegions.Recommend(new[]{leftMonitor,spanningWindow},new Point(1280,300),rightMonitor)==new Rect(1280,250,320,300),"spanning window is clipped at the monitor seam");
        var upperLeft=new Rect(-1600,-900,1600,900);
        var crossing=new Rect(-200,-100,500,300);
        Check(WindowRegions.Recommend(new[]{crossing},new Point(-1,-1),upperLeft)==new Rect(-200,-100,200,100),
            "last pixel on an upper-left display clips both axes");
        Check(WindowRegions.Recommend(new[]{upperLeft,crossing},new Point(0,0),new Rect(0,0,1920,1080))==new Rect(0,0,300,200),
            "first pixel across the seam ignores the previous display");
        var pixels=new byte[8*8*4];for(int i=0;i<64;i++) { pixels[i*4]=(byte)i;pixels[i*4+3]=255; }
        var source=BitmapSource.Create(8,8,96,96,PixelFormats.Bgra32,null,pixels,32);
        var cursor=new CaptureCursor { Image=BitmapSource.Create(1,1,96,96,PixelFormats.Bgra32,null,new byte[] { 0,0,255,255 },4),X=-98,Y=52 };
        var data=new CaptureData { Desktop=source,Cursor=cursor,ScreenX=-100,ScreenY=50,X=1,Y=1,Width=4,Height=4 };
        byte[] Read(BitmapSource value) { var bytes=new byte[64];value.CopyPixels(bytes,16,0);return bytes; }
        var clean=data.Render();Check(Read(clean)[0]==9,"crop uses physical pixel coordinates");
        data.X++;Check(Read(data.Render())[0]==10,"one-pixel selection move");data.X--;
        data.Show=true;var shown=Read(data.Render());Check(shown[22]==255,"cursor hotspot on negative-coordinate screen");
        data.Show=false;Check(Read(data.Render())[22]==0,"cursor toggle restores clean pixels");
        Check(clean.PixelWidth==4 && clean.PixelHeight==4,"output size preserved");
    }
}
