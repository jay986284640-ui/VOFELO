using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Buffers.Binary;
using System.Threading.Tasks;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using VOFELO;
using Forms=System.Windows.Forms;

internal static class RecordingChecks
{
    private static double MovieDuration(string path)
    {
        // ISO movie header time scale and duration retain sub-second precision.
        var data=File.ReadAllBytes(path);
        int at=data.AsSpan().IndexOf("mvhd"u8);
        if(at<0)throw new Exception("MP4 movie header missing");
        bool wide=data[at+4]==1;
        int scaleOffset=at+(wide?24:16);
        uint scale=BinaryPrimitives.ReadUInt32BigEndian(data.AsSpan(scaleOffset));
        ulong ticks=wide?BinaryPrimitives.ReadUInt64BigEndian(data.AsSpan(scaleOffset+4)):
            BinaryPrimitives.ReadUInt32BigEndian(data.AsSpan(scaleOffset+4));
        return (double)ticks/scale;
    }
    private const BindingFlags Members=BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic;
    [DllImport("user32.dll")] private static extern nint GetForegroundWindow();
    [DllImport("user32.dll")] private static extern nint WindowFromPoint(System.Drawing.Point point);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(nint window,out uint process);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern int GetClassName(nint window,System.Text.StringBuilder text,int length);
    private delegate bool Visit(nint window,nint data);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(nint parent,Visit callback,nint data);
    [DllImport("user32.dll")] private static extern bool EnumThreadWindows(uint thread,Visit callback,nint data);
    [DllImport("kernel32.dll")] private static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll")] private static extern nint SetFocus(nint window);
    [DllImport("user32.dll")] private static extern nint SendMessageW(nint window,uint msg,nint param,nint data);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern int GetWindowText(nint window,System.Text.StringBuilder text,int length);
    [DllImport("user32.dll")] private static extern bool PostMessageW(nint window,uint msg,nint param,nint data);
    [DllImport("user32.dll")] private static extern void mouse_event(uint flags,int dx,int dy,uint data,nuint extra);
    private static string WindowClass(nint window)
    {
        var name=new System.Text.StringBuilder(128);GetClassName(window,name,name.Capacity);return name.ToString();
    }
    private static void CheckCaption(Button button,string expected)
    {
        button.UpdateLayout();
        if(button.Content is not TextBlock caption || caption.Text!=expected)
            throw new Exception($"Incorrect recording caption: {expected}");
        var measure=new TextBlock { Text=expected,FontSize=caption.FontSize,FontFamily=caption.FontFamily,Margin=new Thickness(0) };
        measure.Measure(new Size(double.PositiveInfinity,double.PositiveInfinity));
        var bounds=caption.TransformToAncestor(button).TransformBounds(new Rect(caption.RenderSize));
        if(bounds.Width+.5<measure.DesiredSize.Width || bounds.Height+.5<measure.DesiredSize.Height ||
            bounds.Left<0 || bounds.Top<0 || bounds.Right>button.ActualWidth+.5 || bounds.Bottom>button.ActualHeight+.5)
            throw new Exception($"Clipped caption {expected}: {bounds} inside {button.RenderSize}");
    }
    private static void VerifyControls(Window panel,Canvas ink)
    {
        object Read(string name)=>panel.GetType().GetField(name,Members)!.GetValue(panel)!;
        void Click(string name)=>((Button)Read(name)).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        var path=Path.Combine(Path.GetTempPath(),Guid.NewGuid()+".gif");
        var previous=Forms.Cursor.Position;
        try
        {
            void Select(string name,string label)
            {
                var picker=(Button)Read(name);
                picker.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                if(!picker.ContextMenu.IsOpen)throw new Exception("Recording menu did not open");
                var item=picker.ContextMenu.Items.OfType<MenuItem>().Single(i=>Equals(i.Header,label));
                item.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
                picker.ContextMenu.IsOpen=false;
                CheckCaption(picker,label);
                if(!item.IsChecked || item.IsCheckable)
                    throw new Exception($"Recording menu selection failed: {label}");
            }
            var clock=(TextBlock)Read("clock");
            if(clock.Text!="00:00 / 01:00")throw new Exception("Expected the default GIF time limit");
            Select("format","MP4");
            if(clock.Text!="00:00 / 05:00")throw new Exception("Expected the MP4 time limit");
            Select("format","GIF");Select("rate","60 FPS");
            void Choose(bool cancel)
            {
                bool handled=false;
                var wait=System.Diagnostics.Stopwatch.StartNew();
                var timer=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(120)};
                timer.Tick+=(_,_)=>{
                    nint dialog=0;
                    EnumThreadWindows(GetCurrentThreadId(),(wnd,_)=>{
                        if(!IsWindowVisible(wnd) || WindowClass(wnd)!="#32770")return true;
                        dialog=wnd;return false;
                    },0);
                    if(dialog==0)return;
                    if(!cancel)
                    {
                        // Let the shell finish selecting the initial folder and filename.
                        if(wait.ElapsedMilliseconds<800)return;
                        // The first Edit may be the search field. Find the suggested file
                        // name and confirm the replacement on a later dispatcher tick.
                        bool ready=false;
                        EnumChildWindows(dialog,(wnd,_)=>{
                            if(!IsWindowVisible(wnd) || WindowClass(wnd)!="Edit")return true;
                            var value=new System.Text.StringBuilder(1024);
                            GetWindowText(wnd,value,value.Capacity);
                            string current=value.ToString();
                            if(current==path)ready=true;
                            else if(current.StartsWith("录制_",StringComparison.Ordinal) ||
                                    current.EndsWith(".gif",StringComparison.OrdinalIgnoreCase))
                            {
                                // WM_SETTEXT can change the displayed text without updating
                                // the shell's chosen path. Type into the focused edit instead.
                                SetFocus(wnd);
                                SendMessageW(wnd,0x00B1,0,-1); // EM_SETSEL
                                foreach(char ch in path)SendMessageW(wnd,0x0102,ch,0); // WM_CHAR
                            }
                            else return true;
                            return false;
                        },0);
                        if(!ready)
                        {
                            if(wait.Elapsed.TotalSeconds<10)return;
                            timer.Stop();
                            PostMessageW(dialog,0x0111,2,0);
                            return;
                        }
                    }
                    handled=true;timer.Stop();PostMessageW(dialog,0x0111,cancel?2:1,0);
                };
                timer.Start();Click("record");timer.Stop();
                if(!handled)throw new Exception("Save dialog or its filename field was unavailable");
            }
            Console.WriteLine("Checking recording save dialogs");Choose(true);
            if(panel.GetType().GetField("recorder",Members)!.GetValue(panel)!=null)throw new Exception("Cancel started the recording");
            Choose(false);
            WaitUntil(()=>Read("recorder") is RegionRecorder active && active.Elapsed.TotalMilliseconds>=500,
                "recording control to start capturing");
            Click("pause");
            var recorder=Read("recorder");
            var destination=(string)typeof(RegionRecorder).GetField("path",Members)!.GetValue(recorder)!;
            if(!String.Equals(destination,path,StringComparison.OrdinalIgnoreCase))
                throw new Exception($"Unexpected recording destination: {destination}, expected {path}");
            TimeSpan Elapsed()=>(TimeSpan)recorder.GetType().GetProperty("Elapsed",Members)!.GetValue(recorder)!;
            var start=Elapsed();Pump(200);
            if(start!=Elapsed())throw new Exception("Pause button did not suspend the session");
            var target=(Button)Read("pen");
            var marker=new ToolTip { PlacementTarget=target,Placement=System.Windows.Controls.Primitives.PlacementMode.Relative,
                Content=new Border {Width=64,Height=28,Background=Brushes.Magenta} };
            var offset=target.PointFromScreen(ink.PointToScreen(new Point(16,16)));
            marker.HorizontalOffset=offset.X;marker.VerticalOffset=offset.Y;
            target.ToolTip=marker;
            ToolTipService.SetInitialShowDelay(target,30);
            void Hover(Button button)
            {
                var p=button.PointToScreen(new Point(button.ActualWidth/2,button.ActualHeight/2));
                Forms.Cursor.Position=new System.Drawing.Point((int)p.X,(int)p.Y);Pump(250);
            }
            Console.WriteLine("Checking paused tooltip");
            Hover(target);
            if(!marker.IsOpen)throw new Exception("Paused tooltip did not open");
            // Move off the annotation button before resuming, as a user clicking Pause would.
            Console.WriteLine("Resuming from the pause button");
            Hover((Button)Read("pause"));
            if(marker.IsOpen)throw new Exception("Paused tooltip remained open after leaving the annotation button");
            Click("pause");
            Pump(150);
            Console.WriteLine("Checking active recording tooltip");
            Hover(target);
            if(!marker.IsOpen)throw new Exception("Recording tooltip is hidden while capturing");
            var editor=(EditorWindow)Read("annotations");
            var bar=(Panel)typeof(EditorWindow).GetField("InlineBar",Members)!.GetValue(editor)!;
            var buttons=bar.Children.OfType<Panel>().First().Children.OfType<Button>().ToArray();
            int y=12;
            foreach(string name in new[]{"形状","线条","书写","文字","标号","马赛克"})
            {
                Console.WriteLine($"Checking recording annotation at y={y}");
                buttons.Single(b=>Equals(b.ToolTip,name)).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Pump(150);
                var point=ink.PointToScreen(new Point(32,y));
                int count=ink.Children.Count;
                Forms.Cursor.Position=new System.Drawing.Point((int)point.X,(int)point.Y);
                Pump(80);
                var hit=WindowFromPoint(Forms.Cursor.Position);
                mouse_event(2,0,0,0,0);Pump(80);
                Forms.Cursor.Position=new System.Drawing.Point((int)point.X+85,(int)point.Y+12);
                Pump(80);mouse_event(4,0,0,0,0);Pump(100);
                if(name=="文字")
                {
                    var draft=ink.Children.OfType<TextBox>().Single();
                    if(!draft.IsKeyboardFocused)throw new Exception("Recording annotation text lacks keyboard focus");
                    draft.Text="验证";ink.Focus();Pump(100);
                }
                if(ink.Children.Count!=count+1)throw new Exception($"Missing recording annotation {name}: count {count}->{ink.Children.Count}, hit {hit}, overlay {new System.Windows.Interop.WindowInteropHelper(Window.GetWindow(ink)).Handle}, items {string.Join(",",ink.Children.Cast<UIElement>().Select(item=>item.GetType().Name))}");
                y+=34;
            }
            Click("undo");
            if(ink.Children.Count!=5)throw new Exception("Recording annotation undo failed");
            Click("redo");
            if(ink.Children.Count!=6 || ink.Children[5] is not System.Windows.Shapes.Path { Fill: ImageBrush,Data: RectangleGeometry })
                throw new Exception("Recording mosaic restoration failed");
            Console.WriteLine("Finishing annotated recording");Click("pen");Pump(200);Click("record");
            WaitUntil(()=>!panel.IsVisible && File.Exists(path),"annotated GIF to finish saving");
            using var input=File.OpenRead(path);
            var frames=new GifBitmapDecoder(input,BitmapCreateOptions.None,BitmapCacheOption.OnLoad).Frames;
            var pixels=ScrollStitcher.Read(frames.Last());
            if(frames.Count<2 || pixels.Count(p=>((p>>16)&255)>220 && ((p>>8)&255)<125 && (p&255)<75)<100)
                throw new Exception("Missing live ink in saved file");
            foreach(var frame in frames)
                if(ScrollStitcher.Read(frame).Count(p=>(p&0xffffff)==0xff00ff)>1000)
                    throw new Exception("Tooltip marker was encoded in the GIF");
            Console.WriteLine("PASS save dialog cancellation and destination, pause/resume, mouse annotation, stop and GIF export");
        }
        finally {mouse_event(4,0,0,0,0);Forms.Cursor.Position=previous;if(File.Exists(path))File.Delete(path);}
    }
    internal static async Task CheckLimits()
    {
        var type=typeof(EditorWindow).Assembly.GetType("VOFELO.RegionRecorder")!;
        async Task Check(bool gif)
        {
            string path=Path.Combine(Path.GetTempPath(),Guid.NewGuid()+(gif?".gif":".mp4"));
            var recorder=Activator.CreateInstance(type,Members,null,new object[]{new System.Drawing.Rectangle(10,10,64,64),path,gif,5,false},null)!;
            try
            {
                var run=(Task)type.GetMethod("RunAsync",Members)!.Invoke(recorder,null)!;
                await run.WaitAsync(TimeSpan.FromSeconds(gif?75:315));
                double duration;
                if(gif)
                {
                    using var input=File.OpenRead(path);
                    var decoded=new GifBitmapDecoder(input,BitmapCreateOptions.None,BitmapCacheOption.OnLoad);
                    duration=decoded.Frames.Sum(frame=>Convert.ToInt32(((BitmapMetadata)frame.Metadata).GetQuery("/grctlext/Delay")))/100d;
                }
                else duration=MovieDuration(path);
                if(Math.Abs(duration-(gif?60:300))>.02)throw new Exception($"Incorrect automatic recording duration {duration}");
                Console.WriteLine($"PASS {Path.GetExtension(path)} automatically finalized after {duration:F2}s");
            }
            finally {type.GetMethod("Stop",Members)!.Invoke(recorder,null);if(File.Exists(path))File.Delete(path);}
        }
        await Task.WhenAll(Check(true),Check(false));
    }
    private static void WaitUntil(Func<bool> ready,string expected)
    {
        var watch=System.Diagnostics.Stopwatch.StartNew();
        while(!ready())
        {
            if(watch.Elapsed.TotalSeconds>=15)throw new TimeoutException($"Timed out waiting for {expected}");
            Pump(50);
        }
    }

    private static void Pump(int ms)
    {
        var frame=new DispatcherFrame();
        var timer=new DispatcherTimer(DispatcherPriority.Normal) { Interval=TimeSpan.FromMilliseconds(ms) };
        timer.Tick+=(_,_)=>{ timer.Stop();frame.Continue=false; };
        timer.Start();Dispatcher.PushFrame(frame);
    }
    private static void VerifyEntry(System.Drawing.Rectangle region)
    {
        foreach(bool key in new[]{false,true})
        {
            var screen=Forms.Screen.FromRectangle(region);
            var capture=new CaptureWindow(region,screen,CaptureWindow.Grab(region),selectDesktop:true);
            capture.Show();Pump(100);
            var editor=Application.Current.Windows.OfType<EditorWindow>().Single();
            var button=(Button)typeof(EditorWindow).GetField("InlineRecordButton",Members)!.GetValue(editor)!;
            if(!button.IsVisible || !button.IsEnabled)throw new Exception("No recording entry for selection");
            if(key)capture.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice,PresentationSource.FromVisual(capture),Environment.TickCount,Key.G){RoutedEvent=Keyboard.KeyDownEvent});
            else button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            if(capture.IsVisible || !region.Equals(typeof(CaptureWindow).GetProperty("RecordingRegion",Members)!.GetValue(capture)))
                throw new Exception("Recording entry lost physical screen selection");
        }
    }
    internal static void Run()
    {
        var app=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
        System.Runtime.CompilerServices.RuntimeHelpers.RunClassConstructor(typeof(App).TypeHandle);
        var xaml=System.Xml.Linq.XDocument.Load("src/VOFELO/App.xaml").Root!;
        var resources=xaml.Elements().Single().Elements().Single();
        resources.SetAttributeValue(System.Xml.Linq.XNamespace.Xmlns+"x",xaml.GetNamespaceOfPrefix("x")!.NamespaceName);
        // Loose XAML is parsed in IconChecks, so qualify the application's CLR namespace.
        foreach(var element in resources.Descendants(System.Xml.Linq.XName.Get("Palette","clr-namespace:VOFELO")))
            element.Name=System.Xml.Linq.XName.Get("Palette","clr-namespace:VOFELO;assembly=VOFELO");
        var context=new System.Windows.Markup.ParserContext { BaseUri=new Uri("pack://application:,,,/VOFELO;component/App.xaml") };
        app.Resources=(ResourceDictionary)System.Windows.Markup.XamlReader.Parse(resources.ToString(),context);
        var bounds=Forms.Screen.PrimaryScreen!.WorkingArea;
        var region=new System.Drawing.Rectangle(bounds.Left+100,bounds.Top+100,320,240);
        VerifyEntry(region);
        var asm=typeof(EditorWindow).Assembly;
        var panelType=asm.GetType("VOFELO.RecordingWindow")!;
        var panel=(Window)Activator.CreateInstance(panelType,Members,null,new object[]{region},null)!;
        panel.Show();Pump(300);
        var viewport=(ScrollViewer)((Border)panel.Content).Child;
        var row=(StackPanel)viewport.Content;
        static System.Collections.Generic.IEnumerable<Button> Buttons(Panel parent)
        {
            foreach(UIElement child in parent.Children)
                if(child is Button button)yield return button;
                else if(child is Panel nested)foreach(var b in Buttons(nested))yield return b;
        }
        var all=Buttons(row).ToArray();
        void CheckRow()
        {
            var first=all[0];
            double center=first.TranslatePoint(new Point(0,first.ActualHeight/2),row).Y;
            if(all.Length!=15 || all.Any(b=>Math.Abs(b.TranslatePoint(new Point(0,b.ActualHeight/2),row).Y-center)>1 ||
                Math.Abs(b.ActualHeight-first.ActualHeight)>1))throw new Exception("Recording controls must share a single aligned row");
        }
        CheckRow();
        var maxWidth=viewport.MaxWidth;
        viewport.MaxWidth=320;panel.UpdateLayout();CheckRow();
        viewport.ScrollToRightEnd();panel.UpdateLayout();
        if(viewport.HorizontalOffset<=0 || all[^1].TranslatePoint(new Point(all[^1].ActualWidth,0),viewport).X>viewport.ActualWidth+1)
            throw new Exception("Last recording control is inaccessible in a narrow toolbar");
        viewport.MaxWidth=maxWidth;viewport.ScrollToLeftEnd();panel.UpdateLayout();
        var editor=(EditorWindow)panelType.GetField("annotations",Members)!.GetValue(panel)!;
        var ink=(Canvas)typeof(EditorWindow).GetProperty("RecordingSurface",Members)!.GetValue(editor)!;
        foreach(var (field,label) in new[]{("format","GIF"),("rate","30 FPS")})
        {
            var button=(Button)panelType.GetField(field,Members)!.GetValue(panel)!;
            CheckCaption(button,label);
        }
        ink.Children.Add(new System.Windows.Shapes.Line { X1=15,Y1=40,X2=160,Y2=40,Stroke=Brushes.OrangeRed,StrokeThickness=12 });Pump(200);
        var type=asm.GetType("VOFELO.RegionRecorder")!;
        try
        {
            foreach(bool gif in new[]{true,false})
            {
                var path=Path.Combine(Path.GetTempPath(),Guid.NewGuid()+(gif?".gif":".mp4"));
                var recorder=Activator.CreateInstance(type,Members,null,new object[]{region,path,gif,60,false},null)!;
                object? Call(string method,params object[] args)=>type.GetMethod(method,Members)!.Invoke(recorder,args);
                TimeSpan Time(string name)=>(TimeSpan)type.GetProperty(name,Members)!.GetValue(recorder)!;
                if(Time("Limit").TotalSeconds!=(gif?60:300))throw new Exception("Wrong recording limit");
                var task=(Task)Call("RunAsync")!;
                try
                {
                    // Encoder initialization can take longer than the clip on a cold runner.
                    void RecordUntil(double seconds)
                    {
                        WaitUntil(()=>task.IsCompleted || Time("Elapsed").TotalSeconds>=seconds,"active recording time");
                        if(task.IsCompleted)
                        {
                            task.GetAwaiter().GetResult();
                            throw new InvalidOperationException("Recording ended before Stop");
                        }
                    }
                    RecordUntil(1.5);Call("Pause",true);var paused=Time("Elapsed");Pump(300);
                    if(Time("Elapsed")!=paused)throw new Exception("Paused clock advanced");
                    Call("Pause",false);RecordUntil(paused.TotalSeconds+.6);Call("Stop");
                    WaitUntil(()=>task.IsCompleted,"encoder finalization");
                    task.GetAwaiter().GetResult();
                    if(gif)
                    {
                        using var file=File.OpenRead(path);
                        var decoded=new GifBitmapDecoder(file,BitmapCreateOptions.None,BitmapCacheOption.OnLoad);
                        if(decoded.Frames.Count<2)throw new Exception("Missing GIF frames");
                        var pixels=ScrollStitcher.Read(decoded.Frames.Last());
                        if(pixels.Count(p=>((p>>16)&255)>220 && ((p>>8)&255)<125 && (p&255)<75)<300)
                            throw new Exception("Annotation missing from exported GIF");
                    }
                    else
                    {
                        var player=new MediaPlayer();
                        try
                        {
                            Exception? failure=null;
                            player.MediaFailed+=(_,e)=>failure=e.ErrorException;
                            player.Open(new Uri(path));
                            WaitUntil(()=>failure!=null || (player.NaturalDuration.HasTimeSpan && player.NaturalVideoWidth>0),"MP4 metadata");
                            if(failure!=null)throw new InvalidOperationException("MP4 playback failed",failure);
                            if(player.NaturalVideoWidth!=320 || player.NaturalVideoHeight!=240 || !player.NaturalDuration.HasTimeSpan ||
                                Math.Abs(MovieDuration(path)-Time("Elapsed").TotalSeconds)>.08)
                                throw new Exception($"MP4 playback {player.NaturalVideoWidth}x{player.NaturalVideoHeight}, duration {player.NaturalDuration}, expected {Time("Elapsed")}, bytes {new FileInfo(path).Length}");
                        }
                        finally {player.Close();}
                    }
                    Console.WriteLine($"PASS {(gif?"GIF ink and frames":"MP4 H.264 playback")} at 60 FPS setting, pause, active time {Time("Elapsed").TotalSeconds:F2}s");
                }
                finally {Call("Stop");if(File.Exists(path))File.Delete(path);}
            }
        }
        finally {ink.Children.Clear();}
        try { VerifyControls(panel,ink); }
        finally { if(panel.IsVisible)panel.Close(); }
    }
}
