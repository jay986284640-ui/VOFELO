using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Input;
using System.Windows.Media.Imaging;
using Forms=System.Windows.Forms;

namespace VOFELO;
public sealed class MainWindow : Window
{
    private const string DelayedShortcut="延时截图";
    private Settings settings=Storage.Load();
    private readonly PluginCatalog plugins=PluginCatalog.Load();
    private Hotkeys? hotkeys;
    private readonly Dictionary<int,string> hotkeyErrors=new();
    private readonly Dictionary<int,Button> hotkeyIndicators=new();
    private CancellationTokenSource? request;
    private readonly TextBox input=new() { AcceptsReturn=true, TextWrapping=TextWrapping.Wrap, MinHeight=120, VerticalScrollBarVisibility=ScrollBarVisibility.Auto };
    private readonly TextBox output=new() { AcceptsReturn=true, TextWrapping=TextWrapping.Wrap, MinHeight=150, VerticalScrollBarVisibility=ScrollBarVisibility.Auto };
    private readonly TextBlock status=new() { Margin=new Thickness(8), Text="就绪" };
    private readonly ListBox historyList=new();
    private readonly ListBox wordsList=new();
    private readonly List<BitmapSource> history=new();
    private readonly List<Word> words;
    private readonly TabControl tabs=new();
    private Window? settingsWindow;
    private TranslationWindow? translationWindow;
    private readonly Image preview=new() { MaxHeight=260, Stretch=System.Windows.Media.Stretch.Uniform };
    private readonly TextBox ocrText=new() { AcceptsReturn=true, TextWrapping=TextWrapping.Wrap, MinHeight=90 };
    private bool capturing;
    private CancellationTokenSource? countdown;
    public MainWindow()
    {
        Style=(Style)Application.Current.FindResource(typeof(Window));
        Title="VOFELO · 翻译与 OCR"; Width=940; Height=720; MinWidth=700; MinHeight=500;
        words=Storage.LoadWords(); var root=new DockPanel(); var actions=new WrapPanel(); DockPanel.SetDock(actions,Dock.Top); root.Children.Add(actions);
        AddButton(actions,"区域截图",()=>Capture()); AddButton(actions,"延时截图",DelayedCapture); AddButton(actions,"截图 OCR",()=>Capture(true));
        AddButton(actions,"全屏截图",()=>Capture(false,0,true)); AddButton(actions,"退出",()=>Application.Current.Shutdown());
        DockPanel.SetDock(status,Dock.Bottom); root.Children.Add(status); root.Children.Add(tabs); Content=root;
        BuildTranslate(); BuildHistory(); BuildWords();
        var context=new ContextMenu(); var configure=new MenuItem { Header="配置外接服务与快捷键" }; configure.Click+=(_,_)=>OpenSettings(); context.Items.Add(configure); ContextMenu=context;
        SourceInitialized+=(_,_)=> { hotkeys=new Hotkeys(new WindowInteropHelper(this).Handle); RegisterKeys(); };
        Closing+=(_,e)=> { e.Cancel=true; Hide(); };
        Application.Current.Exit+=(_,_)=> { countdown?.Cancel(); request?.Cancel(); hotkeys?.Dispose(); history.Clear(); StopSpeech(); };
    }
    public void Reveal() { Show(); WindowState=WindowState.Normal; Activate(); }
    private static void AddButton(Panel panel,string label,Action action,bool compact=false) { var button=Icons.Button(label,compact); button.Click+=(_,_)=> { try { action(); } catch(Exception ex) { MessageBox.Show(ex.Message,"操作失败"); } }; panel.Children.Add(button); }
    private void RegisterKeys()
    {
        hotkeys?.Clear(); hotkeyErrors.Clear(); if(hotkeys==null)return;
        void Register(int id,string value,Action action) { string name=id==1?"区域截图":id==2?"选中文字翻译":id==3?"截图 OCR":DelayedShortcut; if(settings.ShortcutEnabled?.GetValueOrDefault(name,true)==false)return; try { hotkeys.Register(id,value,action); } catch(Exception ex) { hotkeyErrors[id]=ex.Message; status.Text=ex.Message; } }
        Register(1,settings.CaptureHotkey,()=>Capture()); Register(2,settings.TranslateHotkey,()=>_=TranslateSelection()); Register(3,settings.OcrHotkey,()=>Capture(true));
        Register(4,settings.ExtraHotkeys?.GetValueOrDefault(DelayedShortcut) ?? "",DelayedCapture);
        UpdateHotkeyIndicators();
    }
    private void UpdateHotkeyIndicators()
    {
        foreach(var pair in hotkeyIndicators)
        {
            bool failed=hotkeyErrors.TryGetValue(pair.Key,out var error);
            pair.Value.ToolTip=failed?new ToolTip { Content=new TextBlock { Text=error, Foreground=System.Windows.Media.Brushes.WhiteSmoke, TextWrapping=TextWrapping.Wrap, MaxWidth=350, Margin=new Thickness(0) } }:null;
            System.Windows.Automation.AutomationProperties.SetHelpText(pair.Value,error ?? "");
            pair.Value.Visibility=failed?Visibility.Visible:Visibility.Hidden;
        }
    }
    private async Task TranslateSelection()
    {
        var anchor = new System.Drawing.Rectangle(Forms.Cursor.Position, new System.Drawing.Size(1, 1));
        try
        {
            var fallback = anchor;
            var selectionBounds = Task.Run(() => TranslationPlacement.ReadSelection(fallback));
            // Wait until the global shortcut modifiers are released before sending Copy.
            for(int i=0;i<40 && Keyboard.Modifiers!=ModifierKeys.None;i++)await Task.Delay(25);
            uint clipboardVersion=GetClipboardSequenceNumber();
            Forms.SendKeys.SendWait("^c");
            await Task.Delay(180);
            string selected=GetClipboardSequenceNumber()!=clipboardVersion && Clipboard.ContainsText()?Clipboard.GetText():"";
            if(translationWindow is null || !translationWindow.IsLoaded)translationWindow=new TranslationWindow(plugins,()=>settings);
            if (selected.Length > 0 && await Task.WhenAny(selectionBounds, Task.Delay(100)) == selectionBounds)
                anchor = await selectionBounds;
            translationWindow.ShowForText(selected, anchor);
        }
        catch(Exception ex) { status.Text="读取选中文字失败："+ex.Message;if(translationWindow is null || !translationWindow.IsLoaded)translationWindow=new TranslationWindow(plugins,()=>settings);translationWindow.ShowForText("", anchor); }
    }
    [System.Runtime.InteropServices.DllImport("user32.dll")]
    private static extern uint GetClipboardSequenceNumber();
    private void BuildTranslate()
    {
        var panel=new StackPanel { Margin=new Thickness(10) }; panel.Children.Add(new TextBlock { Text="单词 / 原句" }); panel.Children.Add(input);
        var bar=new WrapPanel(); panel.Children.Add(bar);
        AddButton(bar,"翻译 / 重试",()=>_=Translate());
        AddButton(bar,"Google 查询",()=> { if(string.IsNullOrWhiteSpace(input.Text))return; Process.Start(new ProcessStartInfo("https://www.google.com/search?q="+Uri.EscapeDataString("define "+input.Text.Trim())) { UseShellExecute=true }); });
        AddButton(bar,"读取剪贴板",()=> { if(Clipboard.ContainsText())input.Text=Clipboard.GetText(); });
        AddButton(bar,"取消请求",()=>request?.Cancel()); AddButton(bar,"朗读英文",()=>Speak(input.Text)); AddButton(bar,"停止朗读",StopSpeech);
        panel.Children.Add(new TextBlock { Text="单词释义 / 句子翻译" }); panel.Children.Add(output); var bottom=new WrapPanel(); panel.Children.Add(bottom);
        AddButton(bottom,"复制结果",()=>Clipboard.SetText(output.Text)); AddButton(bottom,"收藏到单词本",()=> { var word=new Word(input.Text.Trim(),output.Text.Trim(),""); if(word.Text.Length==0)return; if(words.Any(x=>string.Equals(x.Text,word.Text,StringComparison.OrdinalIgnoreCase))) { status.Text="单词已存在"; return; } var updated=words.Append(word).ToList(); Storage.SaveWords(updated); words.Add(word); RefreshWords(); status.Text="已收藏"; });
        panel.Children.Add(new TextBlock { Text="Google 查询当前通过浏览器打开词典结果，尚未内嵌词典接口。翻译、文字识别与朗读由外接服务中的已启用插件提供。", TextWrapping=TextWrapping.Wrap, Margin=new Thickness(6) });
        panel.Children.Add(new TextBlock { Text="图片" }); panel.Children.Add(preview);
        var imageBar=new WrapPanel(); panel.Children.Add(imageBar);
        AddButton(imageBar,"识别当前图片",()=> { if(preview.Source is BitmapSource image)Recognize(image); });
        panel.Children.Add(new TextBlock { Text="OCR 内容（可编辑）" }); panel.Children.Add(ocrText);
        var ocrBar=new WrapPanel(); panel.Children.Add(ocrBar);
        AddButton(ocrBar,"将 OCR 内容用于翻译",()=> { input.Text=ocrText.Text; _=Translate(); });
        AddButton(ocrBar,"复制 OCR 内容",()=> { if(ocrText.Text.Length>0)Clipboard.SetText(ocrText.Text); });
        AddButton(ocrBar,"朗读 OCR 内容",()=>Speak(ocrText.Text));
        tabs.Items.Add(new TabItem { Header="翻译与朗读",Content=new ScrollViewer { Content=panel, VerticalScrollBarVisibility=ScrollBarVisibility.Auto } });
    }
    private async Task Translate()
    {
        string text=input.Text;
        if(string.IsNullOrWhiteSpace(text))return;
        var enabled=plugins.Services.Where(s=>s.Enabled && s.Kind=="translate").ToList();
        if(enabled.Count==0){status.Text="没有启用的翻译插件，请在外接服务中启用一个插件。";return;}
        await Run(async token=>
        {
            var results=new List<string>();
            foreach(var service in enabled)
            {
                token.ThrowIfCancellationRequested();
                try{var value=await PotRuntime.InvokeAsync(service,text,"en","zh_cn",settings,token);results.Add($"【{service.Name}】\n{value}");}
                catch(Exception ex) when(ex is not OperationCanceledException){results.Add($"【{service.Name}】\n请求失败：{ex.Message}");}
            }
            return string.Join(Environment.NewLine+Environment.NewLine,results);
        });
    }
    private async Task Run(Func<CancellationToken,Task<string>> action, Action<string>? onSuccess=null)
    {
        if(request!=null) { status.Text="请先取消当前请求或等待完成"; return; }
        using var cancellation=new CancellationTokenSource(); request=cancellation; status.Text="请求中…";
        try { var result=await action(cancellation.Token); cancellation.Token.ThrowIfCancellationRequested(); if(onSuccess==null)output.Text=result; else onSuccess(result); status.Text="完成"; }
        catch(OperationCanceledException) { status.Text=cancellation.IsCancellationRequested?"已取消":"请求超时，可重试"; }
        catch(Exception ex) { status.Text="请求失败："+ex.Message; }
        finally { request=null; }
    }
    private CancellationTokenSource? speech;
    private System.Windows.Media.MediaPlayer? player;
    private string? audioPath;
    private async void Speak(string value)
    {
        if(string.IsNullOrWhiteSpace(value))return;
        StopSpeech();
        using var cancel=new CancellationTokenSource();speech=cancel;
        try
        {
            var enabled=plugins.Services.Where(s=>s.Enabled && s.Kind=="tts").ToList();
            if(enabled.Count==0)
            {
                status.Text="没有启用的语音合成插件，请在外接服务中启用插件。";return;
            }
            foreach(var service in enabled)
            {
                cancel.Token.ThrowIfCancellationRequested();
                try
                {
                    string result=await PotRuntime.InvokeAsync(service,value,value.Any(c=>c>='\u4e00' && c<='\u9fff')?"zh_cn":"en","",settings,cancel.Token);
                    cancel.Token.ThrowIfCancellationRequested();
                    var bytes=Convert.FromBase64String(result);
                    if(bytes.Length==0)throw new InvalidOperationException("插件返回了空音频");
                    string ext=bytes.AsSpan().StartsWith("RIFF"u8)?".wav":".mp3";
                    audioPath=System.IO.Path.Combine(System.IO.Path.GetTempPath(),Guid.NewGuid()+ext);
                    System.IO.File.WriteAllBytes(audioPath,bytes);
                    var active=new System.Windows.Media.MediaPlayer();player=active;
                    var ended=new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                    active.MediaEnded+=(_,_)=>ended.TrySetResult(true);
                    active.MediaFailed+=(_,e)=>ended.TrySetException(e.ErrorException);
                    active.Open(new Uri(audioPath));active.Play();
                    using(cancel.Token.Register(()=>{active.Stop();ended.TrySetCanceled(cancel.Token);}))await ended.Task;
                    if(player==active)player=null;active.Close();
                    if(audioPath!=null){try{System.IO.File.Delete(audioPath);}catch(System.IO.IOException){}audioPath=null;}
                }
                catch(Exception ex) when(ex is not OperationCanceledException){status.Text=$"{service.Name} 朗读失败：{ex.Message}";}
            }
        }
        catch(OperationCanceledException){}
        catch(Exception ex){status.Text="朗读失败："+ex.Message;}
        finally{if(speech==cancel)speech=null;}
    }
    private void StopSpeech()
    {
        speech?.Cancel();player?.Close();player=null;
        if(audioPath!=null){try{System.IO.File.Delete(audioPath);}catch(System.IO.IOException){}audioPath=null;}
    }
    private void DelayedCapture()=>Capture(delay:settings.DelayedCaptureSeconds);
    public async void Capture(bool ocr=false,int delay=0,bool full=false)
    {
        if(capturing)return;
        if(countdown!=null)
        {
            countdown.Cancel();
            if(delay>0)return;
        }
        bool acquired=false;
        try
        {
            var capturePointer=Forms.Cursor.Position;
            var screen=Forms.Screen.FromPoint(capturePointer);
            ToolTipLifetime.DismissCurrent();
            if(delay>0)
            {
                using var pending=new CancellationTokenSource();
                countdown=pending;
                try
                {
                    await CaptureCountdown.WaitAsync(screen,delay,pending.Token);
                    pending.Token.ThrowIfCancellationRequested();
                }
                catch(OperationCanceledException) when(pending.IsCancellationRequested) { return; }
                finally { countdown=null; }
            }
            capturing=acquired=true;
            if(delay==0)
            {
                await Task.Delay(180);
                screen=Forms.Screen.FromPoint(Forms.Cursor.Position);
            }
            var virtualBounds=delay>0 ? screen.Bounds : Forms.SystemInformation.VirtualScreen; var image=CaptureWindow.Grab(virtualBounds);
            void Open(BitmapSource bitmap)
            {
                preview.Source=bitmap; Remember(bitmap);
                if(ocr)Recognize(bitmap);
                else new EditorWindow(bitmap,Remember,Recognize,history.ToArray()).Show();
            }
            if(full)Open(image);
            else { var selection=new CaptureWindow(virtualBounds,screen,image,history.ToArray(),selectDesktop:delay>0,selectForOcr:ocr); selection.Captured+=Open; selection.Copied+=Remember; selection.Recognized+=bitmap=> { Remember(bitmap); Dispatcher.BeginInvoke(()=>Recognize(bitmap)); }; selection.ShowDialog();
                if (selection.LongRegion is System.Drawing.Rectangle region)
                {
                    await Task.Delay(160);
                    var session = new LongCaptureWindow(region, CaptureWindow.Grab(region), Remember,
                        Recognize)
                        { PreferredScrollPoint=delay>0 ? capturePointer : null };
                    session.ShowDialog();
                }
                else if(selection.RecordingRegion is System.Drawing.Rectangle recording)
                {
                    await Task.Delay(160);
                    var session=new RecordingWindow(recording);
                    var closed=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
                    session.Closed+=(_,_)=>closed.TrySetResult();
                    session.Show();
                    await closed.Task;
                }
            }
        }
        catch(Exception ex) { MessageBox.Show(ex.Message,"截图失败"); }
        finally { if(acquired)capturing=false; }
    }
    private void Recognize(BitmapSource image)
    {
        preview.Source=image;
        var window=new OcrWindow(image,()=>settings,plugins,OpenOcrSettings,
            result=>{Reveal();tabs.SelectedIndex=0;ocrText.Text=result;input.Text=result;_=Translate();});
        window.Show();
    }
    private void OpenOcrSettings()
    {
        OpenSettings();
        if(settingsWindow?.Content is DockPanel layout)
            foreach(var navigation in layout.Children.OfType<TabControl>())
            {
                var tab=navigation.Items.OfType<TabItem>().First(t=>Equals(t.Tag,"外接服务"));
                navigation.SelectedItem=tab;
                ((PluginServicesPage)tab.Content).SelectCategory("recognize");
            }
    }
    private void Remember(BitmapSource bitmap)
    {
        if(!settings.HistoryEnabled)return;
        if(history.Count>0 && ReferenceEquals(history[^1],bitmap))return;
        history.Add(bitmap); while(history.Count>30)history.RemoveAt(0);
        historyList.ItemsSource=null; historyList.ItemsSource=history.Select((x,i)=>$"截图 {i+1} · {x.PixelWidth} × {x.PixelHeight}").ToList();
    }
    private void BuildHistory()
    {
        var panel=new DockPanel(); var bar=new WrapPanel(); DockPanel.SetDock(bar,Dock.Top); panel.Children.Add(bar);
        AddButton(bar,"打开",()=> { int i=historyList.SelectedIndex; if(i>=0)new EditorWindow(history[i],Remember,Recognize,history.ToArray()).Show(); });
        AddButton(bar,"清空",()=> { history.Clear(); historyList.ItemsSource=null; }); panel.Children.Add(historyList); tabs.Items.Add(new TabItem { Header="截图历史（本次运行）",Content=panel });
    }
    private void BuildWords()
    {
        var panel=new DockPanel(); var bar=new WrapPanel(); DockPanel.SetDock(bar,Dock.Top); panel.Children.Add(bar);
        AddButton(bar,"删除选中",()=> { if(wordsList.SelectedItem is not Word selected)return; var updated=words.Where(x=>x!=selected).ToList(); Storage.SaveWords(updated); words.Remove(selected); RefreshWords(); });
        AddButton(bar,"打开存储目录",()=>Process.Start(new ProcessStartInfo(Storage.Root) { UseShellExecute=true }));
        AddButton(bar,"导出 TXT / CSV",()=> {
            var dialog=new Microsoft.Win32.SaveFileDialog { Filter="TXT 单词本|*.txt|CSV 表格|*.csv",FileName="words",OverwritePrompt=true };
            if(dialog.ShowDialog()==true)Storage.WriteAtomic(dialog.FileName,WordExchange.Export(words,dialog.FilterIndex==2));
        });
        AddButton(bar,"导入 TXT / CSV",()=> {
            var dialog=new Microsoft.Win32.OpenFileDialog { Filter="单词本|*.txt;*.csv" }; if(dialog.ShowDialog()!=true)return;
            var imported=WordExchange.Import(System.IO.File.ReadAllText(dialog.FileName),System.IO.Path.GetExtension(dialog.FileName).Equals(".csv",StringComparison.OrdinalIgnoreCase));
            var updated=words.Concat(imported).Where(x=>!string.IsNullOrWhiteSpace(x.Text)).DistinctBy(x=>x.Text.Trim(),StringComparer.OrdinalIgnoreCase).ToList();
            Storage.SaveWords(updated); words.Clear();words.AddRange(updated);RefreshWords();status.Text="导入完成，重复单词保留原记录";
        });
        var search=new TextBox { Width=150 }; bar.Children.Add(search); search.TextChanged+=(_,_)=> {wordsList.ItemsSource=words.Where(x=>x.Text.Contains(search.Text,StringComparison.OrdinalIgnoreCase)||x.Meaning.Contains(search.Text,StringComparison.OrdinalIgnoreCase)).ToList();};
        panel.Children.Add(wordsList); tabs.Items.Add(new TabItem { Header="单词本",Content=panel }); RefreshWords();
    }
    private void RefreshWords() { wordsList.ItemsSource=null; wordsList.ItemsSource=words.ToList(); }
    public void OpenSettings()
    {
        if(settingsWindow!=null) { settingsWindow.Show(); settingsWindow.WindowState=WindowState.Normal; settingsWindow.Activate(); return; }
        var appIcon=new System.Windows.Media.Imaging.BitmapImage(new Uri("pack://application:,,,/VOFELO;component/Assets/AppIcon.ico",UriKind.Absolute));
        settingsWindow=new Window { Title="VOFELO 设置中心", Icon=appIcon, Width=864, Height=580, MinWidth=820, MinHeight=480, WindowStartupLocation=WindowStartupLocation.CenterScreen };
        settingsWindow.Closed+=(_,_)=>settingsWindow=null;
        var navigation=new TabControl();
        var groups=new Dictionary<string,StackPanel>();
        StackPanel Section(string name)
        {
            string group=name switch { "开机启动" or "网络代理"=>"常规设置", "翻译对接设置" or "OCR 设置"=>"外接服务", "检查更新" or "关于应用"=>"关于应用", _=>"快捷键" };
            if(!groups.TryGetValue(group,out var page))
            {
                page=new StackPanel { Margin=new Thickness(8) }; groups.Add(group,page);
                page.Children.Add(new TextBlock { Text=group, FontSize=20, FontWeight=FontWeights.SemiBold, Margin=new Thickness(6,2,6,10) });
                var tab=new TabItem { Header=Icons.Label(group), Tag=group, Content=new ScrollViewer { Content=page, VerticalScrollBarVisibility=ScrollBarVisibility.Auto } };
                System.Windows.Automation.AutomationProperties.SetName(tab,group);
                navigation.Items.Add(tab);
            }
            var content=new StackPanel();
            content.Children.Add(new TextBlock { Text=name, FontSize=16, FontWeight=FontWeights.SemiBold, Margin=new Thickness(6,2,6,8) });
            page.Children.Add(new Border { Background=new System.Windows.Media.SolidColorBrush(System.Windows.Media.Color.FromRgb(42,42,42)), CornerRadius=new CornerRadius(14), Padding=new Thickness(10), Margin=new Thickness(0,0,0,10), Child=content });
            return content;
        }
        var servicesPage=new PluginServicesPage(plugins);
        var servicesTab=new TabItem {Header=Icons.Label("外接服务"),Tag="外接服务",Content=servicesPage};
        System.Windows.Automation.AutomationProperties.SetName(servicesTab,"外接服务");
        navigation.Items.Add(servicesTab);
        var panel=Section("快捷键设置");
        TextBox Field(string label,string value) { panel.Children.Add(new TextBlock { Text=label }); var box=new TextBox { Text=value }; panel.Children.Add(box); return box; }
        panel.Children.Clear();
        var shortcutPage=panel;
        shortcutPage.Focusable=true;
        KeyboardNavigation.SetIsTabStop(shortcutPage,false);
        // Restore focus to the page when switching windows. A recording field should
        // receive the next keystroke only after the user clicks it or tabs to it.
        settingsWindow.Activated+=(sender,_)=>{
            if(!shortcutPage.IsVisible || Mouse.LeftButton==MouseButtonState.Pressed)return;
            var window=(Window)sender!;
            // WM_SETFOCUS can restore the previous TextBox after Activated returns.
            window.Dispatcher.InvokeAsync(()=>{
                if(window.IsActive && shortcutPage.IsVisible && Mouse.LeftButton!=MouseButtonState.Pressed)
                    Keyboard.Focus(shortcutPage);
            },System.Windows.Threading.DispatcherPriority.Loaded);
        };
        hotkeyIndicators.Clear();
        var shortcutBoxes=new Dictionary<string,TextBox>();
        var shortcutToggles=new Dictionary<string,CheckBox>();
        int[] delayChoices={3,5,10};
        var delayPicker=new ComboBox { Width=80,Height=30,Margin=new Thickness(2,0,2,0),Padding=new Thickness(8,0,24,0),VerticalAlignment=VerticalAlignment.Center,
            ItemTemplate=(DataTemplate)Application.Current.FindResource("CompactDelayText"),
            ItemsSource=delayChoices.Select(s=>$"{s} 秒").ToArray(),SelectedIndex=Array.IndexOf(delayChoices,settings.DelayedCaptureSeconds),
            ToolTip="截图倒计时" };
        System.Windows.Automation.AutomationProperties.SetName(delayPicker,"截图延迟时间");
        TextBox Shortcut(int id,string label,string value)
        {
            string name=id==1?"区域截图":id==2?"选中文字翻译":id==3?"截图 OCR":DelayedShortcut;
            var row=new DockPanel { Height=32 };
            var enabled=new CheckBox { IsChecked=settings.ShortcutEnabled?.GetValueOrDefault(name,true) ?? true, Margin=new Thickness(2), Padding=new Thickness(0), VerticalAlignment=VerticalAlignment.Center, ToolTip="启用此快捷功能；关闭后保留键位" };
            DockPanel.SetDock(enabled,Dock.Left); row.Children.Add(enabled); shortcutToggles[name]=enabled;
            var caption=new TextBlock { Text=label, Width=name=="延时截图"?106:190, Margin=new Thickness(3), VerticalAlignment=VerticalAlignment.Center, FontSize=12 }; DockPanel.SetDock(caption,Dock.Left); row.Children.Add(caption);
            if(name=="延时截图") { DockPanel.SetDock(delayPicker,Dock.Left); row.Children.Add(delayPicker); }
            var indicator=new Button { Style=(Style)Application.Current.FindResource("WarningButton"), Cursor=Cursors.Help, VerticalAlignment=VerticalAlignment.Center };
            ToolTipService.SetInitialShowDelay(indicator,100);
            ToolTipService.SetShowDuration(indicator,30000);
            System.Windows.Automation.AutomationProperties.SetName(indicator,"快捷键异常，悬停查看原因");
            DockPanel.SetDock(indicator,Dock.Right); row.Children.Add(indicator);
            var box=new TextBox { Text=value, Padding=new Thickness(4,1,4,1), Margin=new Thickness(2), FontSize=12, ToolTip="直接输入组合键，或聚焦后按下快捷键；Delete 清空禁用" };
            ToolTipService.SetShowsToolTipOnKeyboardFocus(enabled,false);
            ToolTipService.SetShowsToolTipOnKeyboardFocus(indicator,false);
            ToolTipService.SetShowsToolTipOnKeyboardFocus(box,false);
            box.PreviewKeyDown+=(_,e)=> { var key=e.Key==Key.System?e.SystemKey:e.Key; if(key==Key.Tab)return; if(key==Key.LeftCtrl || key==Key.RightCtrl || key==Key.LeftAlt || key==Key.RightAlt || key==Key.LeftShift || key==Key.RightShift || key==Key.LWin || key==Key.RWin)return; e.Handled=true; if(key==Key.Delete || key==Key.Back) { box.Clear(); return; } var mods=Keyboard.Modifiers; box.Text=(mods.HasFlag(ModifierKeys.Control)?"Ctrl+":"")+(mods.HasFlag(ModifierKeys.Alt)?"Alt+":"")+(mods.HasFlag(ModifierKeys.Shift)?"Shift+":"")+(mods.HasFlag(ModifierKeys.Windows)?"Win+":"")+key; };
            box.IsEnabled=enabled.IsChecked==true;
            enabled.Checked+=(_,_)=>box.IsEnabled=true; enabled.Unchecked+=(_,_)=> { box.IsEnabled=false; indicator.Visibility=Visibility.Hidden; };
            row.Children.Add(box); panel.Children.Add(row);
            hotkeyIndicators[id]=indicator;
            return box;
        }
        var captureKey=Shortcut(1,"截图快捷键",settings.CaptureHotkey);
        var translateKey=Shortcut(2,"选中文字翻译",settings.TranslateHotkey);
        var ocrHotkey=Shortcut(3,"截图 OCR 快捷键",settings.OcrHotkey);
        shortcutBoxes[DelayedShortcut]=Shortcut(4,DelayedShortcut,settings.ExtraHotkeys?.GetValueOrDefault(DelayedShortcut) ?? "");
        UpdateHotkeyIndicators();
        var shortcutsBar=new StackPanel { Orientation=Orientation.Horizontal };
        AddButton(shortcutsBar,"恢复默认",()=> { var defaults=new Settings();delayPicker.SelectedIndex=Array.IndexOf(delayChoices,defaults.DelayedCaptureSeconds);captureKey.Text=defaults.CaptureHotkey;translateKey.Text=defaults.TranslateHotkey;ocrHotkey.Text=defaults.OcrHotkey;foreach(var pair in shortcutBoxes)pair.Value.Text=defaults.ExtraHotkeys.GetValueOrDefault(pair.Key) ?? "";foreach(var pair in shortcutToggles)pair.Value.IsChecked=defaults.ShortcutEnabled.GetValueOrDefault(pair.Key,true); });
        AddButton(shortcutsBar,"全部禁用",()=> { foreach(var toggle in shortcutToggles.Values)toggle.IsChecked=false; });
        panel.Children.Add(new TextBlock { Text="勾选启用快捷功能 · 留空禁用 · 取消勾选保留键位 · 保存后生效 · ⚠ 悬停查看异常", FontSize=11, Margin=new Thickness(2), TextWrapping=TextWrapping.Wrap });
        var shortcutActions=new DockPanel { LastChildFill=false,HorizontalAlignment=HorizontalAlignment.Stretch };
        DockPanel.SetDock(shortcutsBar,Dock.Right);
        shortcutActions.Children.Add(shortcutsBar);
        panel.Children.Add(shortcutActions);
        panel=Section("网络代理");
        panel.Children.Add(new TextBlock { Text="请求代理（翻译与 OCR）" });
        var proxyMode=new ComboBox { Margin=new Thickness(3), ItemsSource=new[] { "跟随系统代理", "直接连接", "自定义代理" }, SelectedIndex=settings.ProxyMode=="Custom"?2:settings.ProxyMode=="Direct"?1:0 }; panel.Children.Add(proxyMode);
        var proxyUrl=Field("代理地址，例如 http://127.0.0.1:7890 或 socks5://127.0.0.1:1080",settings.ProxyUrl);
        proxyUrl.IsEnabled=proxyMode.SelectedIndex==2; proxyMode.SelectionChanged+=(_,_)=>proxyUrl.IsEnabled=proxyMode.SelectedIndex==2;
        panel=Section("开机启动");
        var startupToggle=new CheckBox { Content="登录 Windows 时自动启动（驻留托盘）", IsChecked=Startup.IsEnabled(), Margin=new Thickness(5) }; panel.Children.Add(startupToggle);
        panel.Children.Add(new TextBlock { Text="便携版移动目录后，请重新保存开机启动设置。浏览器中的 Google 查询使用浏览器自身代理。", TextWrapping=TextWrapping.Wrap });
        var historyToggle=new CheckBox { Content="保存本次运行最近 30 张截图", IsChecked=settings.HistoryEnabled,Margin=new Thickness(5) }; panel.Children.Add(historyToggle);
        panel=Section("检查更新");
        panel.Children.Add(new TextBlock { Text="当前版本："+(typeof(App).Assembly.GetName().Version?.ToString() ?? "开发版") });
        panel.Children.Add(new TextBlock { Text="当前为开发预览版，尚未配置更新发布源，暂时无法在线检查更新。", TextWrapping=TextWrapping.Wrap });
        panel=Section("关于应用");
        panel.Children.Clear();
        var aboutCard=new Border
        {
            Background=new System.Windows.Media.SolidColorBrush(System.Windows.Media.Color.FromRgb(37,40,44)),
            CornerRadius=new CornerRadius(16),
            MinHeight=250,
            Margin=new Thickness(0,4,0,10),
            Padding=new Thickness(24)
        };
        var aboutContent=new StackPanel { HorizontalAlignment=HorizontalAlignment.Center, VerticalAlignment=VerticalAlignment.Center };
        var logoBitmap=new BitmapImage();
        logoBitmap.BeginInit(); logoBitmap.UriSource=new Uri("pack://application:,,,/VOFELO;component/Assets/AppIcon.ico",UriKind.Absolute); logoBitmap.CacheOption=BitmapCacheOption.OnLoad; logoBitmap.EndInit(); logoBitmap.Freeze();
        var brandMark=new Image { Source=logoBitmap, Width=88, Height=88, Stretch=System.Windows.Media.Stretch.Uniform, Margin=new Thickness(0,0,0,14) };
        aboutContent.Children.Add(brandMark);
        aboutContent.Children.Add(new TextBlock { Text="VOFELO", FontSize=25, FontWeight=FontWeights.Bold, Foreground=System.Windows.Media.Brushes.White, HorizontalAlignment=HorizontalAlignment.Center, Margin=new Thickness(0,0,0,8) });
        aboutContent.Children.Add(new TextBlock { Text="Capture. Recognize. Translate.", FontSize=15, Foreground=new System.Windows.Media.SolidColorBrush(System.Windows.Media.Color.FromRgb(188,195,205)), HorizontalAlignment=HorizontalAlignment.Center, Margin=new Thickness(0,0,0,10) });
        aboutContent.Children.Add(new TextBlock { Text="6 letters · vo-FEH-lo", FontSize=13, Foreground=new System.Windows.Media.SolidColorBrush(System.Windows.Media.Color.FromRgb(188,195,205)), HorizontalAlignment=HorizontalAlignment.Center });
        aboutCard.Child=aboutContent;
        panel.Children.Add(aboutCard);
        var licenseBar=new StackPanel { HorizontalAlignment=HorizontalAlignment.Center };
        AddButton(licenseBar,"第三方许可声明",()=>Process.Start(new ProcessStartInfo(System.IO.Path.Combine(AppContext.BaseDirectory,"THIRD-PARTY-NOTICES.txt")) { UseShellExecute=true }));
        panel.Children.Add(licenseBar);
        var sections=navigation.Items.Cast<TabItem>().ToList(); navigation.Items.Clear();
        foreach(var name in new[] { "快捷键", "外接服务", "常规设置", "关于应用" })navigation.Items.Add(sections.Single(item=>(string)item.Tag==name));
        navigation.SelectedIndex=0;
        var settingsStatus=new TextBlock();
        var layout=new DockPanel(); var saveBar=new StackPanel { Orientation=Orientation.Horizontal, HorizontalAlignment=HorizontalAlignment.Right }; DockPanel.SetDock(saveBar,Dock.Bottom); layout.Children.Add(saveBar); saveBar.Children.Add(settingsStatus); layout.Children.Add(navigation);
        shortcutsBar.SetBinding(VisibilityProperty,new System.Windows.Data.Binding(nameof(TabItem.IsSelected)) {
            Source=sections.Single(item=>(string)item.Tag=="快捷键"),
            Converter=new BooleanToVisibilityConverter()
        });
        AddButton(saveBar,"保存全部配置",()=>
        {
            var updated=new Settings { CaptureHotkey=captureKey.Text.Trim(),TranslateHotkey=translateKey.Text.Trim(),OcrHotkey=ocrHotkey.Text.Trim(),HistoryEnabled=historyToggle.IsChecked==true,ProxyMode=proxyMode.SelectedIndex==2?"Custom":proxyMode.SelectedIndex==1?"Direct":"System",ProxyUrl=proxyUrl.Text.Trim() };
            updated.ShortcutEnabled=shortcutToggles.ToDictionary(pair=>pair.Key,pair=>pair.Value.IsChecked==true);
            updated.DelayedCaptureSeconds=delayChoices[delayPicker.SelectedIndex];
            updated.ExtraHotkeys=shortcutBoxes.ToDictionary(pair=>pair.Key,pair=>pair.Value.Text.Trim());
            Services.ValidateProxy(updated);
            bool previousStartup=Startup.IsEnabled();
            Startup.SetEnabled(startupToggle.IsChecked==true);
            try { Storage.Save(updated); } catch { Startup.SetEnabled(previousStartup); throw; }
            settings=updated; if(!settings.HistoryEnabled) { history.Clear(); historyList.ItemsSource=null; } RegisterKeys(); status.Text=hotkeyErrors.Count==0?"设置已保存":"设置已保存，部分快捷键异常"; settingsStatus.Text=status.Text; settingsStatus.Foreground=hotkeyErrors.Count==0?System.Windows.Media.Brushes.LightGreen:System.Windows.Media.Brushes.Salmon;
        });
        navigation.SelectionChanged+=(_,_)=>saveBar.Visibility=servicesTab.IsSelected?Visibility.Collapsed:Visibility.Visible;
        settingsWindow.Content=layout; settingsWindow.Show();
    }
}
