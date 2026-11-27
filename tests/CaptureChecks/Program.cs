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
