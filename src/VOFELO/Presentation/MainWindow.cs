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
    private Settings settings;
    private readonly PluginCatalog plugins=PluginCatalog.Load();
    private readonly SpeechPlayback speech=new();
    private Hotkeys? hotkeys;
    private readonly List<TextBox> shortcutEditors=new();
    private readonly Dictionary<int,string> hotkeyErrors=new();
    private readonly Dictionary<int,Button> hotkeyIndicators=new();
    private readonly TextBlock status=new() { Margin=new Thickness(8), Text=UiText.Get("就绪") };
    private readonly ListBox historyList=new();
    private readonly List<BitmapSource> history=new();
    private readonly TabControl tabs=new();
    private Window? settingsWindow;
    private TranslationWindow? translationWindow;
    private OcrWindow? ocrWindow;
    private bool readingTranslationSelection;
    private bool capturing;
    private CancellationTokenSource? countdown;
    public MainWindow() : this(Storage.Load()) { }
    internal MainWindow(Settings initialSettings)
    {
        settings = initialSettings;
        Style=(Style)Application.Current.FindResource(typeof(Window));
        Title=UiText.Get("VOFELO · 翻译与 OCR"); Width=940; Height=720; MinWidth=700; MinHeight=500;
        WindowLayout.Track(this, expand:true);
        var root=new DockPanel(); var actions=new WrapPanel(); DockPanel.SetDock(actions,Dock.Top); root.Children.Add(actions);
        AddButton(actions,"区域截图",()=>Capture()); AddButton(actions,"延时截图",DelayedCapture); AddButton(actions,"截图 OCR",()=>Capture(true));
        AddButton(actions,"全屏截图",()=>Capture(false,0,true)); AddButton(actions,"退出",()=>Application.Current.Shutdown());
        DockPanel.SetDock(status,Dock.Bottom); root.Children.Add(status); root.Children.Add(tabs); Content=root;
        BuildHistory();
        var context=new ContextMenu(); var configure=new MenuItem { Header=UiText.Get("配置外接服务与快捷键") }; configure.Click+=(_,_)=>OpenSettings(); context.Items.Add(configure); ContextMenu=context;
        SourceInitialized+=(_,_)=> { hotkeys=new Hotkeys(new WindowInteropHelper(this).Handle); RegisterKeys(); };
        Closing+=(_,e)=> { e.Cancel=true; Hide(); };
        Application.Current.Exit+=(_,_)=> { countdown?.Cancel(); speech.Stop(); hotkeys?.Dispose(); history.Clear(); };
    }
    public void Reveal() { Show(); WindowState=WindowState.Normal; Activate(); }
    private static Button AddButton(Panel panel,string label,Action action,bool compact=false) { var button=Icons.Button(label,compact); button.Click+=(_,_)=> { try { action(); } catch(Exception ex) { MessageBox.Show(ex.Message,UiText.Get("操作失败")); } }; panel.Children.Add(button); return button; }
    private void RegisterKeys()
    {
        hotkeys?.Clear(); hotkeyErrors.Clear(); if(hotkeys==null)return;
        void Register(int id,string value,Action action)
        {
            string name=id==1?"区域截图":id==2?"选中文字翻译":id==3?"截图 OCR":DelayedShortcut;
            if(settings.ShortcutEnabled?.GetValueOrDefault(name,true)==false)return;
            try { hotkeys.Register(id,value,()=>DispatchShortcut(value,action)); }
            catch(Exception ex) { hotkeyErrors[id]=ex.Message; status.Text=ex.Message; }
        }
        Register(1,settings.CaptureHotkey,()=>Capture()); Register(2,settings.TranslateHotkey,()=>_=TranslateSelection()); Register(3,settings.OcrHotkey,()=>Capture(true));
        Register(4,settings.ExtraHotkeys?.GetValueOrDefault(DelayedShortcut) ?? "",DelayedCapture);
        UpdateHotkeyIndicators();
    }
    internal void DispatchShortcut(string shortcut,Action action)
    {
        // Windows delivers registered combinations via WM_HOTKEY instead of PreviewKeyDown.
        if(settingsWindow is { IsActive:true } && Keyboard.FocusedElement is TextBox editor && shortcutEditors.Contains(editor))
        {
            editor.Text=shortcut;
            return;
        }
        action();
    }
    private void UpdateHotkeyIndicators()
    {
        foreach(var pair in hotkeyIndicators)
        {
            bool failed=hotkeyErrors.TryGetValue(pair.Key,out var error);
            pair.Value.ToolTip=failed?new ToolTip { Content=new TextBlock { Text=error, Foreground=Palette.Text, TextWrapping=TextWrapping.Wrap, MaxWidth=350, Margin=new Thickness(0) } }:null;
            System.Windows.Automation.AutomationProperties.SetHelpText(pair.Value,error ?? "");
            pair.Value.Visibility=failed?Visibility.Visible:Visibility.Hidden;
        }
    }
    private async Task TranslateSelection()
    {
        if (readingTranslationSelection || translationWindow is { IsActive: true, IsTranslating: true }) return;
        readingTranslationSelection = true;
        var anchor = new System.Drawing.Rectangle(Forms.Cursor.Position, new System.Drawing.Size(1, 1));
        string text = "";
        try
        {
            (text, anchor) = await TranslationSelection.ReadAsync(new WindowInteropHelper(this).Handle, anchor, settings.TranslateHotkey);
        }
        catch(Exception ex) { status.Text=UiText.Get("读取选中文字失败：")+ex.Message; }
        finally { readingTranslationSelection = false; }
        if(translationWindow is null || !translationWindow.IsLoaded)translationWindow=new TranslationWindow(plugins,()=>settings,speech);
        translationWindow.ShowForText(text, anchor);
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
            var capturePointer=CaptureWindow.PhysicalCursorPosition;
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
                screen=Forms.Screen.FromPoint(CaptureWindow.PhysicalCursorPosition);
            }
            var virtualBounds=delay>0 ? screen.Bounds : Forms.SystemInformation.VirtualScreen; var image=CaptureWindow.Grab(virtualBounds);
            void Open(BitmapSource bitmap)
            {
                Remember(bitmap);
                if(ocr)Recognize(bitmap);
                else new EditorWindow(bitmap,Remember,Recognize,history.ToArray()).Show();
            }
            if(full)Open(image);
            else
            {
                var selection=new CaptureWindow(virtualBounds,screen,image,history.ToArray(),selectDesktop:delay>0,selectForOcr:ocr);
                BitmapSource? ocrImage=null;
                selection.Captured+=Open;
                selection.Copied+=Remember;
                selection.Recognized+=bitmap=>
                {
                    Remember(bitmap);
                    ocrImage=bitmap;
                };
                if(ocr)
                {
                    // A modal selector reactivates another VOFELO window when it closes.
                    var closed=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
                    selection.Closed+=(_,_)=>closed.TrySetResult();
                    var previous = ocrWindow;
                    if (previous != null) previous.SelectingImage = true;
                    try
                    {
                        selection.Show();
                        await closed.Task;
                    }
                    finally
                    {
                        if (previous != null)
                        {
                            previous.SelectingImage = false;
                            if (ocrImage == null) previous.DismissIfInactive();
                        }
                    }
                }
                else selection.ShowDialog();
                if(ocrImage is not null)Recognize(ocrImage);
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
        catch(Exception ex) { MessageBox.Show(ex.Message,UiText.Get("截图失败")); }
        finally { if(acquired)capturing=false; }
    }
    internal void Recognize(BitmapSource image)
    {
        var screen = Forms.Screen.FromPoint(CaptureWindow.PhysicalCursorPosition);
        if (ocrWindow == null)
        {
            ocrWindow = new OcrWindow(() => settings, plugins, ShowTranslation);
            ocrWindow.Closed += (_, _) => ocrWindow = null;
        }
        _ = ocrWindow.ShowImageAsync(image, screen);
    }
    private void ShowTranslation(string text)
    {
        var anchor=new System.Drawing.Rectangle(Forms.Cursor.Position,new System.Drawing.Size(1,1));
        if(translationWindow is null || !translationWindow.IsLoaded)translationWindow=new TranslationWindow(plugins,()=>settings,speech);
        translationWindow.ShowForText(text, anchor, ocrWindow);
    }
    private void Remember(BitmapSource bitmap)
    {
        if(!settings.HistoryEnabled)return;
        if(history.Count>0 && ReferenceEquals(history[^1],bitmap))return;
        history.Add(bitmap); while(history.Count>30)history.RemoveAt(0);
        historyList.ItemsSource=null; historyList.ItemsSource=history.Select((x,i)=>UiText.Format("截图 {0} · {1} × {2}", i+1, x.PixelWidth, x.PixelHeight)).ToList();
    }
    private void BuildHistory()
    {
        var panel=new DockPanel(); var bar=new WrapPanel(); DockPanel.SetDock(bar,Dock.Top); panel.Children.Add(bar);
        AddButton(bar,"打开",()=> { int i=historyList.SelectedIndex; if(i>=0)new EditorWindow(history[i],Remember,Recognize,history.ToArray()).Show(); });
        AddButton(bar,"清空",()=> { history.Clear(); historyList.ItemsSource=null; }); panel.Children.Add(historyList); tabs.Items.Add(new TabItem { Header=UiText.Get("截图历史（本次运行）"),Content=panel });
    }
    public void OpenSettings()
    {
        if(settingsWindow!=null) { settingsWindow.Show(); settingsWindow.WindowState=WindowState.Normal; settingsWindow.Activate(); return; }
        CreateSettingsWindow().Show();
    }
    internal Window CreateSettingsWindow(int selectedTab = 0)
    {
        var appIcon=new System.Windows.Media.Imaging.BitmapImage(new Uri("pack://application:,,,/VOFELO;component/Assets/AppIcon.ico",UriKind.Absolute));
        settingsWindow=new Window { FlowDirection=UiText.Language=="ar"?FlowDirection.RightToLeft:FlowDirection.LeftToRight, Title=UiText.Get("VOFELO 设置中心"), Icon=appIcon, Width=864, Height=580, MinWidth=820, MinHeight=480, WindowStartupLocation=WindowStartupLocation.CenterScreen };
        WindowLayout.Track(settingsWindow, expand:true);
        settingsWindow.Closed+=(_,_)=> { shortcutEditors.Clear(); settingsWindow=null; };
        var navigation=new TabControl { BorderThickness=new Thickness(0), Margin=new Thickness(6,8,6,0) };
        settingsWindow.SizeChanged+=(_,e)=>navigation.Padding=new Thickness(e.NewSize.Height<600 ? 8 : e.NewSize.Width>=1000 ? 22 : 14);
        var groups=new Dictionary<string,StackPanel>();
        StackPanel Section(string name)
        {
            string group=name switch { "外观" or "开机启动" or "网络代理"=>"常规设置", "翻译对接设置" or "OCR 设置"=>"外接服务", "检查更新" or "关于应用"=>"关于应用", _=>"快捷键" };
            if(!groups.TryGetValue(group,out var page))
            {
                page=new StackPanel { Margin=new Thickness(8) }; groups.Add(group,page);
                page.Children.Add(new TextBlock { Text=UiText.Get(group), FontSize=22, FontWeight=FontWeights.SemiBold, Margin=new Thickness(6,2,6,10) });
                var tab=new TabItem { Header=Icons.Label(group), Tag=group, Content=new ScrollViewer { Foreground=Palette.Text, FontWeight=FontWeights.Normal, Content=page, VerticalScrollBarVisibility=ScrollBarVisibility.Auto } };
                System.Windows.Automation.AutomationProperties.SetName(tab,UiText.Get(group));
                navigation.Items.Add(tab);
            }
            var content=new StackPanel();
            content.Children.Add(new TextBlock { Text=UiText.Get(name), FontSize=16, FontWeight=FontWeights.SemiBold, Margin=new Thickness(6,2,6,8) });
            page.Children.Add(new Border { Background=Palette.Card, CornerRadius=new CornerRadius(8), BorderBrush=Palette.Line, BorderThickness=new Thickness(1), Padding=new Thickness(12), Margin=new Thickness(0,0,0,10), Child=content });
            return content;
        }
        var servicesPage=new PluginServicesPage(plugins, () => settings);
        TextBlock.SetForeground(servicesPage,Palette.Text);
        TextBlock.SetFontWeight(servicesPage,FontWeights.Normal);
        var servicesTab=new TabItem {Header=Icons.Label("外接服务"),Tag="外接服务",Content=servicesPage};
        System.Windows.Automation.AutomationProperties.SetName(servicesTab,UiText.Get("外接服务"));
        navigation.Items.Add(servicesTab);
        var panel=Section("快捷键设置");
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
            ItemsSource=delayChoices.Select(s=>UiText.Format("{0} 秒", s)).ToArray(),SelectedIndex=Array.IndexOf(delayChoices,settings.DelayedCaptureSeconds),
            ToolTip=UiText.Get("截图倒计时") };
        System.Windows.Automation.AutomationProperties.SetName(delayPicker,UiText.Get("截图延迟时间"));
        TextBox Shortcut(int id,string label,string value)
        {
            string name=id==1?"区域截图":id==2?"选中文字翻译":id==3?"截图 OCR":DelayedShortcut;
            var row=new DockPanel { Height=46 };
            var enabled=new CheckBox { IsChecked=settings.ShortcutEnabled?.GetValueOrDefault(name,true) ?? true, Margin=new Thickness(2), Padding=new Thickness(0), VerticalAlignment=VerticalAlignment.Center, ToolTip=UiText.Get("启用此快捷功能；关闭后保留键位") };
            DockPanel.SetDock(enabled,Dock.Left); row.Children.Add(enabled); shortcutToggles[name]=enabled;
            var caption=new TextBlock { Text=UiText.Get(label), TextWrapping=TextWrapping.Wrap, Width=name=="延时截图"?130:214, Margin=new Thickness(9,3,3,3), VerticalAlignment=VerticalAlignment.Center, FontSize=14 }; DockPanel.SetDock(caption,Dock.Left); row.Children.Add(caption);
            if(name=="延时截图") { DockPanel.SetDock(delayPicker,Dock.Left); row.Children.Add(delayPicker); }
            var indicator=new Button { Style=(Style)Application.Current.FindResource("WarningButton"), Cursor=Cursors.Help, VerticalAlignment=VerticalAlignment.Center };
            ToolTipService.SetInitialShowDelay(indicator,100);
            ToolTipService.SetShowDuration(indicator,30000);
            System.Windows.Automation.AutomationProperties.SetName(indicator,UiText.Get("快捷键异常，悬停查看原因"));
            DockPanel.SetDock(indicator,Dock.Right); row.Children.Add(indicator);
            var box=new TextBox { Text=value, Padding=new Thickness(10,2,10,2), Margin=new Thickness(2,5,2,5), VerticalContentAlignment=VerticalAlignment.Center, FontSize=14, ToolTip=UiText.Get("直接输入组合键，或聚焦后按下快捷键；Delete 清空禁用") };
            ToolTipService.SetShowsToolTipOnKeyboardFocus(enabled,false);
            ToolTipService.SetShowsToolTipOnKeyboardFocus(indicator,false);
            ToolTipService.SetShowsToolTipOnKeyboardFocus(box,false);
            shortcutEditors.Add(box);
            box.PreviewKeyDown+=(_,e)=> { var key=e.Key==Key.System?e.SystemKey:e.Key; if(key==Key.Tab)return; if(key==Key.LeftCtrl || key==Key.RightCtrl || key==Key.LeftAlt || key==Key.RightAlt || key==Key.LeftShift || key==Key.RightShift || key==Key.LWin || key==Key.RWin)return; e.Handled=true; if(key==Key.Delete || key==Key.Back) { box.Clear(); return; } var mods=Keyboard.Modifiers; box.Text=(mods.HasFlag(ModifierKeys.Control)?"Ctrl+":"")+(mods.HasFlag(ModifierKeys.Alt)?"Alt+":"")+(mods.HasFlag(ModifierKeys.Shift)?"Shift+":"")+(mods.HasFlag(ModifierKeys.Windows)?"Win+":"")+key; };
            box.IsEnabled=enabled.IsChecked==true;
            enabled.Checked+=(_,_)=>box.IsEnabled=true; enabled.Unchecked+=(_,_)=> { box.IsEnabled=false; indicator.Visibility=Visibility.Hidden; };
            row.Children.Add(box); panel.Children.Add(row);
            hotkeyIndicators[id]=indicator;
            return box;
        }
        var captureKey=Shortcut(1,UiText.Get("截图快捷键"),settings.CaptureHotkey);
        var translateKey=Shortcut(2,UiText.Get("选中文字翻译"),settings.TranslateHotkey);
        var ocrHotkey=Shortcut(3,UiText.Get("截图 OCR 快捷键"),settings.OcrHotkey);
        shortcutBoxes[DelayedShortcut]=Shortcut(4,DelayedShortcut,settings.ExtraHotkeys?.GetValueOrDefault(DelayedShortcut) ?? "");
        UpdateHotkeyIndicators();
        var shortcutsBar=new StackPanel { Orientation=Orientation.Horizontal };
        AddButton(shortcutsBar,"恢复默认",()=>
        {
            var defaults=new Settings();
            delayPicker.SelectedIndex=Array.IndexOf(delayChoices,defaults.DelayedCaptureSeconds);
            captureKey.Text=defaults.CaptureHotkey;
            translateKey.Text=defaults.TranslateHotkey;
            ocrHotkey.Text=defaults.OcrHotkey;
            foreach(var pair in shortcutBoxes)pair.Value.Text=defaults.ExtraHotkeys.GetValueOrDefault(pair.Key) ?? "";
        }).ToolTip=UiText.Get("仅恢复默认键位和截图延迟时间，保留当前勾选状态");
        AddButton(shortcutsBar,"全部禁用",()=> { foreach(var toggle in shortcutToggles.Values)toggle.IsChecked=false; });
        panel.Children.Add(new TextBlock { Text=UiText.Get("勾选启用快捷功能 · 留空禁用 · 取消勾选保留键位 · 保存后生效 · ⚠ 悬停查看异常"), FontSize=12, Foreground=Palette.Muted, Margin=new Thickness(2,10,2,8), TextWrapping=TextWrapping.Wrap });
        var shortcutActions=new DockPanel { LastChildFill=false,HorizontalAlignment=HorizontalAlignment.Stretch };
        DockPanel.SetDock(shortcutsBar,Dock.Right);
        shortcutActions.Children.Add(shortcutsBar);
        panel.Children.Add(shortcutActions);
        panel=Section("外观");
        var themeRow = new DockPanel { Margin = new Thickness(6, 0, 6, 4) };
        var themePicker = new ComboBox
        {
            Width = 164, MinHeight = 38, VerticalAlignment = VerticalAlignment.Center,
            SelectedValuePath = "Tag", Padding = new Thickness(12, 5, 30, 5)
        };
        themePicker.Items.Add(new ComboBoxItem { Content = UiText.Get("跟随系统"), Tag = "System" });
        themePicker.Items.Add(new ComboBoxItem { Content = UiText.Get("浅色"), Tag = "Light" });
        themePicker.Items.Add(new ComboBoxItem { Content = UiText.Get("深色"), Tag = "Dark" });
        themePicker.SelectedValue = settings.ThemeMode;
        System.Windows.Automation.AutomationProperties.SetName(themePicker, UiText.Get("主题模式"));
        themePicker.SelectionChanged += (_, _) =>
        {
            if (themePicker.SelectedValue is not string mode || mode == settings.ThemeMode) return;
            var previous = settings.ThemeMode;
            settings.ThemeMode = mode;
            try { Storage.Save(settings); }
            catch (Exception ex)
            {
                settings.ThemeMode = previous;
                themePicker.SelectedValue = previous;
                MessageBox.Show(settingsWindow, ex.Message, UiText.Get("主题保存失败"));
                return;
            }
            WindowTheme.SetMode(mode);
        };
        DockPanel.SetDock(themePicker, Dock.Right);
        themeRow.Children.Add(themePicker);
        var themeLabel = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
        themeLabel.Children.Add(new TextBlock { Text = UiText.Get("主题模式"), Margin = new Thickness(0) });
        themeLabel.Children.Add(new TextBlock { Text = UiText.Get("切换后立即生效并自动保存"), Foreground = Palette.Muted,
            FontSize = 12, Margin = new Thickness(0, 3, 0, 0), TextWrapping = TextWrapping.Wrap });
        themeRow.Children.Add(themeLabel);
        panel.Children.Add(themeRow);

        var languageRow = new DockPanel { Margin = new Thickness(6, 6, 6, 4) };
        var languagePicker = new ComboBox
        {
            Width = 164, MinHeight = 38, VerticalAlignment = VerticalAlignment.Center,
            SelectedValuePath = "Tag", Padding = new Thickness(12, 5, 30, 5)
        };
        foreach (var (code, name) in new[] {
            ("zh-CN", "简体中文"), ("zh-TW", "繁體中文"), ("en", "English"),
            ("ja", "日本語"), ("ko", "한국어"), ("fr", "Français"),
            ("es", "Español"), ("ar", "العربية"), ("ru", "Русский") })
            languagePicker.Items.Add(new ComboBoxItem { Content = name, Tag = code });
        languagePicker.SelectedValue = settings.UiLanguage;
        System.Windows.Automation.AutomationProperties.SetName(languagePicker, UiText.Get("软件语言"));
        DockPanel.SetDock(languagePicker, Dock.Right);
        languageRow.Children.Add(languagePicker);
        languageRow.Children.Add(new TextBlock { Text = UiText.Get("软件语言"), VerticalAlignment = VerticalAlignment.Center });
        panel.Children.Add(languageRow);
        panel=Section("网络代理");
        var proxyEditor = new ProxySettingsEditor(settings);
        panel.Children.Add(proxyEditor);
        panel=Section("开机启动");
        CheckBox GeneralOption(string label, bool value)
        {
            var option = new CheckBox {
                Content = new TextBlock { Text = label, Margin = new Thickness(0), VerticalAlignment = VerticalAlignment.Center },
                IsChecked = value, VerticalContentAlignment = VerticalAlignment.Center,
                Margin = new Thickness(6, 3, 6, 3), Padding = new Thickness(5, 0, 0, 0)
            };
            System.Windows.Automation.AutomationProperties.SetName(option, label);
            panel.Children.Add(option);
            return option;
        }
        var startupToggle = GeneralOption(UiText.Get("登录 Windows 时自动启动（驻留托盘）"), Startup.IsEnabled());
        panel.Children.Add(new TextBlock { Text=UiText.Get("已启用开机启动时，移动目录后从新位置运行一次 VOFELO 即可更新启动路径。"), TextWrapping=TextWrapping.Wrap });
        var historyToggle = GeneralOption(UiText.Get("保存本次运行最近 30 张截图"), settings.HistoryEnabled);
        panel=Section("检查更新");
        panel.Children.Add(new TextBlock { Text=UiText.Get("当前版本：")+(typeof(App).Assembly.GetName().Version?.ToString() ?? UiText.Get("开发版")) });
        panel.Children.Add(new TextBlock { Text=UiText.Get("当前为开发预览版，尚未配置更新发布源，暂时无法在线检查更新。"), TextWrapping=TextWrapping.Wrap });
        panel=Section("关于应用");
        panel.Children.Clear();
        var aboutCard=new Border
        {
            Background=Palette.Card,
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
        aboutContent.Children.Add(new TextBlock { Text="VOFELO", FontSize=25, FontWeight=FontWeights.Bold, Foreground=Palette.Text, HorizontalAlignment=HorizontalAlignment.Center, Margin=new Thickness(0,0,0,8) });
        aboutContent.Children.Add(new TextBlock { Text="Capture. Recognize. Translate.", FontSize=15, Foreground=Palette.Muted, HorizontalAlignment=HorizontalAlignment.Center, Margin=new Thickness(0,0,0,10) });
        aboutContent.Children.Add(new TextBlock { Text="6 letters · vo-FEH-lo", FontSize=13, Foreground=Palette.Muted, HorizontalAlignment=HorizontalAlignment.Center });
        aboutCard.Child=aboutContent;
        panel.Children.Add(aboutCard);
        var licenseBar=new StackPanel { HorizontalAlignment=HorizontalAlignment.Center };
        AddButton(licenseBar,"第三方许可声明",()=>Process.Start(new ProcessStartInfo(System.IO.Path.Combine(AppContext.BaseDirectory,"THIRD-PARTY-NOTICES.txt")) { UseShellExecute=true }));
        panel.Children.Add(licenseBar);
        var sections=navigation.Items.Cast<TabItem>().ToList(); navigation.Items.Clear();
        foreach(var name in new[] { "快捷键", "外接服务", "常规设置", "关于应用" })navigation.Items.Add(sections.Single(item=>(string)item.Tag==name));
        navigation.SelectedIndex=selectedTab;
        var settingsStatus=new TextBlock();
        var layout=new DockPanel(); var saveBar=new StackPanel { Margin=new Thickness(12,4,20,12), Orientation=Orientation.Horizontal, HorizontalAlignment=HorizontalAlignment.Right }; DockPanel.SetDock(saveBar,Dock.Bottom); layout.Children.Add(saveBar); saveBar.Children.Add(settingsStatus); layout.Children.Add(navigation);
        shortcutsBar.SetBinding(VisibilityProperty,new System.Windows.Data.Binding(nameof(TabItem.IsSelected)) {
            Source=sections.Single(item=>(string)item.Tag=="快捷键"),
            Converter=new BooleanToVisibilityConverter()
        });
        var saveButton=AddButton(saveBar,"保存全部配置",()=>
        {
            var updated=new Settings { CaptureHotkey=captureKey.Text.Trim(),TranslateHotkey=translateKey.Text.Trim(),OcrHotkey=ocrHotkey.Text.Trim(),HistoryEnabled=historyToggle.IsChecked==true };
            updated.ThemeMode = settings.ThemeMode;
            updated.UiLanguage = (string)languagePicker.SelectedValue;
            updated.TranslationTarget = settings.TranslationTarget;
            updated.OcrServiceKey = settings.OcrServiceKey;
            updated.OcrModels = settings.OcrModels;
            proxyEditor.Apply(updated, settings);
            updated.LegacyAnki = settings.LegacyAnki;
            updated.ShortcutEnabled=shortcutToggles.ToDictionary(pair=>pair.Key,pair=>pair.Value.IsChecked==true);
            updated.DelayedCaptureSeconds=delayChoices[delayPicker.SelectedIndex];
            updated.ExtraHotkeys=shortcutBoxes.ToDictionary(pair=>pair.Key,pair=>pair.Value.Text.Trim());
            Services.ValidateProxy(updated);
            bool previousStartup=Startup.IsEnabled();
            Startup.SetEnabled(startupToggle.IsChecked==true);
            try { Storage.Save(updated); } catch { Startup.SetEnabled(previousStartup); throw; }
            bool languageChanged = settings.UiLanguage != updated.UiLanguage;
            UiText.Language = updated.UiLanguage;
            settings=updated; if(!settings.HistoryEnabled) { history.Clear(); historyList.ItemsSource=null; } RegisterKeys(); status.Text=hotkeyErrors.Count==0?UiText.Get("设置已保存"):UiText.Get("设置已保存，部分快捷键异常"); settingsStatus.Text=status.Text; settingsStatus.Foreground=hotkeyErrors.Count==0?Palette.Success:Palette.Danger;
            if (languageChanged)
            {
                (Application.Current as App)?.RefreshTrayLanguage();
                int selected = navigation.SelectedIndex;
                settingsWindow.Close();
                CreateSettingsWindow(selected).Show();
            }
        });
        navigation.SelectionChanged+=(_,_)=>saveBar.Visibility=servicesTab.IsSelected?Visibility.Collapsed:Visibility.Visible;
        saveButton.Style=(Style)Application.Current.FindResource("PrimaryButton");
        settingsWindow.Content=layout;
        return settingsWindow;
    }
}
