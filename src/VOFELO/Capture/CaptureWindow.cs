using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using Forms = System.Windows.Forms;

namespace VOFELO;
public sealed class CaptureWindow : Window
{
    [System.Runtime.InteropServices.DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr handle,IntPtr after,int x,int y,int width,int height,uint flags);
    private readonly Canvas canvas = new();
    private readonly Rectangle selection = new() { Stroke = Brushes.DodgerBlue, StrokeThickness = 2, Fill = Brushes.Transparent, IsHitTestVisible=false, SnapsToDevicePixels=true };
    private Point start;
    private readonly BitmapSource desktop;
    private readonly double scaleX, scaleY;
    public event Action<BitmapSource>? Captured;
    public event Action<BitmapSource>? Copied;
    public event Action<BitmapSource>? Recognized;
    public CaptureWindow(System.Drawing.Rectangle virtualBounds, Forms.Screen dpiScreen, BitmapSource screenshot, System.Collections.Generic.IReadOnlyList<BitmapSource>? history=null)
    {
        var cursorLayer=CaptureCursor.Take(); bool showCursor=false;
        var cursorPreview=new Image { Source=cursorLayer.Image,IsHitTestVisible=false,Visibility=Visibility.Collapsed };
        desktop = screenshot; var dpi = GetDpi(dpiScreen); scaleX = dpi / 96d; scaleY = scaleX;
        Left = virtualBounds.Left / scaleX; Top = virtualBounds.Top / scaleY; Width = virtualBounds.Width / scaleX; Height = virtualBounds.Height / scaleY;
        WindowStyle = WindowStyle.None; ResizeMode = ResizeMode.NoResize; Topmost = true; ShowInTaskbar = false; Cursor = Cursors.Cross;
        SourceInitialized+=(_,_)=>SetWindowPos(new System.Windows.Interop.WindowInteropHelper(this).Handle,new IntPtr(-1),virtualBounds.Left,virtualBounds.Top,virtualBounds.Width,virtualBounds.Height,0x0040);
        canvas.Background = new ImageBrush(desktop) { Stretch = Stretch.Fill }; Content = canvas; canvas.Children.Add(selection);
        Panel.SetZIndex(selection,10);
        var outsideMask=new System.Windows.Shapes.Path { Fill=new SolidColorBrush(Color.FromArgb(105,0,0,0)),IsHitTestVisible=false };
        Panel.SetZIndex(outsideMask,1);canvas.Children.Add(outsideMask);
        bool showResizeHandles=false;var resizeHandles=new Rectangle[8];
        for(int i=0;i<8;i++) {var handle=new Rectangle {Width=8,Height=8,Fill=Brushes.White,Stroke=Brushes.DodgerBlue,StrokeThickness=1,IsHitTestVisible=false,Visibility=Visibility.Collapsed};resizeHandles[i]=handle;canvas.Children.Add(handle);Panel.SetZIndex(handle,12);}
        Rect lastSelection=Rect.Empty;
        void UpdateSelectionFrame()
        {
            double left=Canvas.GetLeft(selection),top=Canvas.GetTop(selection);
            if(double.IsNaN(left)||double.IsNaN(top))return;
            var bounds=new Rect(left,top,selection.Width,selection.Height);
            if(bounds==lastSelection)return;lastSelection=bounds;
            var centers=SelectionGeometry.Handles(bounds);for(int i=0;i<8;i++) {Canvas.SetLeft(resizeHandles[i],centers[i].X-4);Canvas.SetTop(resizeHandles[i],centers[i].Y-4);resizeHandles[i].Visibility=showResizeHandles?Visibility.Visible:Visibility.Collapsed;}
            outsideMask.Data=new CombinedGeometry(GeometryCombineMode.Exclude,new RectangleGeometry(new Rect(0,0,Width,Height)),new RectangleGeometry(bounds));
        }
        canvas.LayoutUpdated+=(_,_)=>UpdateSelectionFrame();        canvas.Children.Add(cursorPreview); Canvas.SetLeft(cursorPreview,(cursorLayer.X-virtualBounds.Left)/scaleX); Canvas.SetTop(cursorPreview,(cursorLayer.Y-virtualBounds.Top)/scaleY); if(cursorLayer.Image!=null) { cursorPreview.Width=cursorLayer.Image.PixelWidth/scaleX;cursorPreview.Height=cursorLayer.Image.PixelHeight/scaleY; }
        var tip=CaptureKeys.Tip(); canvas.Children.Add(tip); Panel.SetZIndex(tip,100);
        void PlaceTip()
        {
            var working=dpiScreen.WorkingArea;
            double left=Math.Max(0,(working.Left-virtualBounds.Left)/scaleX);
            double top=Math.Max(0,(working.Top-virtualBounds.Top)/scaleY);
            double right=Math.Min(Width,(working.Right-virtualBounds.Left)/scaleX);
            double bottom=Math.Min(Height,(working.Bottom-virtualBounds.Top)/scaleY);
            tip.MaxWidth=Math.Max(1,right-left-16);
            tip.Measure(new Size(tip.MaxWidth,double.PositiveInfinity));
            Canvas.SetLeft(tip,left+8);
            Canvas.SetTop(tip,Math.Max(top,bottom-tip.DesiredSize.Height-8));
        }
        tip.SizeChanged+=(_,_)=>PlaceTip();
        SizeChanged+=(_,_)=>PlaceTip();
        PlaceTip();

        int liveIndex=history?.Count ?? 0;
        int index=liveIndex;
        var pages=new System.Collections.Generic.Dictionary<int,EditPage>();
        EditPage? page=null;
        bool selecting=false,dragged=false,moving=false;
        int resizeHandle=-1;
        Int32Rect originalCrop=default;
        Point pointerStart=default;
        Rect originalBounds=Rect.Empty;
        var windows=WindowRegions.Snapshot(virtualBounds,scaleX);

        Rect Frame()=>new(Canvas.GetLeft(selection),Canvas.GetTop(selection),selection.Width,selection.Height);
        void Place(Rect bounds)
        {
            Canvas.SetLeft(selection,bounds.Left);
            Canvas.SetTop(selection,bounds.Top);
            selection.Width=bounds.Width;
            selection.Height=bounds.Height;
            UpdateSelectionFrame();
            if(page==null)return;
            page.Bounds=bounds;
            Canvas.SetLeft(page.Surface,bounds.Left);
            Canvas.SetTop(page.Surface,bounds.Top);
            page.Surface.Width=bounds.Width;
            page.Surface.Height=bounds.Height;
            var bar=page.Toolbar;
            bar.Measure(new Size(double.PositiveInfinity,double.PositiveInfinity));
            double screenLeft=0,screenTop=0,screenRight=Width,screenBottom=Height,bestArea=-1;
            double selectionLeft=virtualBounds.Left+bounds.Left*scaleX,selectionTop=virtualBounds.Top+bounds.Top*scaleY;
            double selectionRight=selectionLeft+bounds.Width*scaleX,selectionBottom=selectionTop+bounds.Height*scaleY;
            foreach(var monitor in Forms.Screen.AllScreens)
            {
                var work=monitor.WorkingArea;
                double left=Math.Max(selectionLeft,work.Left),top=Math.Max(selectionTop,work.Top),right=Math.Min(selectionRight,work.Right),bottom=Math.Min(selectionBottom,work.Bottom);
                double area=Math.Max(0,right-left)*Math.Max(0,bottom-top);
                if(area<=bestArea)continue;
                bestArea=area;
                screenLeft=(work.Left-virtualBounds.Left)/scaleX;screenTop=(work.Top-virtualBounds.Top)/scaleY;
                screenRight=(work.Right-virtualBounds.Left)/scaleX;screenBottom=(work.Bottom-virtualBounds.Top)/scaleY;
            }
            double x=Math.Clamp(bounds.Left,screenLeft,Math.Max(screenLeft,screenRight-bar.DesiredSize.Width));
            double y=bounds.Bottom+8;
            if(y+bar.DesiredSize.Height>screenBottom)y=bounds.Top-bar.DesiredSize.Height-8;
            y=Math.Clamp(y,screenTop,Math.Max(screenTop,screenBottom-bar.DesiredSize.Height));
            Canvas.SetLeft(bar,x);
            Canvas.SetTop(bar,y);
            page.Editor.RefreshToolSettingsPosition();
        }
        void Recommend(Point point)
        {
            foreach(var region in windows)
                if(region.Contains(point)) { Place(region);return; }
            Place(new Rect(0,0,Width,Height));
        }
        Rect HistoricalBounds(BitmapSource image)
        {
            double width=image.PixelWidth/scaleX,height=image.PixelHeight/scaleY;
            if(CaptureData.Items.TryGetValue(image,out var data))
            {
            var recorded=new Rect((data.ScreenX+data.X-virtualBounds.Left)/scaleX,
                    (data.ScreenY+data.Y-virtualBounds.Top)/scaleY,width,height);
                if(recorded.IntersectsWith(new Rect(0,0,Width,Height)))return recorded;
            }
            return new Rect((Width-width)/2,(Height-height)/2,width,height);
        }
        BitmapSource? CropDesktop()
        {
            var bounds=Frame();
            int x=Math.Clamp((int)(bounds.X*scaleX),0,desktop.PixelWidth-1);
            int y=Math.Clamp((int)(bounds.Y*scaleY),0,desktop.PixelHeight-1);
            int w=Math.Min((int)(bounds.Width*scaleX),desktop.PixelWidth-x);
            int h=Math.Min((int)(bounds.Height*scaleY),desktop.PixelHeight-y);
            if(w<2 || h<2)return null;
            var data=new CaptureData { Desktop=desktop,Cursor=cursorLayer,X=x,Y=y,ScreenX=virtualBounds.Left,ScreenY=virtualBounds.Top,Width=w,Height=h,Show=showCursor };
            var image=data.Render();
            CaptureData.Items.Add(image,data);
            return image;
        }
        EditPage CreatePage(BitmapSource image,Rect bounds,bool live)
        {
            var editor=new EditorWindow(image,bitmap=>Copied?.Invoke(bitmap),bitmap=> { Recognized?.Invoke(bitmap);Close(); });
            var surface=new Viewbox { Child=editor.DetachSurface(),Stretch=Stretch.Fill,ClipToBounds=!live };
            double availableWidth=Width-24;
            foreach(var monitor in Forms.Screen.AllScreens)availableWidth=Math.Min(availableWidth,monitor.WorkingArea.Width/scaleX-16);
            var toolbar=PinnedChrome.CreateEditorToolbar(editor.InlineBar,Math.Max(240,availableWidth));
            var result=new EditPage(editor,surface,toolbar,bounds);
            editor.InlineClose=Close;
            editor.InlinePinBounds=()=>new Rect(surface.PointToScreen(new Point()),surface.PointToScreen(new Point(surface.ActualWidth,surface.ActualHeight)));
            if(live)
            {
                editor.InlineBoundsChanged=crop=>Place(new Rect(crop.X/scaleX,crop.Y/scaleY,crop.Width/scaleX,crop.Height/scaleY));
            }
            else
            {
                var toggle=new MenuItem { Header="显示编辑操作栏",IsCheckable=true,IsChecked=true,Icon=Icons.Glyph("edit",16) };
                toggle.Click+=(_,_)=> {
                    toolbar.Visibility=toggle.IsChecked?Visibility.Visible:Visibility.Collapsed;
                    if(!toggle.IsChecked)editor.HideToolSettings();
                    Place(result.Bounds);
                };
                surface.ContextMenu=new ContextMenu();
                surface.ContextMenu.Items.Add(toggle);
                surface.ContextMenu.Opened+=(_,_)=>toggle.IsChecked=toolbar.IsVisible;
            }
            return result;
        }
        void ShowPage(EditPage next)
        {
            page=next;
            showResizeHandles=index==liveIndex;
            canvas.Children.Add(next.Surface);
            Panel.SetZIndex(next.Surface,5);
            canvas.Children.Add(next.Toolbar);
            Panel.SetZIndex(next.Toolbar,20);
            next.Toolbar.Visibility=Visibility.Visible;
            lastSelection=Rect.Empty;
            Cursor=Cursors.Arrow;
            Place(next.Bounds);
            Focus();
        }
        void Browse(int direction)
        {
            int next=index+direction;
            if(next<0 || next>liveIndex || Mouse.Captured!=null)return;
            if(page!=null)
            {
                page.Editor.HideToolSettings();
                canvas.Children.Remove(page.Toolbar);
                canvas.Children.Remove(page.Surface);
                page=null;
            }
            index=next;
            cursorPreview.Visibility=index==liveIndex && showCursor?Visibility.Visible:Visibility.Collapsed;
            if(!pages.TryGetValue(index,out var nextPage))
            {
                if(index==liveIndex)
                {
                    showResizeHandles=false;
                    lastSelection=Rect.Empty;
                    Cursor=Cursors.Cross;
                    Recommend(Mouse.GetPosition(canvas));
                    Focus();
                    return;
                }
                var image=history![index];
                pages[index]=nextPage=CreatePage(image,HistoricalBounds(image),false);
            }
            ShowPage(nextPage);
        }
        int HitResize(Point point)
        {
            if(!showResizeHandles)return -1;
            var handles=SelectionGeometry.Handles(Frame());
            for(int i=0;i<handles.Length;i++)
                if(Math.Abs(point.X-handles[i].X)<=7 && Math.Abs(point.Y-handles[i].Y)<=7)return i;
            return -1;
        }
        void MoveHistory(double x,double y)
        {
            var bounds=Frame();
            bounds.X=Math.Clamp(x,Math.Min(0,Width-bounds.Width),Math.Max(0,Width-bounds.Width));
            bounds.Y=Math.Clamp(y,Math.Min(0,Height-bounds.Height),Math.Max(0,Height-bounds.Height));
            Place(bounds);
        }
        Loaded+=(_,_)=>Recommend(Mouse.GetPosition(canvas));
        Closed+=(_,_)=> {
            foreach(var entry in pages.Values) { entry.Editor.HideToolSettings();entry.Editor.Close(); }
        };
        canvas.PreviewMouseLeftButtonDown+=(_,e)=>
        {
            var pointer=e.GetPosition(canvas);
            if(page!=null)
            {
                if(page.Toolbar.IsMouseOver)return;
                resizeHandle=HitResize(pointer);
                if(resizeHandle<0)
                {
                    if(page.Editor.HandleOutsideAnnotation(e)) { e.Handled=true;return; }
                    if(page.Editor.HitsAnnotation(e))return;
                    var frame=Frame();
                    var edge=frame;
                    edge.Inflate(6,6);
                    var inside=frame;
                    inside.Inflate(-Math.Min(6,frame.Width/3),-Math.Min(6,frame.Height/3));
                    bool onEdge=edge.Contains(pointer) && !inside.Contains(pointer);
                    moving=onEdge || (!page.Editor.DrawingToolSelected && frame.Contains(pointer));
                    if(!moving)return;
                }
                originalBounds=Frame();
                originalCrop=new Int32Rect((int)Math.Round(originalBounds.X*scaleX),(int)Math.Round(originalBounds.Y*scaleY),
                    (int)Math.Round(originalBounds.Width*scaleX),(int)Math.Round(originalBounds.Height*scaleY));
            }
            else
            {
                selecting=true;
                dragged=false;
                start=pointer;
            }
            pointerStart=pointer;
            canvas.CaptureMouse();
            e.Handled=true;
        };
        canvas.MouseMove+=(_,e)=>
        {
            var p=e.GetPosition(canvas);
            var delta=p-pointerStart;
            if(moving && page!=null)
            {
                double x=originalBounds.X+delta.X,y=originalBounds.Y+delta.Y;
                if(index==liveIndex)page.Editor.MoveRegionTo((int)Math.Round(x*scaleX),(int)Math.Round(y*scaleY));
                else MoveHistory(x,y);
                return;
            }
            if(resizeHandle>=0 && page!=null)
            {
                page.Editor.UpdateCaptureBounds(SelectionGeometry.Resize(originalCrop,resizeHandle,(int)Math.Round(delta.X*scaleX),(int)Math.Round(delta.Y*scaleY),desktop.PixelWidth,desktop.PixelHeight));
                return;
            }
            if(!selecting)
            {
                if(page==null)Recommend(p);
                else Cursor=HitResize(p) switch {0 or 4=>Cursors.SizeNWSE,2 or 6=>Cursors.SizeNESW,1 or 5=>Cursors.SizeNS,3 or 7=>Cursors.SizeWE,_=>Cursors.Arrow};
                return;
            }
            if(!dragged && Math.Abs(delta.X)<SystemParameters.MinimumHorizontalDragDistance && Math.Abs(delta.Y)<SystemParameters.MinimumVerticalDragDistance)return;
            dragged=true;
            Place(new Rect(start,new Point(Math.Clamp(p.X,0,Width),Math.Clamp(p.Y,0,Height))));
        };
        canvas.MouseLeftButtonUp+=(_,_)=> {
            if(!canvas.IsMouseCaptured)return;
            canvas.ReleaseMouseCapture();
            moving=false;
            resizeHandle=-1;
            if(!selecting)return;
            selecting=false;
            var image=CropDesktop();
            if(image==null) { Recommend(Mouse.GetPosition(canvas));return; }
            var selected=CreatePage(image,HistoricalBounds(image),true);
            pages[liveIndex]=selected;
            ShowPage(selected);
        };
        MouseRightButtonUp+=(_,_)=> { if(index==liveIndex)Close(); };
        KeyDown+=(_,e)=>
        {
            if(CaptureKeys.Typing())return;
            if(Keyboard.Modifiers==ModifierKeys.None && (e.Key==Key.OemComma || e.Key==Key.OemPeriod))
            {
                Browse(e.Key==Key.OemComma?-1:1);
                e.Handled=true;
                return;
            }
            if(index!=liveIndex && Keyboard.Modifiers==ModifierKeys.None && e.Key is Key.Left or Key.Right or Key.Up or Key.Down)
            {
                var bounds=Frame();
                MoveHistory(bounds.X+(e.Key==Key.Left?-1:e.Key==Key.Right?1:0)/scaleX,
                    bounds.Y+(e.Key==Key.Up?-1:e.Key==Key.Down?1:0)/scaleY);
                e.Handled=true;
                return;
            }
            bool copy=e.Key==Key.C && Keyboard.Modifiers==ModifierKeys.Control;
            if(copy || e.Key==Key.Enter)
            {
                var image=page?.Editor.Export() ?? CropDesktop();
                if(image!=null)
                {
                    if(copy || page!=null) { Clipboard.SetImage(image);Copied?.Invoke(image); }
                    else Captured?.Invoke(image);
                    Close();
                }
                e.Handled=true;
                return;
            }
            if(page!=null) { page.Editor.InlineKeys(this,e);return; }
            if(e.Key==Key.Escape) { Close();e.Handled=true;return; }
            if(Keyboard.Modifiers!=ModifierKeys.None)return;
            if(CaptureKeys.MoveMouse(e.Key))e.Handled=true;
            if(e.Key==Key.Oem3)
            {
                showCursor=!showCursor;
                cursorPreview.Visibility=showCursor?Visibility.Visible:Visibility.Collapsed;
                e.Handled=true;
            }
        };
    }
    private sealed record EditPage(EditorWindow Editor,Viewbox Surface,Border Toolbar,Rect InitialBounds)
    {
        internal Rect Bounds { get; set; }=InitialBounds;
    }
    [System.Runtime.InteropServices.DllImport("shcore.dll")] private static extern int GetDpiForMonitor(IntPtr monitor, int type, out uint x, out uint y);
    [System.Runtime.InteropServices.DllImport("user32.dll")] private static extern IntPtr MonitorFromPoint(System.Drawing.Point point, uint flags);
    internal static uint GetDpi(Forms.Screen screen) { GetDpiForMonitor(MonitorFromPoint(new System.Drawing.Point(screen.Bounds.Left+1,screen.Bounds.Top+1),2),0,out uint x,out _); return x == 0 ? 96 : x; }
    public static BitmapSource Grab(System.Drawing.Rectangle bounds)
    {
        using var bitmap = new System.Drawing.Bitmap(bounds.Width,bounds.Height); using (var g = System.Drawing.Graphics.FromImage(bitmap)) g.CopyFromScreen(bounds.Location,System.Drawing.Point.Empty,bounds.Size);
        using var stream = new System.IO.MemoryStream(); bitmap.Save(stream,System.Drawing.Imaging.ImageFormat.Png); stream.Position=0;
        var image = new BitmapImage(); image.BeginInit(); image.CacheOption=BitmapCacheOption.OnLoad; image.StreamSource=stream; image.EndInit(); image.Freeze(); return image;
    }
}
