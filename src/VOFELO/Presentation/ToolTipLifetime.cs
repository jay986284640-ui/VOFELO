using System;
using System.Diagnostics;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Threading;
using Forms = System.Windows.Forms;

namespace VOFELO;

internal sealed class ToolTipLifetime
{
    private static ToolTipLifetime? current;
    private static bool recordingActive;
    [System.Runtime.InteropServices.DllImport("user32.dll")]
    private static extern bool ShowWindow(IntPtr window,int command);
    private readonly ToolTip tip;
    private readonly FrameworkElement target;
    private readonly DispatcherTimer timer;
    private readonly Stopwatch elapsed=Stopwatch.StartNew();
    private readonly int duration;
    private readonly bool followPointer;
    private readonly Window? window;

    internal static void Register()
    {
        EventManager.RegisterClassHandler(typeof(ToolTip),FrameworkElement.LoadedEvent,
            new RoutedEventHandler((sender,_)=>Protect((ToolTip)sender)),true);
        EventManager.RegisterClassHandler(typeof(ToolTip),ToolTip.OpenedEvent,
            new RoutedEventHandler(OnOpened),true);
    }

    internal static void SetRecordingActive(bool active)
    {
        recordingActive=active;
        if(active && current!=null)Protect(current.tip);
    }

    private static void Protect(ToolTip tip)
    {
        if(!recordingActive || PresentationSource.FromVisual(tip) is not HwndSource source)return;
        if(RecordingWindow.ExcludeControls(tip))return;
        ShowWindow(source.Handle,0);
        tip.SetCurrentValue(ToolTip.IsOpenProperty,false);
    }

    private static void OnOpened(object sender,RoutedEventArgs e)
    {
        var tip=(ToolTip)sender;
        Protect(tip);
        if(!tip.IsOpen)return;
        if(tip.PlacementTarget is not FrameworkElement target || ReferenceEquals(current?.tip,tip))return;
        DismissCurrent();
        current=new ToolTipLifetime(tip,target);
    }

    private ToolTipLifetime(ToolTip tip,FrameworkElement target)
    {
        this.tip=tip;
        this.target=target;
        window=Window.GetWindow(target);
        int requested=ToolTipService.GetShowDuration(target);
        duration=requested==int.MaxValue?8000:requested;
        followPointer=target.IsMouseOver || !target.IsKeyboardFocusWithin;
        tip.Closed+=OnClosed;
        target.Unloaded+=OnUnavailable;
        target.IsVisibleChanged+=OnVisibilityChanged;
        if(window!=null)window.Deactivated+=OnDeactivated;
        Application.Current.Deactivated+=OnDeactivated;
        // Popup toolbars may move or detach without delivering a mouse-leave event.
        // Check only while a tooltip is open, using the physical cursor position.
        timer=new DispatcherTimer(DispatcherPriority.Background,tip.Dispatcher) { Interval=TimeSpan.FromMilliseconds(200) };
        timer.Tick+=CheckTarget;
        timer.Start();
    }

    private void CheckTarget(object? sender,EventArgs e)
    {
        if(elapsed.ElapsedMilliseconds>=duration || !target.IsVisible ||
            PresentationSource.FromVisual(target) is not HwndSource { IsDisposed:false })
        {
            Dismiss();
            return;
        }
        if(!followPointer)return;
        var cursor=Forms.Cursor.Position;
        var point=target.PointFromScreen(new Point(cursor.X,cursor.Y));
        if(!new Rect(target.RenderSize).Contains(point))Dismiss();
    }

    internal static void DismissCurrent()=>current?.Dismiss();
    private void OnUnavailable(object sender,RoutedEventArgs e)=>Dismiss();
    private void OnDeactivated(object? sender,EventArgs e)=>Dismiss();
    private void OnVisibilityChanged(object sender,DependencyPropertyChangedEventArgs e)
    {
        if(!target.IsVisible)Dismiss();
    }

    private void Dismiss()
    {
        Detach();
        tip.SetCurrentValue(ToolTip.IsOpenProperty,false);
    }

    private void OnClosed(object sender,RoutedEventArgs e)=>Detach();
    private void Detach()
    {
        timer.Stop();
        timer.Tick-=CheckTarget;
        tip.Closed-=OnClosed;
        target.Unloaded-=OnUnavailable;
        target.IsVisibleChanged-=OnVisibilityChanged;
        if(window!=null)window.Deactivated-=OnDeactivated;
        Application.Current.Deactivated-=OnDeactivated;
        if(ReferenceEquals(current,this))current=null;
    }
}
