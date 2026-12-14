using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using VOFELO;
internal static class Program
{
    private static void CheckDelayPicker()
    {
        var app=new App();
        app.InitializeComponent();
        Storage.Root=Path.Combine(Path.GetTempPath(),Guid.NewGuid().ToString());
        var main=new MainWindow();
        main.OpenSettings();
        var window=app.Windows.OfType<Window>().Single(w=>w.IsVisible);
        window.UpdateLayout();
        static System.Collections.Generic.IEnumerable<T> Find<T>(DependencyObject parent) where T:DependencyObject
        {
            for(int i=0;i<VisualTreeHelper.GetChildrenCount(parent);i++)
            {
                var child=VisualTreeHelper.GetChild(parent,i);
                if(child is T value)yield return value;
                foreach(var item in Find<T>(child))yield return item;
            }
        }
        var picker=Find<ComboBox>(window).Single(c=>AutomationProperties.GetName(c)=="截图延迟时间");
        foreach(string value in new[]{"3 秒","5 秒","10 秒"})
        {
            if(value!="3 秒")picker.SelectedItem=value;
            window.UpdateLayout();
            var text=Find<TextBlock>(picker).Single(t=>t.Text==value);
            var rect=text.TransformToAncestor(picker).TransformBounds(new Rect(text.RenderSize));
            if(rect.Top<0 || rect.Bottom>picker.ActualHeight || rect.Width<text.DesiredSize.Width ||
                rect.Right>picker.ActualWidth-picker.Padding.Right+1 || rect.Height<text.FontSize)
                throw new Exception($"Clipped delay label {value}: {rect}");
        }
        window.Close();
        Console.WriteLine("PASS default and selected delay labels fit the compact settings row");
    }
    private static void CheckDelayedCapture()
    {
        var app=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
        app.Resources.MergedDictionaries.Add(new ResourceDictionary { Source=new Uri("/VOFELO;component/Assets/FluentIcons.xaml",UriKind.Relative) });
        app.Resources.Add("DropdownMenuItem",new Style(typeof(MenuItem)));
        app.Resources.Add("WarningButton",new Style(typeof(Button)));
        app.Resources.Add("PrimaryButton",new Style(typeof(Button)));
        app.Resources.Add("CompactDelayText",new DataTemplate());
        Storage.Root=Path.Combine(Path.GetTempPath(),Guid.NewGuid().ToString());
        System.Threading.SynchronizationContext.SetSynchronizationContext(new System.Windows.Threading.DispatcherSynchronizationContext(app.Dispatcher));
        var main=new MainWindow();
        main.Reveal();
        main.OpenSettings();
        var settings=app.Windows.OfType<Window>().Single(w=>w.IsVisible && w!=main);
        var originalPointer=System.Windows.Forms.Cursor.Position;
        var target=System.Windows.Forms.Screen.FromPoint(originalPointer);
        main.Capture(delay:3);
        if(!main.IsVisible || !settings.IsVisible)throw new Exception("Capture hid an open application window");
        var countdown=app.Windows.OfType<Window>().Where(w=>w.IsVisible && w!=settings && w!=main).ToArray();
        var monitors=System.Windows.Forms.Screen.AllScreens;
        if(countdown.Length!=1 || countdown.Count(w=>w.Content is Border { Child: not null })!=1)
            throw new Exception("Countdown must outline only the target monitor and display its timer");
        foreach(var w in countdown)
        {
            w.UpdateLayout();
            var origin=w.PointToScreen(new Point());
            var end=w.PointToScreen(new Point(w.ActualWidth,w.ActualHeight));
            if(w.ShowActivated || w.IsHitTestVisible || !w.Topmost || w.Content is not Border {BorderThickness.Left: >0} ||
                (Math.Abs(origin.X-target.Bounds.Left)>1 || Math.Abs(origin.Y-target.Bounds.Top)>1 ||
                    Math.Abs(end.X-target.Bounds.Right)>1 || Math.Abs(end.Y-target.Bounds.Bottom)>1))
                throw new Exception("Countdown border must follow monitor bounds and allow desktop interaction");
        }
        main.Capture(delay:3);
        var cancellation=new System.Windows.Threading.DispatcherFrame();
        var cancelTimeout=new System.Windows.Threading.DispatcherTimer {Interval=TimeSpan.FromMilliseconds(200)};
        cancelTimeout.Tick+=(_,_)=>{ cancelTimeout.Stop(); cancellation.Continue=false; };
        cancelTimeout.Start();
        System.Windows.Threading.Dispatcher.PushFrame(cancellation);
        if(countdown.Any(w=>w.IsVisible))throw new Exception("Repeated delay shortcut did not cancel countdown");
        if(!main.IsVisible || !settings.IsVisible)throw new Exception("Cancelling capture hid an open application window");
        settings.Hide();
        main.Hide();
        bool revealed=false;
        main.IsVisibleChanged+=(_,_)=>revealed|=main.IsVisible;
        settings.IsVisibleChanged+=(_,_)=>revealed|=settings.IsVisible;
        var loop=new System.Windows.Threading.DispatcherFrame();
        var watch=System.Diagnostics.Stopwatch.StartNew();
        var timer=new System.Windows.Threading.DispatcherTimer {Interval=TimeSpan.FromMilliseconds(50)};
        bool ready=false;
        timer.Tick+=(_,_)=>{
            var capture=app.Windows.OfType<CaptureWindow>().FirstOrDefault(w=>w.IsLoaded);
            if(capture!=null)
            {
                var bounds=target.Bounds;
                var canvas=capture.SelectionCanvas;
                var selected=canvas.Children.OfType<System.Windows.Shapes.Rectangle>().First();
                var toolbar=canvas.Children.OfType<Border>().Single(b=>b.IsVisible);
                Button? FindButton(DependencyObject node,string name)
                {
                    if(node is Button b && b.IsVisible && AutomationProperties.GetName(b)==name)return b;
                    for(int i=0;i<VisualTreeHelper.GetChildrenCount(node);i++)
                        if(FindButton(VisualTreeHelper.GetChild(node,i),name) is Button found)return found;
                    return null;
                }
                toolbar.UpdateLayout();
                var monitor=target.Bounds;
                var first=canvas.PointToScreen(new Point(Canvas.GetLeft(selected),Canvas.GetTop(selected)));
                var last=canvas.PointToScreen(new Point(Canvas.GetLeft(selected)+selected.Width,Canvas.GetTop(selected)+selected.Height));
                ready=canvas.Children.OfType<Viewbox>().Any(v=>v.Child is Canvas) &&
                    Math.Round(first.X)==monitor.Left && Math.Round(first.Y)==monitor.Top &&
                    Math.Round(last.X)==monitor.Right && Math.Round(last.Y)==monitor.Bottom &&
                    capture.IsVisible && FindButton(toolbar,"裁剪")!=null && FindButton(toolbar,"截长图模式")!=null &&
                    ((ImageBrush)canvas.Background).ImageSource is BitmapSource image &&
                    image.PixelWidth==bounds.Width && image.PixelHeight==bounds.Height;
                var pin=FindButton(toolbar,"贴图置顶") ?? throw new Exception("Missing pin button");
                pin.RaiseEvent(new RoutedEventArgs(Button.ClickEvent,pin));
            }
            if(capture!=null || watch.Elapsed.TotalSeconds>8){timer.Stop();loop.Continue=false;}
        };
        timer.Start();
        main.Capture(delay:1);
        var other=monitors.FirstOrDefault(m=>m.DeviceName!=target.DeviceName);
        try
        {
            if(other!=null)System.Windows.Forms.Cursor.Position=new System.Drawing.Point(other.Bounds.Left+10,other.Bounds.Top+10);
            System.Windows.Threading.Dispatcher.PushFrame(loop);
        }
        finally { if(other!=null)System.Windows.Forms.Cursor.Position=originalPointer; }
        if(!ready)throw new Exception("Countdown did not select the pointer monitor with the annotation toolbar");
        if(revealed || !app.Windows.OfType<Window>().Any(w=>w.IsVisible && w.Topmost && w is not CaptureWindow))
            throw new Exception("Pinning must show the pin and leave hidden application windows hidden");
        Console.WriteLine("PASS cancellable countdown selects the pointer monitor and captures only the original monitor for editing");
    }
    private static void CheckSelectionEscape()
    {
        var app=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
        var screen=System.Windows.Forms.Screen.FromPoint(System.Windows.Forms.Cursor.Position);
        var image=CaptureWindow.Grab(screen.Bounds);
        var input=new TextBox();
        var previous=new Window { Content=input };
        previous.Show();
        foreach(bool drag in new[]{false,true})
        {
            previous.Activate();
            input.Focus();
            var capture=new CaptureWindow(screen.Bounds,screen,image);
            capture.Show();
            app.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
            var canvas=capture.SelectionCanvas;
            if(!canvas.IsKeyboardFocused)throw new Exception("Selection did not take keyboard focus");
            if(drag)
            {
                canvas.RaiseEvent(new MouseButtonEventArgs(Mouse.PrimaryDevice,Environment.TickCount,MouseButton.Left)
                    { RoutedEvent=UIElement.PreviewMouseLeftButtonDownEvent });
                if(!canvas.IsMouseCaptured)throw new Exception("Selection did not capture the mouse");
            }
            var escape=new KeyEventArgs(Keyboard.PrimaryDevice,PresentationSource.FromVisual(canvas)!,Environment.TickCount,Key.Escape)
                { RoutedEvent=Keyboard.PreviewKeyDownEvent };
            canvas.RaiseEvent(escape);
            if(!escape.Handled || capture.IsVisible || canvas.IsMouseCaptured)
                throw new Exception("Escape must close the selection and release the mouse");
        }
        previous.Close();
        Console.WriteLine("PASS Escape cancels selection before clicking and while holding the mouse");
    }
    private static void CheckCaptureHints()
    {
        var type=typeof(App).Assembly.GetType("VOFELO.CaptureKeys")!;
        var tip=(Grid)type.GetMethod("Tip")!.Invoke(null,null)!;
        static bool Outlined(object? label)=>label?.GetType().GetProperty("HasOutline")?.GetValue(label) is true;
        var caps=tip.Children.OfType<StackPanel>().SelectMany(row=>row.Children.OfType<Border>()).ToArray();
        var descriptions=tip.Children.OfType<Control>().ToArray();
        if(tip.IsHitTestVisible || caps.Length!=11 || caps.Any(cap=>!Outlined(cap.Child)) ||
            descriptions.Length!=4 || descriptions.Any(label=>!Outlined(label) || Grid.GetColumn(label)!=1 || label.HorizontalAlignment!=HorizontalAlignment.Left))
            throw new Exception("Capture hints must have outlined keycaps and left-aligned outlined descriptions");
        var modes=(Grid)type.GetMethod("AddModeHints",BindingFlags.NonPublic|BindingFlags.Static)!.Invoke(null,new object?[]{tip})!;
        var labels=modes.Children.OfType<StackPanel>().Single();
        var modeCaps=modes.Children.OfType<Border>().Concat(labels.Children.OfType<Border>()).ToArray();
        var counts=new int[tip.RowDefinitions.Count];
        foreach(var keys in tip.Children.OfType<StackPanel>())counts[Grid.GetRow(keys)]=keys.Children.Count;
        counts[Grid.GetRow(modes)]=modeCaps.Length;
        if(!counts.SequenceEqual(new[]{4,4,2,2,1}))throw new Exception("Hint rows must be ordered by descending key count");
        var sharedLabel=modes.Children.OfType<Control>().Single();
        static string? Caption(UIElement label)=>label.GetType().GetProperty("Text")?.GetValue(label) as string;
        if(labels.HorizontalAlignment!=HorizontalAlignment.Right || Grid.GetColumn(labels)!=0 ||
            !modeCaps.Select(cap=>Caption(cap.Child)).SequenceEqual(new[]{"L","G"}) || modeCaps.Any(cap=>!Outlined(cap.Child)) ||
            Grid.GetColumn(sharedLabel)!=1 || sharedLabel.HorizontalAlignment!=HorizontalAlignment.Left ||
            !Outlined(sharedLabel) || Caption(sharedLabel)!="截长图/录制")
            throw new Exception("Long capture and recording must share a row with outlined hints");
        Console.WriteLine("PASS outlined capture keycaps, descriptions and shared L/G hint row");
    }
    static System.Windows.Media.Imaging.BitmapSource BitmapSourceForTest()=>System.Windows.Media.Imaging.BitmapSource.Create(100,100,96,96,PixelFormats.Bgra32,null,new byte[40000],400);
    private static void CheckCrop()
    {
        var app=new App();
        app.InitializeComponent();
        foreach(var longImage in new[]{false,true})
        {
            var editor=new EditorWindow(BitmapSourceForTest(),_=>{},_=>{},longImage:longImage);
            editor.Show();
            const BindingFlags flags=BindingFlags.Instance|BindingFlags.NonPublic;
            var type=typeof(EditorWindow);
            var canvas=(Canvas)type.GetField("canvas",flags)!.GetValue(editor)!;
            var shape=new System.Windows.Shapes.Rectangle {Width=16,Height=8,Fill=Brushes.Red};
            Canvas.SetLeft(shape,20);Canvas.SetTop(shape,30);canvas.Children.Add(shape);
            object? Call(string name,params object[] args)=>type.GetMethod(name,flags|BindingFlags.DeclaredOnly)!.Invoke(editor,args);
            var cropField=type.GetField("cropButton",flags)!;
            var cropButton=(Button)cropField.GetValue(editor)!;
            void CheckHighlight(bool active)
            {
                cropButton.ApplyTemplate();
                var frame=(Border)cropButton.Template.FindName("Frame",cropButton);
                if(System.Windows.Controls.Primitives.Selector.GetIsSelected(cropButton)!=active ||
                    (((SolidColorBrush)frame.Background).Color==Palette.Selected.Color)!=active ||
                    (((SolidColorBrush)cropButton.Foreground).Color==Palette.AccentText.Color)!=active)
                    throw new Exception("Crop button highlight does not follow crop mode");
            }
            type.GetProperty("CropWindows",flags)!.SetValue(editor,new[]{new Rect(24,20,48,55),new Rect(-10,0,100,88)});
            cropButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            CheckHighlight(true);
            Int32Rect PreviewBounds()
            {
                var border=type.GetField("cropFrame",flags)!.GetValue(editor)!;
                return (Int32Rect)border.GetType().GetProperty("Bounds",flags)!.GetValue(border)!;
            }
            Call("RecommendCrop",new Point(5,15));
            if(PreviewBounds()!=new Int32Rect(0,0,90,88))throw new Exception("Crop recommendation outside image bounds");
            Call("RecommendCrop",new Point(40,40));
            if(PreviewBounds()!=new Int32Rect(24,20,48,55))throw new Exception("Front window did not win crop recommendation");
            Call("StartCropDrag",new Point(40,40));
            Call("RecommendCrop",new Point(95,95));
            if(PreviewBounds()!=new Int32Rect(24,20,48,55))throw new Exception("Locked crop changed on hover");
            if(!(bool)Call("CancelCrop")!)throw new Exception("Crop button did not enter crop mode");
            CheckHighlight(false);
            var before=(BitmapSource)Call("Export")!;
            var bounds=new Int32Rect(15,25,45,50);
            var expected=ScrollStitcher.Read(new CroppedBitmap(before,bounds));
            cropButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Call("RecommendCrop",new Point(95,95));
            if(PreviewBounds()!=new Int32Rect(0,0,100,100))throw new Exception("Desktop fallback did not cover image");
            if((bool)Call("StartCropDrag",new Point(90,92))!)throw new Exception("Crop interior started a new selection");
            if(!(bool)Call("StartCropDrag",new Point(0,0))!)throw new Exception("Missing full-image crop corner");
            Call("DragCrop",new Point(15,25));
            if(!(bool)Call("StartCropDrag",new Point(100,100))!)throw new Exception("Missing opposite crop corner");
            Call("DragCrop",new Point(60,75));
            CheckHighlight(true);
            if(canvas.Width!=100 || canvas.Height!=100)throw new Exception("Border drag applied crop prematurely");
            canvas.UpdateLayout();
            var overlay=(FrameworkElement)type.GetField("cropFrame",flags)!.GetValue(editor)!;
            var preview=new RenderTargetBitmap(100,100,96,96,PixelFormats.Pbgra32);
            preview.Render(overlay);
            var pixels=new byte[100*100*4];
            preview.CopyPixels(pixels,400,0);
            int outside=4*(10*100+10),inside=4*(45*100+35);
            if(pixels[outside+3] is 0 or 255 || pixels[outside]==0 || pixels[outside]!=pixels[outside+1] ||
                pixels[outside]!=pixels[outside+2] || pixels[inside+3]!=0 ||
                !Enumerable.Range(0,10000).Any(i=>pixels[4*i+2]==255 && pixels[4*i+1]==140 && pixels[4*i]==0))
                throw new Exception("Crop preview must show an orange frame, a neutral gray mask and a clear interior");
            cropButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            CheckHighlight(false);
            void Verify()
            {
                var result=(BitmapSource)Call("Export")!;
                if(result.PixelWidth!=45 || result.PixelHeight!=50 || !ScrollStitcher.Read(result).SequenceEqual(expected) ||
                    !canvas.Children.Contains(shape))throw new Exception("Crop lost annotation geometry or pixels");
            }
            Verify();Call("Undo");
            if(!ScrollStitcher.Read((BitmapSource)Call("Export")!).SequenceEqual(ScrollStitcher.Read(before)))throw new Exception("Crop undo failed");
            Call("Redo");Verify();editor.Close();
        }
        Console.WriteLine("PASS crop mode, cancellation, editable annotations, pixel export, undo and redo for screenshot and long image");
    }
    [STAThread] static void Main(string[] args)
    {
        if(args.Contains("--developer")) { DeveloperChecks.Run(); return; }
        if(args.Contains("--speech-window")) { SpeechWindowCheck.Run(); return; }
        if(args.SequenceEqual(new[] {"--theme"})) { ThemeChecks.Run(); return; }
        if(args.SequenceEqual(new[] {"--translation-monitors"})) { TranslationMonitorChecks.Run(); return; }
        if(args.SequenceEqual(new[] {"--ocr-monitors"})) { TranslationMonitorChecks.CheckOcr(); return; }
        if(args.SequenceEqual(new[] {"--popup-focus"})) { PopupChecks.Run(); return; }
        if(args.Length==3 && args[0]=="--candidate-bundle") { CandidateChecks.CheckBundle(args[1],args[2]); return; }
        if(args.Length==3 && args[0]=="--candidate") { CandidateChecks.Run(args[1],args[2]); return; }
        if(args.Contains("--recording")) { RecordingChecks.Run(); return; }
        if(args.Contains("--recording-limits")) { RecordingChecks.CheckLimits().GetAwaiter().GetResult(); return; }
        if(args.Contains("--long-outline"))
        {
            var outlineApp=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
            outlineApp.Resources.MergedDictionaries.Add(new ResourceDictionary { Source=new Uri("/VOFELO;component/Assets/FluentIcons.xaml",UriKind.Relative) });
            var type=typeof(CaptureWindow).Assembly.GetType("VOFELO.LongCaptureWindow")!;
            Action<BitmapSource> ignore=_=>{};
            foreach(var monitor in System.Windows.Forms.Screen.AllScreens)
            {
                var region=monitor.Bounds;
                var session=(Window)Activator.CreateInstance(type,region,CaptureWindow.Grab(region),ignore,ignore)!;
                try
                {
                    session.Show();
                    session.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
                    var outline=(Window)type.GetField("outline",BindingFlags.NonPublic|BindingFlags.Instance)!.GetValue(session)!;
                    var border=(Border)outline.Content;
                    var start=border.PointToScreen(new Point());
                    var end=border.PointToScreen(new Point(border.ActualWidth,border.ActualHeight));
                    if(!outline.IsVisible || border.BorderThickness.Left<=0 ||
                        Math.Round(start.X)!=region.Left || Math.Round(start.Y)!=region.Top ||
                        Math.Round(end.X)!=region.Right || Math.Round(end.Y)!=region.Bottom)
                        throw new Exception($"Full-screen long capture outline is outside {region}: {start} to {end}");
                }
                finally { session.Close(); }
            }
            Console.WriteLine("PASS full-screen long capture outline on each connected monitor");
            return;
        }
        if(args.Contains("--capture-hints")) { CheckCaptureHints(); return; }
        if(args.Contains("--extended-capture")) { ExtendedCaptureCheck.Run(); return; }
        if(args.Contains("--delay-picker")) { CheckDelayPicker(); return; }
        if(args.Contains("--services-page")) { PluginChecks.CheckServicesPage(); return; }
        if(args.Contains("--plugin-drag")) { PluginDragCheck.Run(); return; }
        if(args.Contains("--crop")) { CheckCrop(); return; }
        if(args.Contains("--delayed-capture")) { CheckDelayedCapture(); return; }
        if(args.Contains("--selection-escape")) { CheckSelectionEscape(); return; }
        if(args.Contains("--ocr-plugins")) { PluginChecks.Run(args.SkipWhile(a=>a!="--paddle-package").Skip(1).FirstOrDefault()); return; }
        if(args.Contains("--auto-scroll")) { ScrollStitchChecks.CheckAutoScroll(); return; }
        if(args.Contains("--fullscreen-auto-scroll")) { ScrollStitchChecks.CheckAutoScroll(fullscreen:true); return; }
        if(args.Contains("--delayed-auto-scroll")) { DelayedScrollCheck.Run(); return; }
        if(args.Contains("--delayed-l-scroll")) { DelayedScrollCheck.Run(keyboard:true); return; }
        if (args.Contains("--long-capture")) { ScrollStitchChecks.Run(); return; }
        if(args.Contains("--tooltip"))
        {
            // Pump a real dispatcher without starting the tray or the single-instance host.
            _=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
            System.Runtime.CompilerServices.RuntimeHelpers.RunClassConstructor(typeof(App).TypeHandle);
            CheckToolTipLifetime();
            CheckPopupHoverTip();
            return;
        }
        if(args.Contains("--pin-scale"))
        {
            var host=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
            host.Resources.MergedDictionaries.Add(new ResourceDictionary { Source=new Uri("/VOFELO;component/Assets/FluentIcons.xaml",UriKind.Relative) });
            host.Resources.Add("DropdownMenuItem",new Style(typeof(MenuItem)));
            const int width=320,height=8000;
            var bitmap=BitmapSource.Create(width,height,96,96,PixelFormats.Bgra32,null,new byte[width*height*4],width*4);
            var area=System.Windows.Forms.Screen.FromPoint(System.Windows.Forms.Cursor.Position).WorkingArea;
            EditorWindow.Pin(bitmap,new Rect(area.Left+40,area.Top+40,width,height));
            var pin=host.Windows.OfType<Window>().Single();
            var pinLayout=(Grid)pin.Content;
            var image=(Image)((Grid)((Border)pinLayout.Children[0]).Child).Children[0];
            pin.UpdateLayout();
            var topLeft=image.PointToScreen(new Point());
            var bottomRight=image.PointToScreen(new Point(image.ActualWidth,image.ActualHeight));
            if(topLeft.X<area.Left || topLeft.Y<area.Top || bottomRight.X>area.Right+1 ||
                bottomRight.Y>area.Bottom+1 ||
                Math.Abs((bottomRight.X-topLeft.X)-(bottomRight.Y-topLeft.Y)*width/height)>1)
                throw new Exception($"Initial thumbnail {topLeft}..{bottomRight}, monitor {area}, window {pin.Width}x{pin.Height}");
            void CheckScale()
            {
                // Wait for the coalesced resize and WPF layout.
                var frame=new System.Windows.Threading.DispatcherFrame();
                var timer=new System.Windows.Threading.DispatcherTimer { Interval=TimeSpan.FromMilliseconds(150) };
                timer.Tick+=(_,_)=>{timer.Stop();frame.Continue=false;};timer.Start();
                System.Windows.Threading.Dispatcher.PushFrame(frame);
                pin.UpdateLayout();
                var a=image.PointToScreen(new Point());
                var b=image.PointToScreen(new Point(image.ActualWidth,image.ActualHeight));
                var windowExtent=pin.PointToScreen(new Point(pin.ActualWidth,pin.ActualHeight))-pin.PointToScreen(new Point());
                if(Math.Abs(b.X-a.X-width)>1 || Math.Abs(b.Y-a.Y-height)>1 || windowExtent.Y<height)
                    throw new Exception($"Pinned image is {b.X-a.X} x {b.Y-a.Y} physical pixels");
            }
            image.RaiseEvent(new MouseWheelEventArgs(Mouse.PrimaryDevice,Environment.TickCount,120*80){ RoutedEvent=UIElement.MouseWheelEvent });
            CheckScale();
            image.RaiseEvent(new MouseWheelEventArgs(Mouse.PrimaryDevice,Environment.TickCount,-120){ RoutedEvent=UIElement.MouseWheelEvent });
            image.ContextMenu.Items.OfType<MenuItem>().Single(i=>Equals(i.Header,"恢复原始大小")).RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
            CheckScale();
            var drag=typeof(EditorWindow).GetMethod("PositionDraggedPin",BindingFlags.Static|BindingFlags.NonPublic)!;
            var offset=new System.Drawing.Point(24,500);
            foreach(int y in new[]{area.Top+300,area.Top+200,area.Top+100,area.Top+600})
            {
                var cursor=new System.Drawing.Point(area.Left+200,y);
                drag.Invoke(null,new object[]{pin,cursor,offset});
                var origin=pin.PointToScreen(new Point());
                if(Math.Abs(origin.Y-(cursor.Y-offset.Y))>1 || Math.Abs(origin.X-(cursor.X-offset.X))>1)
                    throw new Exception($"Pin stopped at {origin} while dragging past top edge");
            }
            pin.Close();
            EditorWindow.Pin(BitmapSourceForTest(),new Rect(area.Left+40,area.Top+40,100,100));
            var smallPin=host.Windows.OfType<Window>().Single();
            var smallChrome=(Grid)smallPin.Content;
            var smallImage=(Image)((Grid)((Border)smallChrome.Children[0]).Child).Children[0];
            var edit=smallImage.ContextMenu.Items.OfType<MenuItem>().Single(i=>Equals(i.Header,"显示编辑操作栏"));
            edit.IsChecked=true;
            edit.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
            var smallPopup=(System.Windows.Controls.Primitives.Popup)smallChrome.GetType().GetField("toolbarPopup",BindingFlags.Instance|BindingFlags.NonPublic)!.GetValue(smallChrome)!;
            var bar=(FrameworkElement)smallPopup.Child;
            foreach(int y in new[]{area.Bottom-72,area.Top+60,area.Bottom-20})
            {
                drag.Invoke(null,new object[]{smallPin,new System.Drawing.Point(area.Left+40,y),new System.Drawing.Point()});
                smallPin.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
                var start=bar.PointToScreen(new Point());
                var end=bar.PointToScreen(new Point(bar.ActualWidth,bar.ActualHeight));
                if(start.Y<area.Top || end.Y>area.Bottom+1 || (y==area.Top+60 ? start.Y<=y+100 : end.Y>y+12))
                    throw new Exception($"Dragged pin toolbar at {start}..{end} for pin y={y}, work area {area}");
            }
            smallPin.Close();
            Console.WriteLine("PASS dragged toolbar moves above and below the pin within the monitor work area");
            Console.WriteLine("PASS wheel and restore: entire pinned window contains 320 x 8000 physical pixels");
            return;
        }
        var app=new App();app.InitializeComponent();
        if(typeof(App).Assembly.GetName().Name!="VOFELO")throw new Exception("application assembly name");
        using(var iconStream=Application.GetResourceStream(new Uri("/VOFELO;component/Assets/AppIcon.ico",UriKind.Relative)).Stream)
        {
            var icon=new System.Windows.Media.Imaging.IconBitmapDecoder(iconStream,System.Windows.Media.Imaging.BitmapCreateOptions.PreservePixelFormat,System.Windows.Media.Imaging.BitmapCacheOption.OnLoad);
            if(icon.Frames.Count!=7)throw new Exception("application icon must contain seven sizes");
        }
        var branded=new Window {Style=(Style)app.FindResource(typeof(Window))};if(branded.Icon==null)throw new Exception("window icon not set");branded.Close();
        Console.WriteLine("PASS VOFELO assembly and embedded multi-size application/window icon");
        var nativeIconType=Type.GetType("System.Drawing.Icon, System.Drawing.Common",true)!;
        using(var nativeIcon=(IDisposable)Activator.CreateInstance(nativeIconType,new object[] {Path.GetFullPath("src/VOFELO/Assets/AppIcon.ico"),32,32})!)
        using(var bitmap=(IDisposable)nativeIconType.GetMethod("ToBitmap")!.Invoke(nativeIcon,null)!)
        {
            var getPixel=bitmap.GetType().GetMethod("GetPixel")!;int noisy=0;
            for(int y=0;y<32;y++)for(int x=0;x<32;x++)
            {
                var color=getPixel.Invoke(bitmap,new object[] {x,y})!;int argb=(int)color.GetType().GetMethod("ToArgb")!.Invoke(color,null)!;
                int red=(argb>>16)&255,green=(argb>>8)&255,blue=argb&255;
                if(Math.Max(red,Math.Max(green,blue))-Math.Min(red,Math.Min(green,blue))>40)noisy++;
            }
            if(noisy>100)throw new Exception("native tray icon decoding produced colored noise");
        }
        Console.WriteLine("PASS native 32px tray icon decoding matches the neutral artwork");
        int count=0;
        foreach(var file in Directory.GetFiles("src/VOFELO/Assets/Fluent","*.svg"))
        {
            var geometry=(Geometry)app.FindResource("Fluent."+Path.GetFileNameWithoutExtension(file));
            if(geometry.Bounds.IsEmpty || geometry.Bounds.Width<=0)throw new Exception(file);
            count++;
        }
        Console.WriteLine($"PASS {count} native Fluent resources load with nonempty bounds");
        var icons=typeof(App).Assembly.GetType("VOFELO.Icons")!;
        var method=icons.GetMethod("Button",BindingFlags.Static|BindingFlags.NonPublic)!;
        foreach(var label in new[] { "复制", "保存", "OCR", "撤回", "重做", "贴图置顶", "取消" })
        {
            var button=(Button)method.Invoke(null,new object[] { label,true })!;
            if((string)button.ToolTip!=label || AutomationProperties.GetName(button)!=label)throw new Exception(label);
            button.Style=(Style)app.FindResource(typeof(Button));button.ApplyTemplate();
            if(button.Template.FindName("Frame",button) is not Border frame || frame.CornerRadius!=new CornerRadius(6))throw new Exception("buttons must use the shared rectangular style");
        }
        Console.WriteLine("PASS icon-only actions preserve tooltip and accessible names");
        var warning=new Button { Style=(Style)app.FindResource("WarningButton") };warning.ApplyTemplate();
        Console.WriteLine("PASS Fluent warning template loads");
        var editor=new EditorWindow(BitmapSourceForTest(),_=>{},_=>{});
        Button FindButton(DependencyObject parent,string tooltip)
        {
            foreach(var child in LogicalTreeHelper.GetChildren(parent))
            {
                if(child is Button button && button.ToolTip as string==tooltip)return button;
                if(child is DependencyObject dependency) { try { return FindButton(dependency,tooltip); } catch(InvalidOperationException) { } }
            }
            if(parent is EditorWindow) return FindButton(((System.Windows.Controls.Primitives.Popup)typeof(EditorWindow).GetField("toolSettingsPopup",BindingFlags.Instance|BindingFlags.NonPublic)!.GetValue(parent)!).Child,tooltip);
            throw new InvalidOperationException(tooltip);
        }
        void Click(string tooltip)=>FindButton(editor,tooltip).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        object Field(string name)=>typeof(EditorWindow).GetField(name,BindingFlags.Instance|BindingFlags.NonPublic)!.GetValue(editor)!;
        foreach(var tool in new[] { "矩形","椭圆","箭头","直线","虚线","书写","文字","标号","马赛克" })
        {
            Click(tool);if(((ComboBox)Field("tools")).SelectedItem?.ToString()!=tool)throw new Exception(tool);
        }
        Click("文字");
        var fontButton=(Button)Field("fontSizePicker");
        fontButton.GetType().GetProperty("SelectedSize")!.SetValue(fontButton,48);
        if((double)Field("annotationFontSize")!=48)throw new Exception("font size not applied");
        var colorButton=FindButton(editor,"标注颜色");
        var presets=colorButton.ContextMenu.Items.OfType<MenuItem>().Where(item=>item.Tag is Color).ToArray();
        if(presets.Length!=19 || presets.Select(item=>item.Tag).Distinct().Count()!=19)throw new Exception("missing palette colors");
        foreach(var preset in presets)
        {
            preset.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
            var applied=(SolidColorBrush)((Border)colorButton.Content).Background;
            if(applied.Color!=(Color)preset.Tag || !preset.IsChecked || presets.Count(item=>item.IsChecked)!=1)
                throw new Exception("palette selection did not update the swatch");
        }
        CheckScreenColorPicker();
        Click("箭头");var lineButton=FindButton(editor,"线条粗细");((MenuItem)lineButton.ContextMenu.Items[2]).RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        if(((ComboBox)Field("widths")).SelectedItem?.ToString()!="8")throw new Exception("line width not applied");
        if(fontButton.IsEnabled || !lineButton.IsEnabled)throw new Exception("tool option state");
        Console.WriteLine("PASS nine tool buttons, independent font size, color and line-width menus update drawing settings");
        Click("文字");
        var family=FindButton(editor,"标注字体");
        family.ContextMenu.RaiseEvent(new RoutedEventArgs(ContextMenu.OpenedEvent));
        if(family.ContextMenu.Items.Count==0)throw new Exception("installed fonts missing");
        var chosen=(MenuItem)family.ContextMenu.Items[0];chosen.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        var selectedFont=(FontFamily)Field("annotationFontFamily");
        if(selectedFont.Source!=(string)chosen.Header)throw new Exception("font selection not applied");
        typeof(EditorWindow).GetMethod("StartText",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(editor,new object[] { new Point(10,10) });
        var input=(TextBox)Field("textEditor");
        if(input.Text.Length!=0 || Canvas.GetLeft(input)!=10)throw new Exception("text must start empty at chosen position");
        input.Text="测试标注\nSecond line";
        typeof(EditorWindow).GetMethod("CommitText",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(editor,null);
        var drawingCanvas=(Canvas)Field("canvas");var annotation=(Control)drawingCanvas.Children[drawingCanvas.Children.Count-1];
        if((string?)annotation.GetType().GetProperty("Text")!.GetValue(annotation)!=input.Text || annotation.FontFamily.Source!=selectedFont.Source || annotation.FontSize!=48)throw new Exception("text commit lost content or style");
        foreach(var child in drawingCanvas.Children)if(child is TextBox)throw new Exception("input border must not be exported");
        var popup=(System.Windows.Controls.Primitives.Popup)Field("toolSettingsPopup");
        var row=(StackPanel)((ScrollViewer)((Border)popup.Child).Child).Content;
        if(row.Orientation!=Orientation.Horizontal)throw new Exception("properties must occupy one row");
        Console.WriteLine("PASS single-row properties, installed font selection and position-first multiline text commit");
        var arrowMethod=typeof(EditorWindow).GetMethod("ArrowGeometry",BindingFlags.Static|BindingFlags.NonPublic)!;
        foreach(double thickness in new[] {2d,4d,8d,16d})
        foreach(var end in new[] {new Point(90,50),new Point(50,90),new Point(90,90),new Point(11,11)})
        {
            var geometry=(Geometry)arrowMethod.Invoke(null,new object[] {new Point(10,10),end,thickness})!;
            if(geometry.IsEmpty() || geometry.GetArea()<=0 || double.IsNaN(geometry.Bounds.Width))throw new Exception("invalid thick/short arrow");
        }
        Console.WriteLine("PASS arrows at 2/4/8/16px in horizontal, vertical, diagonal and short directions");
        Click("矩形");
        Click("使用当前颜色填充内部");if(!(bool)Field("fillShapes"))throw new Exception("fill setting not applied");
        Click("使用当前颜色填充内部");if((bool)Field("fillShapes"))throw new Exception("outline setting not applied");
        foreach(MenuItem sizeOption in fontButton.ContextMenu.Items)if(sizeOption.IsCheckable || sizeOption.Style!=(Style)app.FindResource("DropdownMenuItem"))throw new Exception("font size must use the shared plain dropdown style");
        if(annotation.Background!=Brushes.Transparent)throw new Exception("text needs rectangular hit area for movement");        void SetField(string name,object value)=>typeof(EditorWindow).GetField(name,BindingFlags.Instance|BindingFlags.NonPublic)!.SetValue(editor,value);
        foreach(UIElement target in new UIElement[] { new System.Windows.Shapes.Rectangle(),new System.Windows.Shapes.Path(),annotation })
        {
            SetField("movingAnnotation",target);SetField("dragStart",new Point(10,10));SetField("dragOffset",new Point(0,0));SetField("dragBounds",new Rect(10,10,20,20));
            typeof(EditorWindow).GetMethod("MoveAnnotation",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(editor,new object[] { new Point(20,25) });
            var offset=(TranslateTransform)target.RenderTransform;if(offset.X!=10 || offset.Y!=15)throw new Exception("annotation drag offset");
            typeof(EditorWindow).GetMethod("MoveAnnotation",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(editor,new object[] { new Point(1000,1000) });
            offset=(TranslateTransform)target.RenderTransform;if(offset.X!=70 || offset.Y!=70)throw new Exception("annotation drag boundary");
        }
        SetField("movingAnnotation",null!);
        Console.WriteLine("PASS shape, arrow and text movement preserves geometry and clamps to image bounds");
        typeof(EditorWindow).GetMethod("StartText",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(editor,new object[] {new Point(5,5)});
        ((TextBox)Field("textEditor")).Text="pending";
        var down=new System.Windows.Input.MouseButtonEventArgs(System.Windows.Input.Mouse.PrimaryDevice,0,System.Windows.Input.MouseButton.Left) { RoutedEvent=UIElement.MouseLeftButtonDownEvent };
        annotation.RaiseEvent(down);
        if(Field("movingAnnotation")!=annotation || !down.Handled)throw new Exception("existing text click must begin moving, not create another text input");
        SetField("movingAnnotation",null!);
        Console.WriteLine("PASS existing text click starts movement even with pending text input");
        void Invoke(string name,params object[] args)=>typeof(EditorWindow).GetMethod(name,BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(editor,args);
        foreach(UIElement item in new UIElement[] {new System.Windows.Shapes.Rectangle {Width=10,Height=10},new System.Windows.Shapes.Path(),new TextBlock {Text="Delete test"}})
        {
            drawingCanvas.Children.Add(item);Invoke("MakeMovable",item);
            var above=new TextBlock {Text="above"};drawingCanvas.Children.Add(above);
            int order=drawingCanvas.Children.IndexOf(item);Invoke("SelectAnnotation",item);Invoke("DeleteSelected");
            if(drawingCanvas.Children.Contains(item)||!drawingCanvas.Children.Contains(above))throw new Exception("delete selected must preserve other annotations");
            Invoke("Undo");if(drawingCanvas.Children.IndexOf(item)!=order)throw new Exception("undo delete must restore original stacking order");
            Invoke("Redo");if(drawingCanvas.Children.Contains(item))throw new Exception("redo delete failed");
            Invoke("Undo");Invoke("Undo");if(drawingCanvas.Children.Contains(item))throw new Exception("undo creation after undo deletion failed");
            Invoke("Redo");if(drawingCanvas.Children.IndexOf(item)!=order)throw new Exception("redo creation stacking order");
            drawingCanvas.Children.Remove(item);drawingCanvas.Children.Remove(above);
        }
        Invoke("SelectAnnotation",new object[] {null!});int before=drawingCanvas.Children.Count;Invoke("DeleteSelected");
        if(before!=drawingCanvas.Children.Count)throw new Exception("delete without selection changed image");
        Console.WriteLine("PASS selected shapes, arrows and text delete with undo/redo and original stacking order; no selection is a no-op");
        ((ComboBox)Field("tools")).SelectedIndex=8;
        int mosaicBefore=drawingCanvas.Children.Count;
        var click=new System.Windows.Input.MouseButtonEventArgs(System.Windows.Input.Mouse.PrimaryDevice,0,System.Windows.Input.MouseButton.Left) { RoutedEvent=UIElement.MouseLeftButtonDownEvent,Source=drawingCanvas };
        Invoke("Begin",drawingCanvas,click);
        var mosaic=(System.Windows.Shapes.Shape)Field("drawing");
        if(mosaic.Stroke!=null && mosaic.Stroke!=Brushes.Transparent)throw new Exception("mosaic starts with a visible stroke");
        Invoke("FinishDrawing");
        if(drawingCanvas.Children.Count!=mosaicBefore)throw new Exception("single-click mosaic left a dot");
        Invoke("Begin",drawingCanvas,click);mosaic=(System.Windows.Shapes.Shape)Field("drawing");mosaic.Width=1;mosaic.Height=1;Invoke("FinishDrawing");
        if(drawingCanvas.Children.Count!=mosaicBefore)throw new Exception("tiny mosaic left a dot");
        Invoke("Begin",drawingCanvas,click);mosaic=(System.Windows.Shapes.Shape)Field("drawing");Invoke("UpdateMosaic",mosaic,new Point(30,30));Invoke("FinishDrawing");
        if(!drawingCanvas.Children.Contains(mosaic))throw new Exception("valid mosaic discarded");Invoke("Undo");
        if(drawingCanvas.Children.Count!=mosaicBefore)throw new Exception("valid mosaic undo failed");
        Console.WriteLine("PASS mosaic has no initial red stroke; click and tiny regions are discarded; valid regions remain undoable");
        Click("文字");Click("斜体");Click("文字描边");Click("加粗");
        Invoke("StartText",new Point(10,10));((TextBox)Field("textEditor")).Text="Styled";Invoke("CommitText");
        var styled=(Control)drawingCanvas.Children[drawingCanvas.Children.Count-1];
        if(styled.FontStyle!=FontStyles.Italic || styled.FontWeight!=FontWeights.Bold || !(bool)styled.GetType().GetProperty("HasOutline")!.GetValue(styled)!)throw new Exception("text style not committed");
        double textSize=(double)Field("annotationFontSize");Click("标号");fontButton.GetType().GetProperty("SelectedSize")!.SetValue(fontButton,32);
        if((double)Field("numberFontSize")!=32 || (double)Field("annotationFontSize")!=textSize)throw new Exception("number size must not overwrite text size");
        if(FindButton(editor,"标注字体").Visibility!=Visibility.Collapsed || ((FrameworkElement)FindButton(editor,"加粗").Parent).Visibility!=Visibility.Collapsed)throw new Exception("numbers must not expose font or style controls");
        Invoke("Begin",drawingCanvas,click);
        var numberLabel=(TextBlock)drawingCanvas.Children[drawingCanvas.Children.Count-1];
        if(numberLabel.FontSize!=32 || numberLabel.FontStyle!=FontStyles.Normal || numberLabel.FontWeight!=FontWeights.Bold || numberLabel.FontFamily.Source!="Microsoft YaHei UI")throw new Exception("number inherited text formatting");
        var textType=styled.GetType();
        byte[] DrawText(bool outline,int size=24)
        {
            var visual=(Control)Activator.CreateInstance(textType)!;textType.GetProperty("Text")!.SetValue(visual,"Hi");textType.GetProperty("HasOutline")!.SetValue(visual,outline);visual.FontFamily=new FontFamily("Arial");visual.FontSize=size;visual.FontWeight=FontWeights.Normal;visual.Foreground=Brushes.Red;visual.Width=90;visual.Height=50;
            visual.Measure(new Size(90,50));visual.Arrange(new Rect(0,0,90,50));visual.UpdateLayout();
            var bitmap=new System.Windows.Media.Imaging.RenderTargetBitmap(90,50,96,96,PixelFormats.Pbgra32);bitmap.Render(visual);var data=new byte[90*50*4];bitmap.CopyPixels(data,90*4,0);return data;
        }
        var plain=DrawText(false);var outlined=DrawText(true);bool differs=false;for(int i=0;i<plain.Length;i++)if(plain[i]!=outlined[i]) { differs=true;break; }
        if(!differs)throw new Exception("outline must affect actual rendered output");
        int RedPixels(byte[] pixels) {int count=0;for(int i=0;i<pixels.Length;i+=4)if(pixels[i+2]>40 && pixels[i+2]>pixels[i]+30 && pixels[i+2]>pixels[i+1]+30)count++;return count;}
        foreach(int size in new[] {12,16,24,32,48})
        {
            int fillCount=RedPixels(DrawText(false,size)),outlineFillCount=RedPixels(DrawText(true,size));
            if(fillCount==0 || outlineFillCount<fillCount*0.75)throw new Exception("outline covered selected text color at size "+size);
        }
        Console.WriteLine("PASS outline preserves selected fill color for normal-weight text at 12/16/24/32/48px");
        Console.WriteLine("PASS text bold/italic/outline rendering and numbers limited to independent size and color");
        if(popup.PlacementTarget!=(UIElement)Field("InlineBar") || popup.Placement!=System.Windows.Controls.Primitives.PlacementMode.Custom)throw new Exception("properties must anchor to the primary toolbar");
        foreach(var tool in new[] {"形状","线条","书写","文字","标号","马赛克"}) { Click(tool);var frame=(Border)popup.Child;if(frame.Height!=68 || !double.IsNaN(frame.Width))throw new Exception("property height must match while width fits content"); }
        if(!popup.StaysOpen)throw new Exception("properties must remain open during drawing");
        foreach(string mode in new[] {"画笔","矩形","椭圆"})
        foreach(string style in new[] {"像素化","模糊","纯色遮挡"})
        {
            Click("马赛克");Click("马赛克 形状 · "+mode);Click("马赛克 样式 · "+style);if(FindButton(editor,"马赛克 形状 · "+mode).Content is string || FindButton(editor,"马赛克 样式 · "+style).Content is string)throw new Exception("mosaic options must be icon-only");if((string)Field("mosaicMode")!=mode || (string)Field("mosaicStyle")!=style)throw new Exception("expanded mosaic choices not applied");
            Invoke("Begin",drawingCanvas,click);var region=(System.Windows.Shapes.Path)Field("drawing");Invoke("UpdateMosaic",region,new Point(50,40));Invoke("FinishDrawing");
            if(region.Data==null || region.Data.GetArea()<=0 || region.Fill==null || region.Stroke!=null)throw new Exception("invalid mosaic "+mode+style);
            if(style=="纯色遮挡" && region.Fill!=Brushes.Black)throw new Exception("solid redaction not opaque");Invoke("Undo");
        }
        Console.WriteLine("PASS persistent properties and all nine mosaic mode/style combinations");
        Click("文字");if(FindButton(editor,"文字描边").Content is string)throw new Exception("outline must use an icon");Click("马赛克");if(FindButton(editor,"标注颜色").Visibility!=Visibility.Collapsed)throw new Exception("mosaic must hide unused color control");
        var thicknessControl=FindButton(editor,"线条粗细");var propertyOptions=(Panel)thicknessControl.Parent;if(propertyOptions.Children[propertyOptions.Children.Count-1]!=thicknessControl)throw new Exception("mosaic thickness must be last");
        if(FindButton(editor,"使用当前颜色填充内部").Content is string)throw new Exception("fill must use a pictogram");
        Click("文字");
        var boldControl=FindButton(editor,"加粗");var italicControl=FindButton(editor,"斜体");var outlineControl=FindButton(editor,"文字描边");
        var styleGroup=(Panel)boldControl.Parent;var properties=(Panel)styleGroup.Parent;
        if(styleGroup.Children.IndexOf(boldControl)>=styleGroup.Children.IndexOf(italicControl) || styleGroup.Children.IndexOf(italicControl)>=styleGroup.Children.IndexOf(outlineControl))throw new Exception("text style order");
        var familyControl=FindButton(editor,"标注字体");var colorControl=FindButton(editor,"标注颜色");var sizeGroup=(FrameworkElement)fontButton.Parent;
        if(properties.Children.IndexOf(styleGroup)>=properties.Children.IndexOf(familyControl) || properties.Children.IndexOf(familyControl)>=properties.Children.IndexOf(sizeGroup) || properties.Children.IndexOf(sizeGroup)>=properties.Children.IndexOf(colorControl))throw new Exception("font settings must precede color");
        Click("标号");if(properties.Children.IndexOf(sizeGroup)>=properties.Children.IndexOf(colorControl))throw new Exception("number size must precede color");
        Click("马赛克");
        Console.WriteLine("PASS text style/font/size precede color; number size precedes color; fill uses an icon");
        foreach(string tool in new[] {"矩形","椭圆","箭头","直线","虚线","书写"})
        {
            Click(tool);var widthControl=FindButton(editor,"线条粗细");var colorPicker=FindButton(editor,"标注颜色");var container=(Panel)widthControl.Parent;
            if(container.Children.IndexOf(widthControl)>=container.Children.IndexOf(colorPicker))throw new Exception("width must precede color: "+tool);
        }
        if(fontButton.Style!=lineButton.Style)throw new Exception("font size and line width button styles must match");
        Click("马赛克");
        foreach(string tool in new[] {"文字","马赛克"})
        {
            Click(tool);var frame=(Border)popup.Child;
            double needed=32+4+3+frame.Padding.Top+frame.Padding.Bottom+frame.BorderThickness.Top+frame.BorderThickness.Bottom+SystemParameters.HorizontalScrollBarHeight;
            if(frame.Height<needed)throw new Exception("property icons can be clipped when horizontal scrolling appears");
        }
        Console.WriteLine("PASS text and mosaic property height reserves full button area plus scrollbar space");
        foreach(var button in new[] { FindButton(editor,"加粗"),FindButton(editor,"斜体"),fontButton,FindButton(editor,"线条粗细") })
        {
            if(button.Content is not FrameworkElement content)throw new Exception("compact buttons need explicit content layout");
            content.Measure(new Size(double.PositiveInfinity,double.PositiveInfinity));
            if(content.DesiredSize.Height+button.Padding.Top+button.Padding.Bottom+2>button.Height+0.1)throw new Exception("button content clipped: "+button.ToolTip);
            if(content is TextBlock textContent && (textContent.Margin.Top!=0 || textContent.Margin.Bottom!=0))throw new Exception("text button must not inherit page margins");
        }
        Console.WriteLine("PASS bold, italic, size and thickness contents fit compact buttons without page text margins");
        var chromeType=typeof(App).Assembly.GetType("VOFELO.PinnedChrome")!;
        var pinnedImage=new Image { Source=BitmapSourceForTest() };
        var chrome=(Grid)Activator.CreateInstance(chromeType,BindingFlags.Instance|BindingFlags.NonPublic|BindingFlags.Public,null,new object[] {pinnedImage},null)!;
        chrome.Measure(new Size(124,124));chrome.Arrange(new Rect(0,0,124,124));chrome.UpdateLayout();
        var beforeShadow=pinnedImage.TransformToAncestor(chrome).TransformBounds(new Rect(pinnedImage.RenderSize));
        if(beforeShadow.X!=12 || beforeShadow.Y!=12 || beforeShadow.Width!=100 || ((Border)chrome.Children[0]).Effect==null)throw new Exception("pin frame must reserve external shadow space without shrinking the image");
        chromeType.GetMethod("SetVisible",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(chrome,new object[] {false});chrome.UpdateLayout();
        var afterShadow=pinnedImage.TransformToAncestor(chrome).TransformBounds(new Rect(pinnedImage.RenderSize));
        if(beforeShadow!=afterShadow || ((Border)chrome.Children[0]).Effect!=null || chrome.Children[1].Visibility!=Visibility.Collapsed)throw new Exception("hiding shadow must preserve image position and dimensions");
        Console.WriteLine("PASS pin frame/shadow toggles without moving or resizing the image");
        var pinnedToolbar=new Border {Width=600,Height=24,Background=Brushes.DimGray};
        chromeType.GetMethod("MeasureEditorToolbar",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(chrome,new object[] {pinnedToolbar,320d});
        var toolbarHost=(FrameworkElement)chromeType.GetField("editorToolbar",BindingFlags.Instance|BindingFlags.NonPublic)!.GetValue(chrome)!;
        if(toolbarHost is not Border toolbarFrame || toolbarFrame.Background is not SolidColorBrush toolbarBackground || toolbarBackground.Color!=Palette.Card.Color || toolbarFrame.BorderBrush!=Palette.Accent || toolbarFrame.CornerRadius.TopLeft!=6 || toolbarFrame.Child is not ScrollViewer toolbarScroll || toolbarScroll.HorizontalScrollBarVisibility!=ScrollBarVisibility.Auto || toolbarFrame.DesiredSize.Width!=312)throw new Exception("pinned toolbar needs the capture bar style and a single-row horizontal viewport constrained by the screen");
        Console.WriteLine("PASS pinned toolbar has a dark frame and keeps one row in a wide horizontal viewport");
        var captureType=typeof(App).Assembly.GetType("VOFELO.CaptureData")!;
        var data=Activator.CreateInstance(captureType,true)!;
        var bluePixels=new byte[100*100*4];for(int i=0;i<bluePixels.Length;i+=4) {bluePixels[i]=255;bluePixels[i+3]=255;}
        var desktop=System.Windows.Media.Imaging.BitmapSource.Create(100,100,96,96,PixelFormats.Bgra32,null,bluePixels,400);
        foreach(var pair in new (string Name,object Value)[] {("Desktop",desktop),("Cursor",Activator.CreateInstance(typeof(App).Assembly.GetType("VOFELO.CaptureCursor")!,true)!), ("X",10),("Y",10),("Width",40),("Height",40)})captureType.GetField(pair.Name)!.SetValue(data,pair.Value);
        var crop=(System.Windows.Media.Imaging.BitmapSource)captureType.GetMethod("Render")!.Invoke(data,null)!;
        var metadata=captureType.GetField("Items",BindingFlags.Static|BindingFlags.NonPublic)!.GetValue(null)!;metadata.GetType().GetMethod("Add")!.Invoke(metadata,new object[] {crop,data});
        var cropEditor=new EditorWindow(crop,_=>{},_=>{});
        var detached=(FrameworkElement)typeof(EditorWindow).GetMethod("DetachSurface",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(cropEditor,null)!;
        var view=new Viewbox {Child=detached,Width=40,Height=40,Stretch=Stretch.Fill,ClipToBounds=false};var desktopHost=new Canvas {Width=100,Height=100,Background=Brushes.Transparent};Canvas.SetLeft(view,10);Canvas.SetTop(view,10);desktopHost.Children.Add(view);
        var cropCanvas=(Canvas)typeof(EditorWindow).GetField("canvas",BindingFlags.Instance|BindingFlags.NonPublic)!.GetValue(cropEditor)!;
        var mark=new System.Windows.Shapes.Rectangle {Width=4,Height=4,Fill=Brushes.Red};Canvas.SetLeft(mark,8);Canvas.SetTop(mark,8);cropCanvas.Children.Add(mark);typeof(EditorWindow).GetMethod("MakeMovable",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(cropEditor,new object[] {mark});
        int regionX=10,regionY=10;
        typeof(EditorWindow).GetField("InlineBoundsChanged",BindingFlags.Instance|BindingFlags.NonPublic)!.SetValue(cropEditor,(Action<Int32Rect>)(bounds=> {regionX=bounds.X;regionY=bounds.Y;Canvas.SetLeft(view,bounds.X);Canvas.SetTop(view,bounds.Y);}));
        var moveRegion=typeof(EditorWindow).GetMethod("UpdateCaptureRegion",BindingFlags.Instance|BindingFlags.NonPublic)!;
        moveRegion.Invoke(cropEditor,new object[] {1,0,false});
        if(regionX!=11 || regionY!=10 || ((TranslateTransform)mark.RenderTransform).X!=-1 || regionX+Canvas.GetLeft(mark)+((TranslateTransform)mark.RenderTransform).X!=18)throw new Exception("crop must move while annotation stays at screen position");
        moveRegion.Invoke(cropEditor,new object[] {-100,0,false});if(regionX!=0 || ((TranslateTransform)mark.RenderTransform).X!=10)throw new Exception("clamped crop compensation");
        moveRegion.Invoke(cropEditor,new object[] {30,0,false});
        cropCanvas.Measure(new Size(40,40));cropCanvas.Arrange(new Rect(0,0,40,40));cropCanvas.UpdateLayout();
        var exported=(System.Windows.Media.Imaging.BitmapSource)typeof(EditorWindow).GetMethod("Render",BindingFlags.Instance|BindingFlags.NonPublic|BindingFlags.DeclaredOnly)!.Invoke(cropEditor,null)!;
        var exportPixels=new byte[40*40*4];exported.CopyPixels(exportPixels,160,0);for(int i=2;i<exportPixels.Length;i+=4)if(exportPixels[i]>0)throw new Exception("out-of-crop annotation must not be exported");
        if(!cropCanvas.Children.Contains(mark))throw new Exception("crop must not delete annotations before confirmation");
        desktopHost.Measure(new Size(100,100));desktopHost.Arrange(new Rect(0,0,100,100));desktopHost.UpdateLayout();
        var visibleOutside=new System.Windows.Media.Imaging.RenderTargetBitmap(100,100,96,96,PixelFormats.Pbgra32);visibleOutside.Render(desktopHost);
        var sample=new byte[4];visibleOutside.CopyPixels(new Int32Rect(19,19,1,1),sample,4,0);
        if(sample[2]<200)throw new Exception("outside annotation must remain visible on editing screen");
        bool selectedOutside=(bool)typeof(EditorWindow).GetMethod("TrySelectOutsideAnnotation",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(cropEditor,new object[] { new Point(-11,9) })!;
        if(!selectedOutside || typeof(EditorWindow).GetField("movingAnnotation",BindingFlags.Instance|BindingFlags.NonPublic)!.GetValue(cropEditor)!=mark)throw new Exception("outside annotation must remain selectable through the screen overlay");        Console.WriteLine("PASS outside-crop annotations stay visible and hit-testable while export remains cropped");
        moveRegion.Invoke(cropEditor,new object[] {-20,0,false});if(regionX!=10 || ((TranslateTransform)mark.RenderTransform).X!=0)throw new Exception("returning crop must restore annotation position");
        typeof(EditorWindow).GetMethod("MoveRegionTo",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(cropEditor,new object[] {20,25});if(regionX!=20 || regionY!=25 || ((TranslateTransform)mark.RenderTransform).X!=-10 || ((TranslateTransform)mark.RenderTransform).Y!=-15)throw new Exception("mouse crop movement must preserve screen-fixed annotations");
        var resized=(bool)typeof(EditorWindow).GetMethod("UpdateCaptureBounds",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(cropEditor,new object[] {new Int32Rect(5,5,60,50),false})!;
        if(!resized || cropCanvas.Width!=60 || cropCanvas.Height!=50 || regionX!=5 || regionY!=5 || Canvas.GetLeft(mark)+((TranslateTransform)mark.RenderTransform).X+regionX!=18)throw new Exception("resize must preserve screen-fixed annotation positions");
        var resizedOutput=(System.Windows.Media.Imaging.BitmapSource)typeof(EditorWindow).GetMethod("Render",BindingFlags.Instance|BindingFlags.NonPublic|BindingFlags.DeclaredOnly)!.Invoke(cropEditor,null)!;
        if(resizedOutput.PixelWidth!=60 || resizedOutput.PixelHeight!=50)throw new Exception("resized export dimensions");
        var resizeMethod=typeof(App).Assembly.GetType("VOFELO.SelectionGeometry")!.GetMethod("Resize",BindingFlags.Static|BindingFlags.NonPublic)!;
        for(int handle=0;handle<8;handle++)foreach(int delta in new[] {-1000,-5,5,1000})
        {
            var bounds=(Int32Rect)resizeMethod.Invoke(null,new object[] {new Int32Rect(10,10,40,40),handle,delta,delta,100,100})!;
            if(bounds.X<0 || bounds.Y<0 || bounds.Width<2 || bounds.Height<2 || bounds.X+bounds.Width>100 || bounds.Y+bounds.Height>100)throw new Exception("resize handle limits");
        }
        Console.WriteLine("PASS eight resize handles respect bounds/minimum size and export resized region without scaling annotations");
        cropEditor.Close();Console.WriteLine("PASS crop boundary moves, annotations remain screen-fixed, limits compensate correctly and outside marks are clipped only on export");
        CheckCaptureHints();
        var hiddenPin=new Window {Width=120,Height=80,Left=100,Top=100,WindowStyle=WindowStyle.None,ShowActivated=false};
        var pinHandle=new System.Windows.Interop.WindowInteropHelper(hiddenPin).EnsureHandle();
        var nativeRect=typeof(EditorWindow).GetMethod("GetWindowRect",BindingFlags.Static|BindingFlags.NonPublic)!;
        (int X,int Y,int W,int H) PinBounds()
        {
            object?[] args={pinHandle,null};if(!(bool)nativeRect.Invoke(null,args)!)throw new Exception("pin bounds unavailable");var bounds=args[1]!;var type=bounds.GetType();int Read(string name)=>(int)type.GetField(name)!.GetValue(bounds)!;
            return (Read("Left"),Read("Top"),Read("Right")-Read("Left"),Read("Bottom")-Read("Top"));
        }
        var movePin=typeof(EditorWindow).GetMethod("MovePinnedWindow",BindingFlags.Static|BindingFlags.NonPublic)!;
        var pinBefore=PinBounds();
        foreach(var key in new[] {System.Windows.Input.Key.Right,System.Windows.Input.Key.Down,System.Windows.Input.Key.Left,System.Windows.Input.Key.Up})
        {
            var moveBefore=PinBounds();if(!(bool)movePin.Invoke(null,new object[] {hiddenPin,key})!)throw new Exception("pin arrow move failed");var moveAfter=PinBounds();
            int dx=key==System.Windows.Input.Key.Right?1:key==System.Windows.Input.Key.Left?-1:0,dy=key==System.Windows.Input.Key.Down?1:key==System.Windows.Input.Key.Up?-1:0;
            if(moveAfter.X-moveBefore.X!=dx || moveAfter.Y-moveBefore.Y!=dy || moveAfter.W!=moveBefore.W || moveAfter.H!=moveBefore.H)throw new Exception("pin movement must be one native pixel without resizing");
        }
        if(PinBounds()!=pinBefore)throw new Exception("pin movement must roundtrip");hiddenPin.Close();
        var shouldMove=typeof(EditorWindow).GetMethod("ShouldMovePinned",BindingFlags.Static|BindingFlags.NonPublic)!;
        if(!(bool)shouldMove.Invoke(null,new object[] {false,false})! || (bool)shouldMove.Invoke(null,new object[] {true,false})! || (bool)shouldMove.Invoke(null,new object[] {false,true})!)throw new Exception("pinned image moves directly only after annotation mode exits");
        Console.WriteLine("PASS pinned image moves directly after annotation mode exits");
        var shouldExitPinEdit=typeof(EditorWindow).GetMethod("ShouldExitPinnedEditing",BindingFlags.Static|BindingFlags.NonPublic)!;
        if(!(bool)shouldExitPinEdit.Invoke(null,new object[] {true,false})! || (bool)shouldExitPinEdit.Invoke(null,new object[] {true,true})! || (bool)shouldExitPinEdit.Invoke(null,new object[] {false,false})!)throw new Exception("Escape exits pin annotation mode but preserves active text entry");
        Console.WriteLine("PASS Escape exits pinned annotation mode without closing the pin or interrupting text entry");
        Console.WriteLine("PASS hidden pin moves one native pixel per arrow and preserves dimensions");
        bool closed=false,recorded=false,pinned=false;
        typeof(EditorWindow).GetField("InlineClose",BindingFlags.Instance|BindingFlags.NonPublic)!.SetValue(editor,(Action)(()=>closed=true));
        typeof(EditorWindow).GetMethod("PinCurrent",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(editor,new object[] {
            (Action<System.Windows.Media.Imaging.BitmapSource>)(_=> { if(recorded)throw new Exception("duplicate history write");recorded=true; }),
            (Action<System.Windows.Media.Imaging.BitmapSource>)(_=> { if(!closed || !recorded)throw new Exception("old overlay remains during pin");pinned=true; }) });
        if(!pinned)throw new Exception("pin not invoked");
        Console.WriteLine("PASS fill toggle and overlay closes before a single pin is presented");
        EditorWindow.Pin(BitmapSourceForTest());
        var pinnedWindow=app.Windows.OfType<Window>().Last(w=>w.Content is Grid grid && grid.GetType().Name=="PinnedChrome");var pinnedRoot=(Grid)pinnedWindow.Content;var pinnedPicture=(Image)((Grid)((Border)pinnedRoot.Children[0]).Child).Children[0];
        var editToggle=(MenuItem)pinnedPicture.ContextMenu.Items[1];if(!editToggle.IsCheckable)throw new Exception("pinned toolbar menu entry must be a toggle");
        var pinEditor=new EditorWindow(BitmapSourceForTest(),_=>{},_=>{});var pinSurface=(FrameworkElement)typeof(EditorWindow).GetMethod("DetachSurface",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(pinEditor,null)!;var pinBar=(FrameworkElement)typeof(EditorWindow).GetField("InlineBar",BindingFlags.Instance|BindingFlags.NonPublic)!.GetValue(pinEditor)!;chromeType.GetMethod("CloseEditor",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(pinnedRoot,null);chromeType.GetMethod("MeasureEditorToolbar",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(pinnedRoot,new object[] {pinBar,SystemParameters.WorkArea.Width-24});chromeType.GetMethod("ShowEditor",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(pinnedRoot,new object[] {pinSurface,new Func<MouseButtonEventArgs,bool>(_=>false),new KeyEventHandler((_,_)=>{})});var popupField=chromeType.GetField("toolbarPopup",BindingFlags.Instance|BindingFlags.NonPublic)!;
        var toolbarPopup=(System.Windows.Controls.Primitives.Popup?)popupField.GetValue(pinnedRoot);if(toolbarPopup?.Child is not Border editorBarFrame)throw new Exception("pinned popup toolbar host was not attached");var editorBarScroll=(ScrollViewer)editorBarFrame.Child;var editorBarContent=(FrameworkElement)editorBarScroll.Content;
        if(Panel.GetZIndex(pinnedRoot.Children[1])<=5)throw new Exception("pinned screenshot outline must stay above its edit surface");
        var pinToolbarRow=(StackPanel)((StackPanel)editorBarContent).Children[0];double controlWidth=pinToolbarRow.Children.Cast<UIElement>().Sum(child=>child.DesiredSize.Width);
        double expectedWidth=Math.Min(controlWidth+editorBarFrame.BorderThickness.Left+editorBarFrame.BorderThickness.Right,editorBarFrame.MaxWidth);
        if(!toolbarPopup.IsOpen || controlWidth<=0 || Math.Abs(editorBarFrame.DesiredSize.Width-expectedWidth)>1 || editorBarContent.DesiredSize.Height>80)
            throw new Exception($"pinned toolbar popup must fit the controls in a single row (frame={editorBarFrame.DesiredSize.Width:0.##}, expected={expectedWidth:0.##}, controls={controlWidth:0.##})");
        if(editorBarContent is not StackPanel toolbarRoot || toolbarRoot.Children.Count!=1 || toolbarRoot.Children[0] is not StackPanel toolRow || toolRow.Orientation!=Orientation.Horizontal)throw new Exception("pinned toolbar controls must use a nonwrapping horizontal row");
        var firstPlacement=toolbarPopup.CustomPopupPlacementCallback!(new Size(400,40),new Size(100,100),new Point())[0];if(firstPlacement.Point.X!=0 || firstPlacement.Point.Y<=100)throw new Exception("pinned toolbar should align to the screenshot's lower-left corner");
        System.Windows.Media.Imaging.BitmapSource? replacedImage=null;typeof(EditorWindow).GetField("InlinePinImage",BindingFlags.Instance|BindingFlags.NonPublic)!.SetValue(pinEditor,(Action<System.Windows.Media.Imaging.BitmapSource>)(updated=>replacedImage=updated));var replacementBitmap=BitmapSourceForTest();typeof(EditorWindow).GetMethod("PresentPin",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(pinEditor,new object[] {replacementBitmap,null!,null!});if(!ReferenceEquals(replacedImage,replacementBitmap))throw new Exception("editing pin should replace and retain its latest image instead of reopening the original");
        chromeType.GetMethod("RefreshToolbarPosition",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(pinnedRoot,null);if(!toolbarPopup.IsOpen)throw new Exception("pin movement should retain and reposition the toolbar popup");
        chromeType.GetMethod("CloseEditor",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(pinnedRoot,null);pinEditor.Close();
        var pictureLayer=(Grid)pinnedPicture.Parent;
        if(pictureLayer.Children.Count!=1 || pictureLayer.Children[0]!=pinnedPicture ||
            toolbarPopup.IsOpen || toolbarPopup.Child!=null || popupField.GetValue(pinnedRoot)!=null)
            throw new Exception("pinned editor toolbar should close cleanly");
        pinnedWindow.Close();
        Console.WriteLine("PASS pin menu opens and closes its toolbar in-place without a new visible window");
        CheckHistoryToolbar();
        editor.Close();
        if(!File.Exists(Path.Combine(AppContext.BaseDirectory,"THIRD-PARTY-NOTICES.txt")))throw new Exception("Missing license");
        foreach(var tooltip in new[] { "标注字体", "标注颜色", "线条粗细" })
        foreach(MenuItem item in FindButton(editor,tooltip).ContextMenu.Items)
        {
            if(item.IsCheckable || item.Style!=(Style)app.FindResource("DropdownMenuItem"))throw new Exception("inconsistent dropdown: "+tooltip);
            item.ApplyTemplate();
        }
        var pixelMenu=FindButton(editor,"线条粗细").ContextMenu;
        pixelMenu.Style=(Style)app.FindResource(typeof(ContextMenu));pixelMenu.ApplyTemplate();
        var menuRoot=VisualTreeHelper.GetChild(pixelMenu,0) as Border;
        if(menuRoot?.Background is not SolidColorBrush background || background.Color!=Palette.Field.Color)throw new Exception("pixel dropdown has an unthemed background");
        var dropdown=new ComboBox { Style=(Style)app.FindResource(typeof(ComboBox)) };
        if(dropdown.ItemContainerStyle!=(Style)app.FindResource("FontSizeItem"))throw new Exception("global dropdown style mismatch");
        Console.WriteLine("PASS fonts, colors, line width and global dropdowns share plain highlighted options without checkbox gutters");
        Console.WriteLine("PASS third-party license included in build output");
    }

    private static void CheckToolTipLifetime()
    {
        var target=new Button { Content="target" };
        var host=new Window { Width=160,Height=90,ShowInTaskbar=false,Content=target };
        var tip=new ToolTip { PlacementTarget=target,Content="说明" };
        void Open()
        {
            host.Activate();
            host.UpdateLayout();
            target.Focus();
            host.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
            tip.IsOpen=true;
            host.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
            if(!tip.IsOpen)throw new Exception("tooltip should open for a visible owner");
        }
        try
        {
            host.Show();
            Open();
            target.Visibility=Visibility.Collapsed;
            if(tip.IsOpen)throw new Exception("hidden owner left tooltip open");
            target.Visibility=Visibility.Visible;
            Open();
            host.Content=null;
            host.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
            if(tip.IsOpen)throw new Exception("removed toolbar button left tooltip open");
            host.Content=target;
            Open();
            host.Hide();
            if(tip.IsOpen)throw new Exception("hidden window left tooltip open");
        }
        finally { tip.IsOpen=false;host.Close(); }
        Console.WriteLine("PASS tooltip closes on hide and detach and can reopen on the same control");
    }

    private static void CheckPopupHoverTip()
    {
        var host=new Window { Width=220,Height=120,Topmost=true,ShowInTaskbar=false,WindowStartupLocation=WindowStartupLocation.CenterScreen };
        var button=new Button { Content="hover",Width=160,Height=40,ToolTip="popup button" };
        var popup=new System.Windows.Controls.Primitives.Popup { PlacementTarget=host,Child=button,StaysOpen=true };
        ToolTipService.SetInitialShowDelay(button,50);
        ToolTip? opened=null;
        EventManager.RegisterClassHandler(typeof(ToolTip),ToolTip.OpenedEvent,new RoutedEventHandler((s,_)=>{
            if(s is ToolTip t && ReferenceEquals(t.PlacementTarget,button))opened=t;
        }));
        void WaitUntil(Func<bool> condition)
        {
            var timeout=System.Diagnostics.Stopwatch.StartNew();
            while(!condition() && timeout.ElapsedMilliseconds<3000)
            {
                host.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
                System.Threading.Thread.Sleep(10);
            }
            if(!condition())throw new Exception("popup hover tooltip did not reach expected state");
        }
        var prior=System.Windows.Forms.Cursor.Position;
        try
        {
            host.Show();
            popup.IsOpen=true;
            host.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
            var p=button.PointToScreen(new Point(20,20));
            System.Windows.Forms.Cursor.Position=new System.Drawing.Point((int)p.X,(int)p.Y);
            WaitUntil(()=>opened?.IsOpen==true);
            popup.IsOpen=false;
            WaitUntil(()=>opened?.IsOpen==false);
        }
        finally
        {
            popup.IsOpen=false;
            host.Close();
            System.Windows.Forms.Cursor.Position=prior;
        }
        Console.WriteLine("PASS closing a popup dismisses its WPF-generated hover tooltip with a stationary cursor");
    }

    private static void CheckScreenColorPicker()
    {
        var type=typeof(App).Assembly.GetType("VOFELO.ScreenColorPicker")!;
        using var image=new System.Drawing.Bitmap(64,64);
        image.SetPixel(12,19,System.Drawing.Color.FromArgb(38,91,177));
        Color? Sample(System.Windows.Forms.MouseButtons button)
        {
            using var form=(System.Windows.Forms.Form)Activator.CreateInstance(type,BindingFlags.Instance|BindingFlags.NonPublic,
                null,new object[] {image,new System.Drawing.Rectangle(-64,0,64,64)},null)!;
            var click=new System.Windows.Forms.MouseEventArgs(button,1,12,19,0);
            type.GetMethod("OnMouseUp",BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(form,new object[] {click});
            return (Color?)type.GetField("picked",BindingFlags.Instance|BindingFlags.NonPublic)!.GetValue(form);
        }
        if(Sample(System.Windows.Forms.MouseButtons.Left)!=Color.FromRgb(38,91,177) || Sample(System.Windows.Forms.MouseButtons.Right)!=null)
            throw new Exception("eyedropper sample or cancellation");
        Console.WriteLine("PASS palette selection, exact eyedropper pixel and cancellation");
    }

    private static void CheckHistoryToolbar()
    {
        var first=BitmapSourceForTest();
        var second=BitmapSource.Create(160,80,96,96,PixelFormats.Bgra32,null,new byte[160*80*4],160*4);
        var screen=System.Windows.Forms.Screen.PrimaryScreen!;
        var overlay=new CaptureWindow(System.Windows.Forms.SystemInformation.VirtualScreen,screen,first,new[] {first,second}) { ShowActivated=false,Opacity=0 };
        try
        {
            overlay.Show();
            var host=overlay.SelectionCanvas;
            void Page(Key key)
            {
                overlay.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice,PresentationSource.FromVisual(overlay)!,0,key)
                    { RoutedEvent=Keyboard.KeyDownEvent });
                overlay.UpdateLayout();
            }
            Page(Key.OemComma);
            var surface=host.Children.OfType<Viewbox>().Single();
            var bar=host.Children.OfType<Border>().Single(b=>b.Child is ScrollViewer);
            var toolbar=(StackPanel)((ScrollViewer)bar.Child).Content;
            var row=(StackPanel)toolbar.Children[0];
            if(((Canvas)surface.Child).Width!=160 || !bar.IsVisible || row.Orientation!=Orientation.Horizontal ||
                !row.Children.OfType<Button>().Any(button=>Equals(button.ToolTip,"保存")))
                throw new Exception("history must open with the full capture editor toolbar");
            Page(Key.OemComma);
            if(((Canvas)host.Children.OfType<Viewbox>().Single().Child).Width!=100)
                throw new Exception("history page did not restore its image size");
            Page(Key.OemPeriod);
            if(!host.Children.Contains(surface) || !host.Children.Contains(bar))
                throw new Exception("returning to history must restore the editor and toolbar together");
            Page(Key.OemPeriod);
            if(host.Children.Contains(bar) || host.Children.OfType<Viewbox>().Any())
                throw new Exception("returning to the unselected desktop must detach the history editor");
        }
        finally { overlay.Close(); }
        Console.WriteLine("PASS history opens with the capture toolbar, restores each page and returns to selection");
    }
}
