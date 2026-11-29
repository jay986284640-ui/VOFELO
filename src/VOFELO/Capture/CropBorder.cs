using System;
using System.Windows;
using System.Windows.Media;

namespace VOFELO;

internal sealed class CropBorder : FrameworkElement
{
    internal static Brush Accent=>Brushes.DarkOrange;
    private static readonly Brush Shade=new SolidColorBrush(Color.FromArgb(150,92,92,92));
    internal Int32Rect Bounds { get; set; }

    internal CropBorder(int width,int height)
    {
        Width=width; Height=height;
        Bounds=new Int32Rect(0,0,width,height);
        IsHitTestVisible=false;
        ClipToBounds=true;
    }

    // Keep the border and its grab area usable on a scaled pin or long screenshot.
    private double DisplayUnit()
    {
        if(PresentationSource.FromVisual(this)?.RootVisual is not Visual root)return 1;
        var transform=TransformToAncestor(root);
        double scale=(transform.Transform(new Point(1,0))-transform.Transform(new Point())).Length;
        return scale>0 ? 1/scale : 1;
    }

    internal int HitEdge(Point p)
    {
        double x=Bounds.X,y=Bounds.Y,right=x+Bounds.Width,bottom=y+Bounds.Height;
        double reach=7*DisplayUnit();
        if(p.X<x-reach || p.X>right+reach || p.Y<y-reach || p.Y>bottom+reach)return -1;
        double hitX=Math.Min(reach,Bounds.Width/2d),hitY=Math.Min(reach,Bounds.Height/2d);
        bool left=Math.Abs(p.X-x)<=hitX,end=Math.Abs(p.X-right)<=hitX;
        bool top=Math.Abs(p.Y-y)<=hitY,foot=Math.Abs(p.Y-bottom)<=hitY;
        if(top)return left?0:end?2:1;
        if(foot)return left?6:end?4:5;
        return left?7:end?3:-1;
    }

    protected override void OnRender(DrawingContext dc)
    {
        double unit=DisplayUnit();
        var box=new Rect(Bounds.X,Bounds.Y,Bounds.Width,Bounds.Height);
        var mask=new GeometryGroup {FillRule=FillRule.EvenOdd};
        mask.Children.Add(new RectangleGeometry(new Rect(RenderSize)));
        mask.Children.Add(new RectangleGeometry(box));
        dc.DrawGeometry(Shade,null,mask);
        // Leave room for the blue selection outline when the two bounds coincide.
        double inset=Math.Min(3*unit,Math.Min(box.Width,box.Height)/4);
        box.Inflate(-inset,-inset);
        dc.DrawRectangle(null,new Pen(Accent,Math.Min(2*unit,2*inset)),box);
        double size=Math.Min(7*unit,Math.Min(box.Width,box.Height));
        foreach(var p in SelectionGeometry.Handles(box))
        {
            double x=Math.Clamp(p.X-size/2,box.Left,Math.Max(box.Left,box.Right-size));
            double y=Math.Clamp(p.Y-size/2,box.Top,Math.Max(box.Top,box.Bottom-size));
            dc.DrawRectangle(Accent,new Pen(Brushes.White,unit),new Rect(x,y,size,size));
        }
    }
}
