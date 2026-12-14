using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Windows.Interop;
using Forms = System.Windows.Forms;
using MediaColor = System.Windows.Media.Color;

namespace VOFELO;

internal sealed class ScreenColorPicker : Forms.Form
{
    private readonly Bitmap snapshot;
    private MediaColor? picked;
    private Rectangle badge;
    private Color hovered;
    private string badgeText = "";
    private const Forms.TextFormatFlags BadgeFlags = Forms.TextFormatFlags.VerticalCenter | Forms.TextFormatFlags.SingleLine;

    private ScreenColorPicker(Bitmap snapshot, Rectangle desktop)
    {
        this.snapshot=snapshot;
        AutoScaleMode=Forms.AutoScaleMode.None;
        FormBorderStyle=Forms.FormBorderStyle.None;
        StartPosition=Forms.FormStartPosition.Manual;
        ShowInTaskbar=false;
        TopMost=true;
        MaximumSize=desktop.Size;
        Bounds=desktop;
        DoubleBuffered=true;
        Cursor=Forms.Cursors.Cross;
        AccessibleName=UiText.Get("屏幕取色");
        Shown+=(_,_)=> { Bounds=desktop; Preview(PointToClient(Forms.Cursor.Position)); };
    }

    internal static MediaColor? Pick(System.Windows.Window owner)
    {
        var desktop=Forms.SystemInformation.VirtualScreen;
        using var image=new Bitmap(desktop.Width,desktop.Height,PixelFormat.Format32bppRgb);
        // Include layered windows such as pinned screenshots in the frozen sample.
        using(var screen=Graphics.FromHwnd(IntPtr.Zero))
        using(var graphics=Graphics.FromImage(image))
        {
            var source=screen.GetHdc();
            try
            {
                var target=graphics.GetHdc();
                try
                {
                    const uint sourceCopyWithLayeredWindows=0x00CC0020 | 0x40000000;
                    if(!BitBlt(target,0,0,image.Width,image.Height,source,desktop.Left,desktop.Top,sourceCopyWithLayeredWindows))
                        throw new Win32Exception(Marshal.GetLastWin32Error());
                }
                finally { graphics.ReleaseHdc(target); }
            }
            finally { screen.ReleaseHdc(source); }
        }
        using var picker=new ScreenColorPicker(image,desktop);
        picker.ShowDialog(new WindowHandle(new WindowInteropHelper(owner).Handle));
        return picker.picked;
    }

    private sealed record WindowHandle(IntPtr Handle) : Forms.IWin32Window;

    [DllImport("gdi32.dll",SetLastError=true)]
    private static extern bool BitBlt(IntPtr target,int x,int y,int width,int height,IntPtr source,int sourceX,int sourceY,uint operation);

    private void Preview(Point point)
    {
        if(!ClientRectangle.Contains(point) || point.X>=snapshot.Width || point.Y>=snapshot.Height)return;
        Invalidate(badge);
        hovered=snapshot.GetPixel(point.X,point.Y);
        var monitor=RectangleToClient(Forms.Screen.FromPoint(PointToScreen(point)).Bounds);
        badgeText = UiText.Format("{0}  单击取色 · Esc 取消", $"#{hovered.R:X2}{hovered.G:X2}{hovered.B:X2}");
        var size = Forms.TextRenderer.MeasureText(badgeText, Font, Size.Empty, BadgeFlags);
        int width = Math.Max(214, size.Width + 36);
        int height = Math.Max(32, size.Height + 8);
        int x=point.X+16+width<=monitor.Right?point.X+16:point.X-width-16;
        int y=point.Y+16+height<=monitor.Bottom?point.Y+16:point.Y-height-16;
        badge=new Rectangle(Math.Max(monitor.Left,x),Math.Max(monitor.Top,y),width,height);
        Invalidate(badge);
    }

    protected override void OnMouseMove(Forms.MouseEventArgs e)
    {
        base.OnMouseMove(e);
        Preview(e.Location);
    }

    protected override void OnPaint(Forms.PaintEventArgs e)
    {
        var clip=e.ClipRectangle;
        e.Graphics.DrawImage(snapshot,clip,clip,GraphicsUnit.Pixel);
        if(!badge.IntersectsWith(clip))return;
        e.Graphics.FillRectangle(Brushes.Black,badge);
        using var swatch=new SolidBrush(hovered);
        e.Graphics.FillRectangle(swatch,badge.X+7,badge.Y+7,18,18);
        e.Graphics.DrawRectangle(Pens.Gray,badge.X+7,badge.Y+7,18,18);
        var text=new Rectangle(badge.X+30,badge.Y,badge.Width-30,badge.Height);
        Forms.TextRenderer.DrawText(e.Graphics,badgeText,Font,text,Color.White,
            BadgeFlags);
    }

    protected override void OnMouseUp(Forms.MouseEventArgs e)
    {
        base.OnMouseUp(e);
        if(e.Button==Forms.MouseButtons.Right) { Close();return; }
        if(e.Button!=Forms.MouseButtons.Left || !new Rectangle(Point.Empty,snapshot.Size).Contains(e.Location))return;
        var color=snapshot.GetPixel(e.X,e.Y);
        picked=MediaColor.FromRgb(color.R,color.G,color.B);
        Close();
    }

    protected override bool ProcessCmdKey(ref Forms.Message msg,Forms.Keys keyData)
    {
        if(keyData!=Forms.Keys.Escape)return base.ProcessCmdKey(ref msg,keyData);
        Close();
        return true;
    }
}
