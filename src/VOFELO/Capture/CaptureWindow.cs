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
    private readonly Canvas canvas = new() { Focusable=true };
    private readonly Rectangle selection = new() { Stroke = Brushes.DodgerBlue, StrokeThickness = 2, Fill = Brushes.Transparent, IsHitTestVisible=false, SnapsToDevicePixels=true };
    private Point start;
    private readonly BitmapSource desktop;
    internal Canvas SelectionCanvas => canvas;
    internal System.Drawing.Rectangle? LongRegion { get; private set; }
    internal System.Drawing.Rectangle? RecordingRegion { get; private set; }
    public event Action<BitmapSource>? Captured;
    public event Action<BitmapSource>? Copied;
    public event Action<BitmapSource>? Recognized;
    public CaptureWindow(System.Drawing.Rectangle virtualBounds, Forms.Screen dpiScreen, BitmapSource screenshot, System.Collections.Generic.IReadOnlyList<BitmapSource>? history=null,bool selectDesktop=false,bool selectForOcr=false)
    {
        var cursorLayer=CaptureCursor.Take(); bool showCursor=false;
        var cursorPreview=new Image { Source=cursorLayer.Image,IsHitTestVisible=false,Visibility=Visibility.Collapsed };
        desktop = screenshot;
        // Keep selection geometry in physical pixels even when WPF changes the window DPI.
        double initialScale = GetDpi(Forms.Screen.FromRectangle(virtualBounds)) / 96d;
        Left = virtualBounds.Left / initialScale; Top = virtualBounds.Top / initialScale;
        Width = virtualBounds.Width / initialScale; Height = virtualBounds.Height / initialScale;
        canvas.Width = virtualBounds.Width; canvas.Height = virtualBounds.Height;
        WindowStyle = WindowStyle.None; ResizeMode = ResizeMode.NoResize; Topmost = true; ShowInTaskbar = false; Cursor = Cursors.Cross;
        var windowInterop = new System.Windows.Interop.WindowInteropHelper(this);
        void FitToDesktop() => SetWindowPos(windowInterop.Handle,new IntPtr(-1),virtualBounds.Left,virtualBounds.Top,virtualBounds.Width,virtualBounds.Height,0x0010);
        SourceInitialized+=(_,_)=>FitToDesktop();
        DpiChanged+=(_,_)=>Dispatcher.BeginInvoke(new Action(() => { if(IsLoaded)FitToDesktop(); }));
        canvas.Background = new ImageBrush(desktop) { Stretch = Stretch.Fill };
        Content = new Viewbox { Child=canvas,Stretch=Stretch.Fill }; canvas.Children.Add(selection);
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
            outsideMask.Data=new CombinedGeometry(GeometryCombineMode.Exclude,new RectangleGeometry(new Rect(0,0,canvas.Width,canvas.Height)),new RectangleGeometry(bounds));
        }
        canvas.LayoutUpdated+=(_,_)=>UpdateSelectionFrame();        canvas.Children.Add(cursorPreview); Canvas.SetLeft(cursorPreview,(cursorLayer.X-virtualBounds.Left)); Canvas.SetTop(cursorPreview,(cursorLayer.Y-virtualBounds.Top)); if(cursorLayer.Image!=null) { cursorPreview.Width=cursorLayer.Image.PixelWidth;cursorPreview.Height=cursorLayer.Image.PixelHeight; }
        var tip=CaptureKeys.Tip(); canvas.Children.Add(tip); Panel.SetZIndex(tip,100);
        var modeHints=CaptureKeys.AddModeHints(tip);
        if(selectForOcr)modeHints.Visibility=Visibility.Collapsed;
        var status=CaptureKeys.Description(selectForOcr?UiText.Get("请选择文字识别区域"):UiText.Get("请选定截图区域"));
        status.IsHitTestVisible=false;
        canvas.Children.Add(status);
        Panel.SetZIndex(status,100);
        void PlaceTip()
        {
            var working=dpiScreen.WorkingArea;
            double left=Math.Max(0,(working.Left-virtualBounds.Left));
            double top=Math.Max(0,(working.Top-virtualBounds.Top));
            double right=Math.Min(canvas.Width,(working.Right-virtualBounds.Left));
            double bottom=Math.Min(canvas.Height,(working.Bottom-virtualBounds.Top));
            tip.MaxWidth=Math.Max(1,right-left-16);
            tip.Measure(new Size(tip.MaxWidth,double.PositiveInfinity));
            Canvas.SetLeft(tip,left+8);
            Canvas.SetTop(tip,Math.Max(top,bottom-tip.DesiredSize.Height-8));
            Canvas.SetRight(status,canvas.Width-right+18);
            Canvas.SetBottom(status,canvas.Height-bottom+18);
        }
        tip.SizeChanged+=(_,_)=>PlaceTip();
        SizeChanged+=(_,_)=>PlaceTip();
        PlaceTip();

        int liveIndex=history?.Count ?? 0;
        int index=liveIndex;
        var pages=new System.Collections.Generic.Dictionary<int,EditPage>();
        EditPage? page=null;
        System.Drawing.Rectangle PhysicalRegion(Rect bounds)
        {
            return System.Drawing.Rectangle.FromLTRB(
                virtualBounds.Left+(int)Math.Round(bounds.Left),virtualBounds.Top+(int)Math.Round(bounds.Top),
                virtualBounds.Left+(int)Math.Round(bounds.Right),virtualBounds.Top+(int)Math.Round(bounds.Bottom));
        }
        void StartRegionMode(bool recording)
        {
            if (index != liveIndex || page == null) return;
            var region = PhysicalRegion(page.Bounds);
            if (!Forms.Screen.FromRectangle(region).Bounds.Contains(region)) return;
            if(recording)RecordingRegion=region;
            else LongRegion=region;
            Close();
        }
        bool selecting=false,dragged=false,moving=false;
        int resizeHandle=-1;
        Int32Rect originalCrop=default;
        Point pointerStart=default;
        Rect originalBounds=Rect.Empty;
        var windows=WindowRegions.Snapshot(virtualBounds,1);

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
            var region = PhysicalRegion(bounds);
            bool single = Forms.Screen.FromRectangle(region).Bounds.Contains(region);
            page.Editor.InlineLongScreenshotButton.IsEnabled = single;
            page.Editor.InlineRecordButton.IsEnabled=single;
            modeHints.Visibility=index==liveIndex ? Visibility.Visible : Visibility.Collapsed;
            status.Text=index!=liveIndex ? UiText.Get("正在查看历史截图") : single ? UiText.Get("已选定截图区域") : UiText.Get("截长图和录制需要单屏选区");
            var bar=page.Toolbar;
            bar.Measure(new Size(double.PositiveInfinity,double.PositiveInfinity));
            double screenLeft=0,screenTop=0,screenRight=canvas.Width,screenBottom=canvas.Height,bestArea=-1;
            double selectionLeft=virtualBounds.Left+bounds.Left,selectionTop=virtualBounds.Top+bounds.Top;
            double selectionRight=selectionLeft+bounds.Width,selectionBottom=selectionTop+bounds.Height;
            foreach(var monitor in Forms.Screen.AllScreens)
            {
                var work=monitor.WorkingArea;
                double left=Math.Max(selectionLeft,work.Left),top=Math.Max(selectionTop,work.Top),right=Math.Min(selectionRight,work.Right),bottom=Math.Min(selectionBottom,work.Bottom);
                double area=Math.Max(0,right-left)*Math.Max(0,bottom-top);
                if(area<=bestArea)continue;
                bestArea=area;
                screenLeft=(work.Left-virtualBounds.Left);screenTop=(work.Top-virtualBounds.Top);
                screenRight=(work.Right-virtualBounds.Left);screenBottom=(work.Bottom-virtualBounds.Top);
            }
            double x=Math.Clamp(bounds.Left,screenLeft,Math.Max(screenLeft,screenRight-bar.DesiredSize.Width));
            double y=bounds.Bottom+8;
            if(y+bar.DesiredSize.Height>screenBottom)y=bounds.Top-bar.DesiredSize.Height-8;
            y=Math.Clamp(y,screenTop,Math.Max(screenTop,screenBottom-bar.DesiredSize.Height));
            var barLeft=Math.Clamp(x+page.ToolbarOffset.X,screenLeft,Math.Max(screenLeft,screenRight-bar.DesiredSize.Width));
            var barTop=Math.Clamp(y+page.ToolbarOffset.Y,screenTop,Math.Max(screenTop,screenBottom-bar.DesiredSize.Height));
            page.ToolbarOffset=new Vector(barLeft-x,barTop-y);
            Canvas.SetLeft(bar,barLeft);
            Canvas.SetTop(bar,barTop);
            page.Editor.RefreshToolSettingsPosition();
        }
        Point CursorPixel()
        {
            var cursor=PhysicalCursorPosition;
            return new Point(cursor.X-virtualBounds.Left,cursor.Y-virtualBounds.Top);
        }
        void Recommend()
        {
            var cursor=PhysicalCursorPosition;
            var screen=Forms.Screen.FromPoint(cursor).Bounds;
            var monitor=new Rect(screen.Left-virtualBounds.Left,screen.Top-virtualBounds.Top,screen.Width,screen.Height);
            var pixel=new Point(cursor.X-virtualBounds.Left,cursor.Y-virtualBounds.Top);
            var region=WindowRegions.Recommend(windows,pixel,monitor);
            Place(new Rect(region.X,region.Y,region.Width,region.Height));
        }
        Rect historyArea=Rect.Empty;
        Rect ImageBounds(BitmapSource image,bool live)
        {
            var size=new Size(image.PixelWidth,image.PixelHeight);
            if(CaptureData.Items.TryGetValue(image,out var data))
            {
                var recorded=new Rect(new Point(data.ScreenX+data.X-virtualBounds.Left,
                    data.ScreenY+data.Y-virtualBounds.Top),size);
                if(live || historyArea.Contains(recorded))return recorded;
            }
            return live ? Frame() : SelectionGeometry.HistoryPreview(historyArea,size);
        }
        BitmapSource? CropDesktop()
        {
            var bounds=Frame();
            int x=Math.Clamp((int)Math.Round(bounds.X),0,desktop.PixelWidth-1);
            int y=Math.Clamp((int)Math.Round(bounds.Y),0,desktop.PixelHeight-1);
            int w=Math.Min((int)Math.Round(bounds.Right),desktop.PixelWidth)-x;
            int h=Math.Min((int)Math.Round(bounds.Bottom),desktop.PixelHeight)-y;
            if(w<2 || h<2)return null;
            var data=new CaptureData { Desktop=desktop,Cursor=cursorLayer,X=x,Y=y,ScreenX=virtualBounds.Left,ScreenY=virtualBounds.Top,Width=w,Height=h,Show=showCursor };
            var image=data.Render();
            CaptureData.Items.Add(image,data);
            return image;
        }
        EditPage CreatePage(BitmapSource image,Rect bounds,bool live)
        {
            var editor=new EditorWindow(image,bitmap=>Copied?.Invoke(bitmap),bitmap=> { Recognized?.Invoke(bitmap);Close(); });
            if(selectDesktop && live)editor.CropWindows=windows;
            var surface=new Viewbox { Child=editor.DetachSurface(),Stretch=Stretch.Fill,ClipToBounds=!live };
            double availableWidth=canvas.Width-24;
            foreach(var monitor in Forms.Screen.AllScreens)availableWidth=Math.Min(availableWidth,monitor.WorkingArea.Width-16);
            editor.InlineLongScreenshotButton.Visibility=live?Visibility.Visible:Visibility.Collapsed;
            editor.InlineRecordButton.Visibility=editor.InlineLongScreenshotButton.Visibility;
            var dots=new System.Windows.Controls.Primitives.UniformGrid { Rows=3,Columns=2,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center };
            for(int i=0;i<6;i++)dots.Children.Add(new Ellipse { Width=3,Height=3,Margin=new Thickness(1.5),Fill=Palette.Grip });
            var grip=new Border { Child=dots,Width=24,Background=Brushes.Transparent,Cursor=Cursors.SizeAll,ToolTip=UiText.Get("拖动截图操作栏") };
            System.Windows.Automation.AutomationProperties.SetName(grip,UiText.Get("拖动截图操作栏"));
            ((Panel)editor.InlineBar.Children[0]).Children.Insert(0,grip);
            var toolbar=PinnedChrome.CreateEditorToolbar(editor.InlineBar,Math.Max(240,availableWidth));
            var result=new EditPage(editor,surface,toolbar,bounds);
            Point lastPointer=default;
            grip.MouseLeftButtonDown+=(_,e)=>{
                lastPointer=CursorPixel();
                e.Handled=grip.CaptureMouse();
            };
            grip.MouseMove+=(_,e)=>{
                if(!grip.IsMouseCaptured)return;
                var pointer=CursorPixel();
                result.ToolbarOffset+=pointer-lastPointer;
                lastPointer=pointer;
                Place(result.Bounds);
                e.Handled=true;
            };
            grip.MouseLeftButtonUp+=(_,e)=>{
                if(!grip.IsMouseCaptured)return;
                grip.ReleaseMouseCapture();
                e.Handled=true;
            };
            if(live)
            {
                editor.InlineLongScreenshot=()=>StartRegionMode(false);
                editor.InlineRecord=()=>StartRegionMode(true);
            }
            editor.InlineClose=Close;
            editor.InlinePinBounds=()=>new Rect(surface.PointToScreen(new Point()),surface.PointToScreen(new Point(surface.ActualWidth,surface.ActualHeight)));
            if(live)
            {
                editor.InlineBoundsChanged=crop=>Place(new Rect(crop.X,crop.Y,crop.Width,crop.Height));
            }
            else
            {
                double scale=bounds.Width/image.PixelWidth;
                editor.InlineCropChanged=(dx,dy,w,h)=>Place(SelectionGeometry.HistoryPreview(historyArea,
                    new Size(w*scale,h*scale),new Point(result.Bounds.X+dx*scale,result.Bounds.Y+dy*scale)));
                var toggle=new MenuItem { Header=UiText.Get("显示编辑操作栏"),IsCheckable=true,IsChecked=true,Icon=Icons.Glyph("edit",16) };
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
                    modeHints.Visibility=Visibility.Visible;
                    status.Text=UiText.Get("请选定截图区域");
                    lastSelection=Rect.Empty;
                    Cursor=Cursors.Cross;
                    Recommend();
                    Focus();
                    return;
                }
                var image=history![index];
                if(historyArea.IsEmpty)
                {
                    var work=Forms.Screen.FromPoint(PhysicalCursorPosition).WorkingArea;
                    historyArea=new Rect(work.Left-virtualBounds.Left,work.Top-virtualBounds.Top,work.Width,work.Height);
                }
                pages[index]=nextPage=CreatePage(image,ImageBounds(image,false),false);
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
            Place(SelectionGeometry.HistoryPreview(historyArea,bounds.Size,new Point(x,y)));
        }
        void ConfirmSelection()
        {
            var image=CropDesktop();
            if(image==null) { Recommend();return; }
            if(selectForOcr)
            {
                try { Recognized?.Invoke(image); }
                finally { Close(); }
                return;
            }
            var selected=CreatePage(image,ImageBounds(image,true),true);
            pages[liveIndex]=selected;
            ShowPage(selected);
        }
        Loaded+=(_,_)=>{
            FitToDesktop();
            Activate();
            canvas.Focus();
            if(selectDesktop)
            {
                var screen=dpiScreen.Bounds;
                Place(new Rect((screen.Left-virtualBounds.Left),(screen.Top-virtualBounds.Top),
                    screen.Width,screen.Height));
                ConfirmSelection();
            }
            else Recommend();
        };
        Closed+=(_,_)=> {
            foreach(var entry in pages.Values) { entry.Editor.HideToolSettings();entry.Editor.Close(); }
        };
        canvas.PreviewMouseLeftButtonDown+=(_,e)=>
        {
            var pointer=CursorPixel();
            if(page!=null)
            {
                if(page.Toolbar.IsMouseOver)return;
                if(page.Editor.Cropping)return;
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
                originalCrop=new Int32Rect((int)Math.Round(originalBounds.X),(int)Math.Round(originalBounds.Y),
                    (int)Math.Round(originalBounds.Width),(int)Math.Round(originalBounds.Height));
            }
            else
            {
                selecting=true;
                dragged=false;
                start=pointer;
            }
            pointerStart=pointer;
            canvas.Focus();
            canvas.CaptureMouse();
            e.Handled=true;
        };
        canvas.MouseMove+=(_,_)=>
        {
            var p=CursorPixel();
            var delta=p-pointerStart;
            if(moving && page!=null)
            {
                double x=originalBounds.X+delta.X,y=originalBounds.Y+delta.Y;
                if(index==liveIndex)page.Editor.MoveRegionTo((int)Math.Round(x),(int)Math.Round(y));
                else MoveHistory(x,y);
                return;
            }
            if(resizeHandle>=0 && page!=null)
            {
                page.Editor.UpdateCaptureBounds(SelectionGeometry.Resize(originalCrop,resizeHandle,(int)Math.Round(delta.X),(int)Math.Round(delta.Y),desktop.PixelWidth,desktop.PixelHeight));
                return;
            }
            if(!selecting)
            {
                if(page==null)Recommend();
                else Cursor=HitResize(p) switch {0 or 4=>Cursors.SizeNWSE,2 or 6=>Cursors.SizeNESW,1 or 5=>Cursors.SizeNS,3 or 7=>Cursors.SizeWE,_=>Cursors.Arrow};
                return;
            }
            if(!dragged && Math.Abs(delta.X)<SystemParameters.MinimumHorizontalDragDistance && Math.Abs(delta.Y)<SystemParameters.MinimumVerticalDragDistance)return;
            dragged=true;
            Place(new Rect(start,new Point(Math.Clamp(p.X,0,canvas.Width),Math.Clamp(p.Y,0,canvas.Height))));
        };
        canvas.MouseLeftButtonUp+=(_,_)=> {
            if(!canvas.IsMouseCaptured)return;
            canvas.ReleaseMouseCapture();
            moving=false;
            resizeHandle=-1;
            if(!selecting)return;
            selecting=false;
            if(!dragged)Recommend();
            ConfirmSelection();
        };
        MouseRightButtonUp+=(_,_)=> { if(index==liveIndex)Close(); };
        PreviewKeyDown+=(_,e)=>
        {
            if(e.Key!=Key.Escape || (page!=null && !moving && resizeHandle<0))return;
            e.Handled=true;
            selecting=false;
            if(canvas.IsMouseCaptured)canvas.ReleaseMouseCapture();
            Close();
        };
        KeyDown+=(_,e)=>
        {
            if(CaptureKeys.Typing())return;
            if(selectForOcr && e.Key==Key.Enter){e.Handled=true;ConfirmSelection();return;}
            if(page?.Editor.HandleCropKey(e)==true)return;
            if(e.Key is Key.L or Key.G && Keyboard.Modifiers==ModifierKeys.None && index==liveIndex)
            {
                StartRegionMode(e.Key==Key.G);e.Handled=true;return;
            }
            if(!selectForOcr && Keyboard.Modifiers==ModifierKeys.None && (e.Key==Key.OemComma || e.Key==Key.OemPeriod))
            {
                Browse(e.Key==Key.OemComma?-1:1);
                e.Handled=true;
                return;
            }
            if(index!=liveIndex && Keyboard.Modifiers==ModifierKeys.None && e.Key is Key.Left or Key.Right or Key.Up or Key.Down)
            {
                var bounds=Frame();
                MoveHistory(bounds.X+(e.Key==Key.Left?-1:e.Key==Key.Right?1:0),
                    bounds.Y+(e.Key==Key.Up?-1:e.Key==Key.Down?1:0));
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
        internal Vector ToolbarOffset { get; set; }
    }
    [System.Runtime.InteropServices.DllImport("shcore.dll")] private static extern int GetDpiForMonitor(IntPtr monitor, int type, out uint x, out uint y);
    [System.Runtime.InteropServices.DllImport("user32.dll")] private static extern IntPtr MonitorFromPoint(System.Drawing.Point point, uint flags);
    [System.Runtime.InteropServices.DllImport("user32.dll")] private static extern bool GetPhysicalCursorPos(out System.Drawing.Point point);
    internal static System.Drawing.Point PhysicalCursorPosition =>
        GetPhysicalCursorPos(out var point)?point:Forms.Cursor.Position;
    internal static uint GetDpi(Forms.Screen screen) { GetDpiForMonitor(MonitorFromPoint(new System.Drawing.Point(screen.Bounds.Left+1,screen.Bounds.Top+1),2),0,out uint x,out _); return x == 0 ? 96 : x; }
    public static BitmapSource Grab(System.Drawing.Rectangle bounds)
    {
        using var bitmap = new System.Drawing.Bitmap(bounds.Width,bounds.Height); using (var g = System.Drawing.Graphics.FromImage(bitmap)) g.CopyFromScreen(bounds.Location,System.Drawing.Point.Empty,bounds.Size);
        using var stream = new System.IO.MemoryStream(); bitmap.Save(stream,System.Drawing.Imaging.ImageFormat.Png); stream.Position=0;
        var image = new BitmapImage(); image.BeginInit(); image.CacheOption=BitmapCacheOption.OnLoad; image.StreamSource=stream; image.EndInit(); image.Freeze(); return image;
    }
}
