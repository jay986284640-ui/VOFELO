using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Forms=System.Windows.Forms;
namespace VOFELO;
internal sealed class CaptureCursor
{
    [StructLayout(LayoutKind.Sequential)] private struct Info { public int Size,Flags; public IntPtr Handle; public System.Drawing.Point Position; }
    [StructLayout(LayoutKind.Sequential)] private struct IconInfo { public bool Icon; public int X,Y; public IntPtr Mask,Color; }
    [DllImport("user32.dll")] private static extern bool GetCursorInfo(ref Info info);
    [DllImport("user32.dll")] private static extern IntPtr CopyIcon(IntPtr icon);
    [DllImport("user32.dll")] private static extern bool GetIconInfo(IntPtr icon,out IconInfo info);
    [DllImport("user32.dll")] private static extern bool DestroyIcon(IntPtr icon);
    [DllImport("gdi32.dll")] private static extern bool DeleteObject(IntPtr obj);
    public BitmapSource? Image; public int X,Y;
    public static CaptureCursor Take()
    {
        var result=new CaptureCursor(); var info=new Info { Size=Marshal.SizeOf<Info>() };
        if(!GetCursorInfo(ref info)||info.Flags!=1)return result;
        var icon=CopyIcon(info.Handle); if(icon==IntPtr.Zero)return result;
        try { if(!GetIconInfo(icon,out var details))return result;
            try { using var image=System.Drawing.Icon.FromHandle(icon).ToBitmap(); var bitmap=image.GetHbitmap();
                try { result.Image=System.Windows.Interop.Imaging.CreateBitmapSourceFromHBitmap(bitmap,IntPtr.Zero,Int32Rect.Empty,BitmapSizeOptions.FromEmptyOptions());result.Image.Freeze(); }
                finally { DeleteObject(bitmap); }
                result.X=info.Position.X-details.X;result.Y=info.Position.Y-details.Y;
            } finally { if(details.Mask!=IntPtr.Zero)DeleteObject(details.Mask);if(details.Color!=IntPtr.Zero)DeleteObject(details.Color); }
        } finally { DestroyIcon(icon); } return result;
    }
    public BitmapSource Compose(BitmapSource source,int x,int y)
    {
        if(Image==null)return source;
        var visual=new DrawingVisual(); using(var dc=visual.RenderOpen()) { dc.DrawImage(source,new Rect(0,0,source.PixelWidth,source.PixelHeight));dc.DrawImage(Image,new Rect(X-x,Y-y,Image.PixelWidth,Image.PixelHeight)); }
        var bitmap=new RenderTargetBitmap(source.PixelWidth,source.PixelHeight,96,96,PixelFormats.Pbgra32);bitmap.Render(visual);bitmap.Freeze();return bitmap;
    }
}
internal static class CaptureKeys
{
    public static Grid Tip()
    {
        var panel=new Grid { Margin=new Thickness(18,10,18,10),HorizontalAlignment=HorizontalAlignment.Left,Background=Brushes.Transparent,IsHitTestVisible=false,Effect=new System.Windows.Media.Effects.DropShadowEffect {Color=Colors.Black,BlurRadius=3,ShadowDepth=1,Opacity=0.8} };
        panel.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(160)});panel.ColumnDefinitions.Add(new ColumnDefinition {Width=GridLength.Auto});
        var rows=new[] { (new[] {"W","A","S","D"},UiText.Get("移 动 鼠 标")),(new[] {"↑","↓","←","→"},UiText.Get("移 动 选 区")),(new[] {",","."},UiText.Get("上 一 张 / 下 一 张 历 史")),(new[] {"`"},UiText.Get("显 示 / 隐 藏 捕 获 鼠 标")) };
        for(int row=0;row<rows.Length;row++)
        {
            panel.RowDefinitions.Add(new RowDefinition {Height=new GridLength(42)});
            var keys=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right,VerticalAlignment=VerticalAlignment.Center};
            foreach(var key in rows[row].Item1)
            {
                keys.Children.Add(Keycap(key));
            }
            var description=Description(rows[row].Item2);
            Grid.SetRow(keys,row);Grid.SetRow(description,row);Grid.SetColumn(description,1);panel.Children.Add(keys);panel.Children.Add(description);
        }
        return panel;
    }
    private static Border Keycap(string key)=>new()
    {
        Width=32,Height=30,Margin=new Thickness(0,0,6,0),CornerRadius=new CornerRadius(4),
        BorderBrush=Brushes.WhiteSmoke,BorderThickness=new Thickness(1,1,1,2),
        Background=new SolidColorBrush(Color.FromArgb(65,45,45,45)),
        Child=new AnnotationText {Text=key,HasOutline=true,FontFamily=new FontFamily("Segoe UI"),FontSize=16,
            FontWeight=FontWeights.SemiBold,Foreground=Brushes.White,Focusable=false,
            HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center}
    };
    internal static AnnotationText Description(string text)=>new()
    {
        Text=text,HasOutline=true,FontSize=18,FontFamily=new FontFamily("KaiTi, STKaiti, Microsoft YaHei UI"),
        FontWeight=FontWeights.Medium,Foreground=Brushes.White,Focusable=false,Margin=new Thickness(8,0,0,0),
        VerticalAlignment=VerticalAlignment.Center,HorizontalAlignment=HorizontalAlignment.Left
    };
    internal static Grid AddModeHints(Grid tip)
    {
        const int index=3;
        tip.RowDefinitions.Insert(index,new RowDefinition {Height=GridLength.Auto});
        foreach(UIElement child in tip.Children)
            if(Grid.GetRow(child)>=index)Grid.SetRow(child,Grid.GetRow(child)+1);
        var row=new Grid {Height=42};
        row.ColumnDefinitions.Add(new ColumnDefinition {Width=tip.ColumnDefinitions[0].Width});
        row.ColumnDefinitions.Add(new ColumnDefinition {Width=GridLength.Auto});
        var keys=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right,VerticalAlignment=VerticalAlignment.Center};
        keys.Children.Add(Keycap("L"));
        keys.Children.Add(Keycap("G"));
        row.Children.Add(keys);
        var label=Description(UiText.Get("截长图/录制"));
        Grid.SetColumn(label,1);
        row.Children.Add(label);
        Grid.SetRow(row,index);
        Grid.SetColumnSpan(row,2);
        tip.Children.Add(row);
        return row;
    }
    public static bool Typing()=>Keyboard.FocusedElement is System.Windows.Controls.Primitives.TextBoxBase || Keyboard.FocusedElement is ComboBox || Keyboard.FocusedElement is PasswordBox;

    public static bool MoveMouse(Key key)
    {
        int x=key==Key.A?-1:key==Key.D?1:0,y=key==Key.W?-1:key==Key.S?1:0;
        if(x==0&&y==0)return false; var p=Forms.Cursor.Position;var bounds=Forms.Screen.FromPoint(p).Bounds;
        Forms.Cursor.Position=new System.Drawing.Point(Math.Clamp(p.X+x,bounds.Left,bounds.Right-1),Math.Clamp(p.Y+y,bounds.Top,bounds.Bottom-1));return true;
    }
}
internal sealed class CaptureData
{
    internal static readonly System.Runtime.CompilerServices.ConditionalWeakTable<BitmapSource,CaptureData> Items=new();
    public BitmapSource Desktop=null!; public CaptureCursor Cursor=null!; public int X,Y,ScreenX,ScreenY,Width,Height;public bool Show;
    public BitmapSource Render()
    {
        var crop=new CroppedBitmap(Desktop,new Int32Rect(X,Y,Width,Height));crop.Freeze();return Show?Cursor.Compose(crop,ScreenX+X,ScreenY+Y):crop;
    }
}
