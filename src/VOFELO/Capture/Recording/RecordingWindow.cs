using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.Win32;
using Forms=System.Windows.Forms;
using Rectangle=System.Drawing.Rectangle;

namespace VOFELO;

internal sealed class RecordingWindow : Window
{
    [DllImport("user32.dll")] private static extern bool SetWindowPos(nint window,nint after,int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] private static extern bool SetWindowDisplayAffinity(nint window,uint affinity);
    [DllImport("user32.dll",EntryPoint="GetWindowLongW")] private static extern int GetStyle(nint window,int index);
    [DllImport("user32.dll",EntryPoint="SetWindowLongW")] private static extern int SetStyle(nint window,int index,int style);
    private readonly Rectangle region;
    private readonly Window overlay;
    private readonly EditorWindow annotations;
    private readonly Button format,rate;
    private readonly Button record,pause,pen,undo,redo,indicator;
    private readonly TextBlock clock=new() { VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(8,0,5,0) };
    private readonly DispatcherTimer ticker=new() { Interval=TimeSpan.FromMilliseconds(120) };
    private readonly Forms.NotifyIcon tray;
    private readonly Forms.ContextMenuStrip trayMenu=new();
    private RegionRecorder? recorder;
    private bool finishing,choosing,paused,drawing,showCursor=true,hideForRecording;
    internal RecordingWindow(Rectangle region)
    {
        this.region=region;
        if(TryFindResource(typeof(Window)) is Style windowStyle) Style=windowStyle;
        Title=UiText.Get("区域录制");WindowStyle=WindowStyle.None;ResizeMode=ResizeMode.NoResize;
        SizeToContent=SizeToContent.WidthAndHeight;Topmost=true;ShowInTaskbar=false;
        var row=new StackPanel { Orientation=Orientation.Horizontal,Margin=new Thickness(5) };
        annotations=new EditorWindow(()=>CaptureWindow.Grab(region));
        var monitor=Forms.Screen.FromRectangle(region);
        var work=monitor.WorkingArea;
        double dpi=CaptureWindow.GetDpi(monitor)/96d;
        var viewport=new ScrollViewer { Content=row,MaxWidth=work.Width/dpi-2,HorizontalScrollBarVisibility=ScrollBarVisibility.Auto,VerticalScrollBarVisibility=ScrollBarVisibility.Disabled };
        Content=new Border { Child=viewport,Background=Palette.Card,CornerRadius=new CornerRadius(6),BorderBrush=Palette.Accent,BorderThickness=new Thickness(1) };
        void SizeButton(Button button,bool text=false)
        {
            button.MinWidth=text?52:36;
            button.MinHeight=32;button.Margin=new Thickness(2);
            button.Padding=new Thickness(text?8:4,2,text?8:4,2);
            button.VerticalAlignment=VerticalAlignment.Center;
        }
        Button Picker<T>(string name,T initial,T[] choices,Func<T,string> label)
        {
            var button=Icons.MenuButton(name,label(initial));
            var caption=Icons.ButtonText(button,label(initial));
            button.Content=caption;
            button.Tag=initial;SizeButton(button,true);
            foreach(var choice in choices)
            {
                var option=new MenuItem { Header=label(choice),Tag=choice,IsChecked=Equals(choice,initial) };
                option.Click+=(_,_)=>{
                    button.Tag=choice;caption.Text=label(choice);
                    foreach(MenuItem item in button.ContextMenu.Items)item.IsChecked=item==option;
                    UpdateClock();
                };
                button.ContextMenu.Items.Add(option);
            }
            row.Children.Add(button);return button;
        }
        format=Picker(UiText.Get("导出格式"),"GIF",new[]{"GIF","MP4"},value=>value);
        rate=Picker(UiText.Get("录制帧率"),30,new[]{5,10,15,24,30,45,60},value=>$"{value} FPS");
        Button Tool(string name,string symbol,Action action)
        {
            var b=new Button { Content=Icons.Glyph(symbol,20),ToolTip=name };
            SizeButton(b);
            AutomationProperties.SetName(b,name);
            b.Click+=(_,_)=>action();row.Children.Add(b);return b;
        }
        indicator=Tool(UiText.Get("录入鼠标指针"),"cursor",()=>{showCursor=!showCursor;UpdateControls();});
        record=Tool(UiText.Get("开始录制"),"record",()=>{if(recorder==null)_=StartAsync();else Finish();});
        pause=Tool(UiText.Get("暂停录制"),"pause",TogglePause);
        pen=Tool(UiText.Get("开启 / 退出标注"),"edit",ToggleInk);
        row.Children.Add(annotations.InlineBar);
        foreach(Panel group in annotations.InlineBar.Children)
            foreach(Button button in group.Children)SizeButton(button);
        undo=Tool(UiText.Get("撤销标注"),"arrow_undo",annotations.Undo);
        redo=Tool(UiText.Get("重做标注"),"arrow_redo",annotations.Redo);
        row.Children.Add(clock);
        Tool(UiText.Get("关闭录制栏"),"dismiss",Close);
        annotations.InlineBar.AddHandler(Button.ClickEvent,new RoutedEventHandler((_,_)=>{
            if(!drawing && recorder!=null)ToggleInk();
        }));
        var view=new Viewbox { Child=annotations.RecordingSurface,Stretch=Stretch.Fill };
        overlay=new Window { WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.NoResize,AllowsTransparency=true,
            Background=Brushes.Transparent,Topmost=true,ShowActivated=false,ShowInTaskbar=false,
            Content=new Border { Child=view,BorderBrush=Brushes.DeepSkyBlue,BorderThickness=new Thickness(1) } };
        void EditKey(object sender,KeyEventArgs e)
        {
            if(!drawing)return;
            if(e.Key==Key.Escape && !CaptureKeys.Typing()){ToggleInk();e.Handled=true;}
            else annotations.RecordingKeys(sender,e);
        }
        overlay.KeyDown+=EditKey;KeyDown+=EditKey;
        overlay.SourceInitialized+=(_,_)=>SetInkInput(false);
        tray=new Forms.NotifyIcon { Icon=System.Drawing.SystemIcons.Application,Text=UiText.Get("VOFELO 区域录制"),ContextMenuStrip=trayMenu };
        trayMenu.Items.Add(UiText.Get("暂停 / 继续"),null,(_,_)=>TogglePause());
        trayMenu.Items.Add(UiText.Get("暂停并设置标注"),null,(_,_)=>{if(!paused)TogglePause();WindowState=WindowState.Normal;Activate();});
        trayMenu.Items.Add(UiText.Get("停止并保存"),null,(_,_)=>Finish());
        ticker.Tick+=(_,_)=>UpdateClock();
        Loaded+=(_,_)=>{
            int w=(int)Math.Ceiling(ActualWidth*dpi),h=(int)Math.Ceiling(ActualHeight*dpi);
            int x=Math.Clamp(region.Left,work.Left,Math.Max(work.Left,work.Right-w));
            int preferred=region.Bottom+h+6<=work.Bottom?region.Bottom+6:region.Top-h-6;
            int y=Math.Clamp(preferred,work.Top,Math.Max(work.Top,work.Bottom-h));
            overlay.Show();
            SetWindowPos(new WindowInteropHelper(overlay).Handle,-1,region.Left-1,region.Top-1,region.Width+2,region.Height+2,0x10);
            Owner=overlay;
            var handle=new WindowInteropHelper(this).Handle;
            SetWindowPos(handle,-1,x,y,w,h,0x10);
            hideForRecording=!SetWindowDisplayAffinity(handle,0x11) && region.IntersectsWith(new Rectangle(x,y,w,h));
            UpdateControls();
        };
        Closing+=OnClosing;
        Closed+=(_,_)=>{ticker.Stop();tray.Dispose();trayMenu.Dispose();annotations.Close();overlay.Close();};
        UpdateControls();
    }
    private void SetInkInput(bool enabled)
    {
        var hwnd=new WindowInteropHelper(overlay).Handle;
        var style=GetStyle(hwnd,-20);
        SetStyle(hwnd,-20,enabled?style&~0x08000020:style|0x08000020);
        annotations.SetRecordingInput(enabled);
    }
    internal static bool ExcludeControls(Visual visual)=>
        PresentationSource.FromVisual(visual) is HwndSource source && SetWindowDisplayAffinity(source.Handle,0x11);
    private void ToggleInk()
    {
        if(recorder==null || finishing)return;
        drawing=!drawing;SetInkInput(drawing);UpdateControls();
    }
    private void TogglePause()
    {
        if(recorder==null || finishing)return;
        paused=!paused;
        if(!paused)ToolTipLifetime.SetRecordingActive(true);
        recorder.Pause(paused);
        if(paused)ToolTipLifetime.SetRecordingActive(false);
        UpdateControls();
        if(hideForRecording && !paused){annotations.HideToolSettings();WindowState=WindowState.Minimized;}
    }
    private void Finish()
    {
        if(recorder==null || finishing)return;
        finishing=true;recorder.Stop();UpdateControls();
    }
    private void OnClosing(object? sender,CancelEventArgs e)
    {
        if(recorder!=null || choosing){e.Cancel=true;Finish();}
    }
    private void UpdateControls()
    {
        bool active=recorder!=null;
        format.IsEnabled=rate.IsEnabled=indicator.IsEnabled=!active && !choosing;
        record.IsEnabled=!finishing && !choosing;
        record.Content=Icons.Glyph(active?"stop":"record",20);
        record.ToolTip=active?UiText.Get("停止并保存"):UiText.Get("开始录制");
        AutomationProperties.SetName(record,(string)record.ToolTip);
        pause.IsEnabled=pen.IsEnabled=undo.IsEnabled=redo.IsEnabled=active && !finishing;
        annotations.InlineBar.IsEnabled=active && !finishing;
        pause.Content=Icons.Glyph(paused?"play":"pause",20);pause.ToolTip=paused?UiText.Get("继续录制"):UiText.Get("暂停录制");
        AutomationProperties.SetName(pause,(string)pause.ToolTip);
        foreach(var (button,on) in new[]{(pen,drawing),(pause,paused),(indicator,showCursor)})
            System.Windows.Controls.Primitives.Selector.SetIsSelected(button,on);
        UpdateClock();
    }
    private void UpdateClock()
    {
        var limit=recorder?.Limit??TimeSpan.FromSeconds(Equals(format.Tag,"GIF")?60:300);
        clock.Text=(finishing?UiText.Get("保存中 "):paused?UiText.Get("已暂停 "):"")+(recorder?.Elapsed??TimeSpan.Zero).ToString(@"mm\:ss")+" / "+limit.ToString(@"mm\:ss");
    }
    private async Task StartAsync()
    {
        if(choosing || recorder!=null)return;
        choosing=true;UpdateControls();
        bool gif=Equals(format.Tag,"GIF");
        string ext=gif?"gif":"mp4";
        var dialog=new SaveFileDialog { Filter=UiText.Format("{0} 文件|*.{1}", ext.ToUpperInvariant(), ext),DefaultExt=ext,AddExtension=true,
            FileName=UiText.Format("录制_{0}.{1}", DateTime.Now.ToString("yyyyMMdd_HHmmss"), ext),OverwritePrompt=true };
        bool saved=false;
        try
        {
            if(dialog.ShowDialog(this)!=true)return;
            if(!string.Equals(System.IO.Path.GetExtension(dialog.FileName),"."+ext,StringComparison.OrdinalIgnoreCase))
            {
                MessageBox.Show(this,UiText.Format("当前格式为 {0}，请选择 .{1} 文件。", ext.ToUpperInvariant(), ext),UiText.Get("保存录制"));
                return;
            }
            ToolTipLifetime.SetRecordingActive(true);
            if(hideForRecording){tray.Visible=true;WindowState=WindowState.Minimized;}
            await Task.Delay(200);
            recorder=new RegionRecorder(region,dialog.FileName,gif,(int)rate.Tag,showCursor);
            choosing=false;UpdateControls();ticker.Start();
            await recorder.RunAsync();
            saved=true;
        }
        catch(Exception ex){WindowState=WindowState.Normal;MessageBox.Show(this,ex.Message,UiText.Get("录制失败"));}
        finally
        {
            ToolTipLifetime.SetRecordingActive(false);
            choosing=false;ticker.Stop();recorder=null;finishing=paused=drawing=false;
            SetInkInput(false);tray.Visible=false;
            if(saved)Close();else {WindowState=WindowState.Normal;UpdateControls();}
        }
    }
}
