using System;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using System.Windows.Threading;
using Forms=System.Windows.Forms;
using VOFELO;

internal static class DelayedScrollCheck
{
    [DllImport("user32.dll")] private static extern void mouse_event(uint flags,uint dx,uint dy,uint data,UIntPtr extra);
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(System.Drawing.Point p);
    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern IntPtr LoadKeyboardLayout(string layout,uint flags);
    [DllImport("user32.dll")] private static extern void keybd_event(byte key,byte scan,uint flags,UIntPtr extra);
    private static void Press(byte key)
    {
        keybd_event(key,0,0,UIntPtr.Zero);
        keybd_event(key,0,2,UIntPtr.Zero);
    }

    private static FrameworkElement? FindControl(DependencyObject node,string name)
    {
        if(node is FrameworkElement b && b.IsVisible && AutomationProperties.GetName(b)==name)return b;
        for(int i=0;i<VisualTreeHelper.GetChildrenCount(node);i++)
            if(FindControl(VisualTreeHelper.GetChild(node,i),name) is FrameworkElement child)return child;
        return null;
    }
    private static bool Click(ButtonBase b)
    {
        var point=b.PointToScreen(new Point(b.ActualWidth/2,b.ActualHeight/2));
        var center=new System.Drawing.Point((int)point.X,(int)point.Y);
        // Let WPF update hit testing after moving the pointer before sending the click.
        if(Forms.Cursor.Position!=center || !b.IsMouseOver)
        {
            Forms.Cursor.Position=center;
            return false;
        }
        mouse_event(2,0,0,0,UIntPtr.Zero);
        mouse_event(4,0,0,0,UIntPtr.Zero);
        return true;
    }
    internal static void Run(bool keyboard=false)
    {
        var app=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
        app.Resources.MergedDictionaries.Add(new ResourceDictionary { Source=new Uri("/VOFELO;component/Assets/FluentIcons.xaml",UriKind.Relative) });
        // The scroll buttons need a painted hit surface. The target window uses a
        // separate dispatcher, so share only frozen brushes across the two threads.
        app.Resources.Add("Field",Brushes.White);
        app.Resources.Add("Hover",Brushes.LightGray);
        app.Resources.Add("Text",Brushes.Black);
        app.Resources.Add("Accent",Brushes.Teal);
        app.Resources.Add("OnAccent",Brushes.White);
        app.Resources.Add("Line",Brushes.Gray);
        app.Resources.Add("DropdownMenuItem",new Style(typeof(System.Windows.Controls.MenuItem)));
        SynchronizationContext.SetSynchronizationContext(new DispatcherSynchronizationContext());
        var previous=Forms.Cursor.Position;
        var bounds=Forms.Screen.FromPoint(previous).Bounds;
        using var ready=new ManualResetEventSlim();
        Window targetWindow=null!;
        System.Windows.Controls.ScrollViewer scroller=null!;
        var thread=new Thread(()=>{
            var rows=new System.Windows.Controls.StackPanel();
            for(int i=0;i<300;i++)
                rows.Children.Add(new System.Windows.Controls.TextBlock { Text=$"{i}   {new string((char)('A'+i%26),12+i%50)}",FontSize=22 });
            scroller=new System.Windows.Controls.ScrollViewer { Content=rows };
            targetWindow=new Window { Content=scroller, Background=Brushes.White,Topmost=true,
                WindowStyle=WindowStyle.None, WindowStartupLocation=WindowStartupLocation.CenterScreen, Width=850,Height=600 };
            targetWindow.Closed+=(_,_)=>Dispatcher.CurrentDispatcher.BeginInvokeShutdown(DispatcherPriority.Normal);
            targetWindow.Show();
            targetWindow.Activate();
            targetWindow.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle,new Action(ready.Set));
            Dispatcher.Run();
        });
        thread.IsBackground=true;
        thread.SetApartmentState(ApartmentState.STA);thread.Start();
        var startup=System.Diagnostics.Stopwatch.StartNew();
        while(!ready.Wait(20))
        {
            if(startup.Elapsed.TotalSeconds>15)throw new TimeoutException("Scroll target did not become ready");
            app.Dispatcher.Invoke(()=>{},DispatcherPriority.ApplicationIdle);
        }
        Console.WriteLine("Scroll target ready");
        try
        {
            var target=targetWindow.Dispatcher.Invoke(()=>targetWindow.PointToScreen(new Point(310,250)));
            Forms.Cursor.Position=new System.Drawing.Point((int)target.X,(int)target.Y);
            var targetHandle=targetWindow.Dispatcher.Invoke(()=>new System.Windows.Interop.WindowInteropHelper(targetWindow).Handle);
            if(WindowFromPoint(Forms.Cursor.Position)!=targetHandle)throw new Exception("Test scroll viewer is covered");
            if(keyboard)
            {
                mouse_event(2,0,0,0,UIntPtr.Zero);
                mouse_event(4,0,0,0,UIntPtr.Zero);
            }
            var main=new MainWindow();
            var settings=(Settings)typeof(MainWindow).GetField("settings",BindingFlags.NonPublic|BindingFlags.Instance)!.GetValue(main)!;
            if(keyboard)
            {
                if(LoadKeyboardLayout("00000409",1)==IntPtr.Zero)throw new Exception("English keyboard layout unavailable");
                settings.ShortcutEnabled["延时截图"]=true;
                settings.ExtraHotkeys["延时截图"]="F23";
                new System.Windows.Interop.WindowInteropHelper(main).EnsureHandle();
            }
            var loop=new DispatcherFrame();
            var watch=System.Diagnostics.Stopwatch.StartNew();
            var timer=new DispatcherTimer { Interval=TimeSpan.FromMilliseconds(100) };
            int stage=0;
            int dragStep=0;
            Point gripStart=default,selectionStart=default;
            long shiftedAt=0;
            bool passed=false;
            timer.Tick+=(_,_)=>{
                var selection=app.Windows.OfType<CaptureWindow>().FirstOrDefault(w=>w.IsVisible);
                var session=app.Windows.OfType<Window>().FirstOrDefault(w=>w.IsVisible && w.Title=="长截图");
                // Check before any early return, including waiting for keyboard focus.
                if(watch.Elapsed.TotalSeconds>18)
                {
                    timer.Stop();
                    var panel=session?.Content as System.Windows.Controls.DockPanel;
                    var status=panel?.Children.OfType<System.Windows.Controls.TextBlock>().FirstOrDefault()?.Text;
                    Console.WriteLine($"Scroll timeout: target={targetHandle}, cursor window={WindowFromPoint(Forms.Cursor.Position)}, status={status}, stage={stage}, drag={dragStep}, foreground={GetForegroundWindow()}");
                    session?.Close();
                    selection?.Close();
                    loop.Continue=false;
                    return;
                }
                if(stage==0 && selection!=null && FindControl(selection,"截长图模式") is ButtonBase start)
                {
                    if(!start.IsEnabled)
                    {
                        var desktop=Forms.SystemInformation.VirtualScreen;
                        var editor=app.Windows.OfType<EditorWindow>().Single();
                        typeof(EditorWindow).GetMethod("CropTo",BindingFlags.NonPublic|BindingFlags.Instance)!.Invoke(editor,
                            new object[]{new Rect(bounds.Left-desktop.Left,bounds.Top-desktop.Top,bounds.Width,bounds.Height)});
                        selection.UpdateLayout();
                    }
                    if(keyboard)
                    {
                        if(GetForegroundWindow()!=new System.Windows.Interop.WindowInteropHelper(selection).Handle)
                            throw new Exception("Delayed selection does not have keyboard focus");
                        if(!selection.IsKeyboardFocusWithin)return;
                        Press(0x4C);
                    }
                    else
                    {
                        var grip=FindControl(selection,"拖动截图操作栏") ?? throw new Exception("Missing regular capture toolbar grip");
                        var frame=selection.SelectionCanvas.Children.OfType<System.Windows.Shapes.Rectangle>().First();
                        var position=grip.PointToScreen(new Point(grip.ActualWidth/2,grip.ActualHeight/2));
                        if(dragStep==0)
                        {
                            gripStart=position;selectionStart=frame.PointToScreen(new Point());
                            Forms.Cursor.Position=new System.Drawing.Point((int)position.X,(int)position.Y);
                            mouse_event(2,0,0,0,UIntPtr.Zero);dragStep++;return;
                        }
                        if(dragStep==1)
                        {
                            Forms.Cursor.Position=new System.Drawing.Point((int)gripStart.X+32,(int)gripStart.Y+24);
                            dragStep++;return;
                        }
                        if(dragStep==2)
                        {
                            mouse_event(4,0,0,0,UIntPtr.Zero);
                            if(Math.Abs(position.X-gripStart.X-32)>1 || Math.Abs(position.Y-gripStart.Y-24)>1 || frame.PointToScreen(new Point())!=selectionStart)
                                throw new Exception($"Incorrect regular toolbar drag: {position-gripStart}");
                            dragStep++;
                            return;
                        }
                        if(!Click(start))return;
                    }
                    Console.WriteLine("Long capture requested");
                    stage++;
                }
                else if(stage==1 && session!=null && FindControl(session,"纵向滚动") is ButtonBase down)
                {
                    if(keyboard && shiftedAt==0)
                    {
                        scroller.Dispatcher.Invoke(()=>((UIElement)scroller.Content).RenderTransform=new TranslateTransform(-12,0));
                        shiftedAt=watch.ElapsedMilliseconds;
                        return;
                    }
                    if(keyboard && watch.ElapsedMilliseconds-shiftedAt<850)return;
                    if(!down.IsEnabled)throw new Exception("Idle page motion disabled vertical scrolling");
                    if(!Click(down))return;
                    stage++;
                    Console.WriteLine("Automatic scrolling requested");
                }
                else if(stage==2 && session!=null)
                {
                    var stitcher=(ScrollStitcher)session.GetType().GetField("stitcher",BindingFlags.NonPublic|BindingFlags.Instance)!.GetValue(session)!;
                    passed=stitcher.Height>=bounds.Height+96 && scroller.Dispatcher.Invoke(()=>scroller.VerticalOffset)>=96;
                }
                if(passed)
                { timer.Stop();session?.Close();selection?.Close();loop.Continue=false; }
            };
            timer.Start();if(keyboard)Press(0x86);else main.Capture(delay:1);
            Dispatcher.PushFrame(loop);
            if(!passed)throw new Exception($"Delayed automatic scroll failed at stage {stage}, offset {scroller.Dispatcher.Invoke(()=>scroller.VerticalOffset)}");
            Console.WriteLine("PASS delayed screenshot to long capture with physical toolbar clicks, scroll viewer movement and stitched growth");
        }
        finally
        {
            mouse_event(4,0,0,0,UIntPtr.Zero);
            Forms.Cursor.Position=previous;
            targetWindow.Dispatcher.InvokeAsync(targetWindow.Close);
            if(!thread.Join(5000))Console.Error.WriteLine("Scroll target did not close within 5 seconds");
        }
    }
}
