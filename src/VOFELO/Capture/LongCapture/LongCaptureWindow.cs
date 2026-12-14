using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Rectangle = System.Drawing.Rectangle;
using Screen = System.Windows.Forms.Screen;

namespace VOFELO;

internal sealed class LongCaptureWindow : Window
{
    [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int w, int h, uint flags);
    [DllImport("user32.dll")] private static extern bool SetWindowDisplayAffinity(IntPtr hwnd, uint affinity);
    [DllImport("dwmapi.dll")] private static extern int DwmFlush();
    private readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromMilliseconds(150) };
    private readonly Rectangle region;
    private ScrollStitcher stitcher;
    private readonly TextBlock status = new() { TextWrapping = TextWrapping.Wrap };
    private readonly Image preview = new();
    private readonly Border latest = new() { BorderBrush = Brushes.DeepSkyBlue, BorderThickness = new Thickness(2) };
    private readonly Canvas sheet = new();
    private readonly Button pause, undo;
    private readonly ToggleButton down,right;
    private ScrollTarget? scrollTarget;
    internal System.Drawing.Point? PreferredScrollPoint { get; init; }
    private ScrollAxis automaticAxis;
    private long nextScroll;
    private long alignmentDeadline;
    private int stepsWithoutAdvance;
    private bool needsScrollBaseline;
    private ManualScrollInput? manualInput;
    private readonly Window outline;
    private bool hidePanelForSample;
    private bool hideOutlineForSample;
    private int[]? pending;
    private bool paused;
    private bool realigning;
    public LongCaptureWindow(Rectangle region, BitmapSource first, Action<BitmapSource> remember, Action<BitmapSource> recognize)
    {
        this.region = region;
        stitcher = new ScrollStitcher(first);
        var monitor = Screen.FromRectangle(region);
        var work = monitor.WorkingArea;
        double scale = CaptureWindow.GetDpi(monitor) / 96d;
        int w = Math.Min(work.Width, (int)Math.Ceiling(272 * scale));
        int h = Math.Min(work.Height, (int)Math.Ceiling(240 * scale));
        int x = Math.Clamp(region.Left, work.Left, work.Right - w);
        int y = Math.Clamp(region.Top, work.Top, work.Bottom - h);
        if (region.Right + w <= work.Right) x = region.Right + 2;
        else if (region.Left - w >= work.Left) x = region.Left - w - 2;
        else if (region.Bottom + h <= work.Bottom) y = region.Bottom + 2;
        else if (region.Top - h >= work.Top) y = region.Top - h - 2;
        var panelBounds = new Rectangle(Math.Clamp(x,work.Left,work.Right-w), Math.Clamp(y,work.Top,work.Bottom-h), w,h);

        Title = UiText.Get("长截图");
        if(TryFindResource(typeof(Window)) is Style windowStyle) Style=windowStyle;
        WindowStyle = WindowStyle.None;
        ResizeMode = ResizeMode.NoResize;
        Topmost = true;
        ShowInTaskbar = false;
        ShowActivated = false;
        Width = w / scale;
        Height = h / scale;
        SourceInitialized += (_,_) =>
        {
            var hwnd = new WindowInteropHelper(this).Handle;
            SetWindowPos(hwnd,new IntPtr(-1),panelBounds.X,panelBounds.Y,w,h,0x10);
            hidePanelForSample=!SetWindowDisplayAffinity(hwnd,0x11) && region.IntersectsWith(panelBounds);
        };
        outline = new Window { WindowStyle=WindowStyle.None, ResizeMode=ResizeMode.NoResize,
            AllowsTransparency=true, Background=Brushes.Transparent, ShowInTaskbar=false, ShowActivated=false,
            Width=region.Width/scale, Height=region.Height/scale, Topmost=true,
            Content=new Border { BorderThickness=new Thickness(2), BorderBrush=Brushes.DeepSkyBlue, SnapsToDevicePixels=true } };
        outline.SourceInitialized += (_,_) =>
        {
            var hwnd = new WindowInteropHelper(outline).Handle;
            // Layered window: pass mouse input through to the scrolling application.
            SetWindowLong(hwnd,-20,GetWindowLong(hwnd,-20) | 0x20 | 0x08000000);
            hideOutlineForSample=!SetWindowDisplayAffinity(hwnd,0x11);
        };

        var root = new DockPanel { Margin=new Thickness(6) };
        var actions = new StackPanel { Orientation=Orientation.Horizontal };
        actions.Resources.MergedDictionaries.Add(new ResourceDictionary {
            Source=new Uri("/VOFELO;component/Capture/LongCapture/ScrollButtons.xaml",UriKind.Relative) });
        DockPanel.SetDock(actions,Dock.Bottom);
        root.Children.Add(actions);
        DockPanel.SetDock(status,Dock.Bottom);
        root.Children.Add(status);
        sheet.Children.Add(preview);
        sheet.Children.Add(latest);
        root.Children.Add(new Viewbox { Child=sheet, Stretch=Stretch.Uniform });
        Content=root;
        Button ActionButton(string label,string glyph,Action action)
        {
            var button = new Button { Content=Icons.Glyph(glyph,18), ToolTip=label, Width=38, Margin=new Thickness(2), Padding=new Thickness(4) };
            System.Windows.Automation.AutomationProperties.SetName(button,label);
            button.Click+=(_,_)=>action();
            actions.Children.Add(button);
            return button;
        }
        ToggleButton DirectionButton(string label,ScrollAxis axis,double rotation)
        {
            var glyph=Icons.Glyph("arrow_up_right",18);
            glyph.RenderTransformOrigin=new Point(.5,.5);
            glyph.RenderTransform=new RotateTransform(rotation);
            var button=new ToggleButton { Content=glyph,ToolTip=label,Width=38,Margin=new Thickness(2),Padding=new Thickness(4) };
            System.Windows.Automation.AutomationProperties.SetName(button,label);
            button.Click+=(_,_)=>ToggleAutomatic(axis);
            actions.Children.Add(button);
            return button;
        }
        right=DirectionButton(UiText.Get("横向滚动"),ScrollAxis.Horizontal,45);
        down=DirectionButton(UiText.Get("纵向滚动"),ScrollAxis.Vertical,135);
        pause=ActionButton(UiText.Get("暂停 / 继续"),"stop",()=>SetPaused(!paused));
        undo=ActionButton(UiText.Get("撤销上一段"),"arrow_undo",()=>{
            StopAutomatic();
            stitcher.Undo(waitForScroll:true);
            realigning=true;
            Refresh();
        });
        ActionButton(UiText.Get("完成"),"checkmark",()=>{
            if (!paused) Sample(true);
            StopAutomatic();
            timer.Stop();
            manualInput?.Dispose();
            outline.Hide();
            var result = stitcher.Snapshot();
            remember(result);
            var editor = new EditorWindow(result,remember,recognize,longImage:true);
            var editingSurface = (DockPanel)editor.Content;
            editor.Content = null;
            editor.InlineClose = Close;
            editingSurface.Children.Remove(editor.InlineBar);
            var toolbar = PinnedChrome.CreateEditorToolbar(editor.InlineBar,work.Width/scale-24);
            toolbar.Margin=new Thickness(0,8,0,0);
            DockPanel.SetDock(toolbar,Dock.Bottom);
            editingSurface.Children.Insert(0,toolbar);
            Content = editingSurface;
            PreviewKeyDown += editor.ExitLongAnnotation;
            KeyDown += editor.InlineKeys;
            Closed += (_,_) => { editor.HideToolSettings(); editor.Close(); };
            toolbar.Measure(new Size(double.PositiveInfinity,double.PositiveInfinity));
            int editWidth = Math.Min(work.Width,Math.Max(region.Width,(int)Math.Ceiling((toolbar.DesiredSize.Width+12)*scale)));
            int editHeight = Math.Min(work.Height,Math.Max(region.Height,(int)(420*scale)));
            SetWindowPos(new WindowInteropHelper(this).Handle,new IntPtr(-1),
                Math.Clamp(region.Left,work.Left,work.Right-editWidth),
                Math.Clamp(region.Top,work.Top,work.Bottom-editHeight),editWidth,editHeight,0);
            Activate();
        });
        ActionButton(UiText.Get("取消"),"dismiss",Close);
        PreviewKeyDown+=(_,e)=>{ if(Content==root && e.Key==System.Windows.Input.Key.Escape)Close(); };
        timer.Tick+=(_,_)=>{ Sample(false); StepAutomatic(); };
        Loaded+=(_,_)=>{
            outline.Show();
            SetWindowPos(new WindowInteropHelper(outline).Handle,new IntPtr(-1),
                region.Left,region.Top,region.Width,region.Height,0x10);
            if(PreferredScrollPoint.HasValue)manualInput=new ManualScrollInput(region,panelBounds);
            timer.Start();
        };
        Closed+=(_,_)=>{ timer.Stop(); manualInput?.Dispose(); StopAutomatic(); outline.Close(); };
        Refresh();
    }

    private void SetPaused(bool value)
    {
        if(value)StopAutomatic();
        paused=value;
        pause.Background=value?Palette.Selected:Palette.Field;
        Refresh();
    }

    private void ToggleAutomatic(ScrollAxis axis)
    {
        if(automaticAxis==axis) { StopAutomatic(); UpdateStatus(); return; }
        StopAutomatic();
        scrollTarget=ScrollTarget.Find(region,new WindowInteropHelper(this).Handle,new WindowInteropHelper(outline).Handle,PreferredScrollPoint);
        if(scrollTarget==null) { status.Text=UiText.Get("未找到选区中的滚动窗口，可手动滚动"); return; }
        automaticAxis=axis;
        paused=false;
        pause.ClearValue(BackgroundProperty);
        (axis==ScrollAxis.Vertical?down:right).IsChecked=true;
        stepsWithoutAdvance=0;
        if(axis==ScrollAxis.Vertical)
        {
            scrollTarget.PrepareVertical();
            needsScrollBaseline=!stitcher.CanUndo && !realigning;
        }
        nextScroll=axis==ScrollAxis.Vertical ? Environment.TickCount64+150 : 0;
        UpdateStatus();
        StepAutomatic();
    }

    private void StopAutomatic()
    {
        scrollTarget?.Release();
        scrollTarget=null;
        needsScrollBaseline=false;
        automaticAxis=ScrollAxis.Undecided;
        alignmentDeadline=0;
        down.IsChecked=false;
        right.IsChecked=false;
    }

    private void StepAutomatic()
    {
        if(scrollTarget==null || Environment.TickCount64<nextScroll)return;
        if(needsScrollBaseline)return;
        if(alignmentDeadline!=0)
        {
            if(Environment.TickCount64>=alignmentDeadline)
            {
                StopAutomatic();
                status.Text=UiText.Get("页面稳定后仍无法对齐，请往回滚一点再继续");
            }
            return;
        }
        if(stepsWithoutAdvance>=3 || !scrollTarget.Scroll(automaticAxis))
        {
            StopAutomatic();
            status.Text=UiText.Get("自动滚动已停止，已到边缘或页面未响应，可手动滚动");
            return;
        }
        stepsWithoutAdvance++;
        nextScroll=Environment.TickCount64+280;
    }

    private void Sample(bool final)
    {
        if(paused)return;
        if(scrollTarget==null && !stitcher.CanUndo && !realigning && manualInput?.Started==false)return;
        try
        {
            if(needsScrollBaseline)
            {
                if(Environment.TickCount64<nextScroll)return;
                // Capture the focused page before sending the first wheel event.
                stitcher=new ScrollStitcher(GrabFrame());
                pending=null;
                needsScrollBaseline=false;
                return;
            }
            var frame=ScrollStitcher.Read(GrabFrame());
            if((realigning || !final) && pending!=null && frame.AsSpan().SequenceEqual(pending))return;
            pending=frame;
            switch(stitcher.Append(frame,automaticAxis))
            {
                case StitchResult.Added: alignmentDeadline=0; realigning=false; stepsWithoutAdvance=0; Refresh(); break;
                case StitchResult.NoOverlap:
                    if(scrollTarget!=null && stepsWithoutAdvance>0)
                    {
                        if(alignmentDeadline==0)alignmentDeadline=Environment.TickCount64+1800;
                        status.Text=UiText.Get("等待滚动画面稳定");
                    }
                    else status.Text=realigning?UiText.Get("请滚回预览末段附近，再沿原方向滚动"):UiText.Get("请往回滚一点，让相邻画面有重叠");
                    break;
                case StitchResult.Limit: SetPaused(true); status.Text=UiText.Get("已到达图像大小上限，可完成当前长图"); break;
                default: alignmentDeadline=0; realigning=false; UpdateStatus(); break;
            }
        }
        catch(Exception ex) { SetPaused(true); status.Text=UiText.Get("采集暂停：")+ex.Message; }
    }
    private BitmapSource GrabFrame()
    {
        if(!hideOutlineForSample && !hidePanelForSample)return CaptureWindow.Grab(region);
        var panel=new WindowInteropHelper(this).Handle;
        // Preserve position, Z order and activation while excluding overlapping controls.
        const uint keepPlacement=0x0001|0x0002|0x0004|0x0010;
        if(hidePanelForSample)SetWindowPos(panel,IntPtr.Zero,0,0,0,0,keepPlacement|0x0080);
        try
        {
            if(hideOutlineForSample)outline.Hide();
            DwmFlush();
            return CaptureWindow.Grab(region);
        }
        finally
        {
            if(hideOutlineForSample)outline.Show();
            if(hidePanelForSample)SetWindowPos(panel,IntPtr.Zero,0,0,0,0,keepPlacement|0x0040);
        }
    }

    [DllImport("user32.dll",EntryPoint="GetWindowLongW")] private static extern int GetWindowLong(IntPtr hwnd,int index);
    [DllImport("user32.dll",EntryPoint="SetWindowLongW")] private static extern int SetWindowLong(IntPtr hwnd,int index,int style);
    private void UpdateStatus() => status.Text=$"{stitcher.Width} × {stitcher.Height}  ·  "+(paused?UiText.Get("已暂停"):automaticAxis==ScrollAxis.Vertical?UiText.Get("正在自动向下滚动"):automaticAxis==ScrollAxis.Horizontal?UiText.Get("正在自动向右滚动"):realigning?UiText.Get("已回撤，滚动到与预览末段重叠即可续接"):stitcher.Axis switch {
        ScrollAxis.Vertical=>UiText.Get("继续向下滚动"), ScrollAxis.Horizontal=>UiText.Get("继续向右滚动"), _=>UiText.Get("向下或向右滚动") });
    private void Refresh()
    {
        var bitmap=stitcher.Snapshot();
        preview.Source=bitmap;
        sheet.Width=preview.Width=bitmap.PixelWidth;
        sheet.Height=preview.Height=bitmap.PixelHeight;
        latest.Width=stitcher.Axis==ScrollAxis.Horizontal?stitcher.LastAdvance:sheet.Width;
        latest.Height=stitcher.Axis==ScrollAxis.Vertical?stitcher.LastAdvance:sheet.Height;
        latest.BorderThickness=new Thickness(Math.Max(2,Math.Max(sheet.Width,sheet.Height)/100));
        Canvas.SetLeft(latest,sheet.Width-latest.Width);
        Canvas.SetTop(latest,sheet.Height-latest.Height);
        undo.IsEnabled=stitcher.CanUndo;
        down.IsEnabled=pause.IsEnabled && stitcher.Axis!=ScrollAxis.Horizontal;
        right.IsEnabled=pause.IsEnabled && stitcher.Axis!=ScrollAxis.Vertical;
        UpdateStatus();
    }
}
