using System;
using System.Windows;
namespace VOFELO;
internal static class SelectionGeometry
{
    internal static Point[] Handles(Rect r)=>new[] {r.TopLeft,new Point(r.X+r.Width/2,r.Top),r.TopRight,new Point(r.Right,r.Y+r.Height/2),r.BottomRight,new Point(r.X+r.Width/2,r.Bottom),r.BottomLeft,new Point(r.Left,r.Y+r.Height/2)};
    internal static Int32Rect Resize(Int32Rect r,int handle,int dx,int dy,int width,int height)
    {
        int left=r.X,top=r.Y,right=r.X+r.Width,bottom=r.Y+r.Height;
        if(handle is 0 or 6 or 7)left=Math.Clamp(left+dx,0,right-2);
        if(handle is 0 or 1 or 2)top=Math.Clamp(top+dy,0,bottom-2);
        if(handle is 2 or 3 or 4)right=Math.Clamp(right+dx,left+2,width);
        if(handle is 4 or 5 or 6)bottom=Math.Clamp(bottom+dy,top+2,height);
        return new Int32Rect(left,top,right-left,bottom-top);
    }
}
