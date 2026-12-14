using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Input;
using System.Windows.Shell;

namespace VOFELO;

internal sealed class OcrWindow : Window
{
    private readonly Image preview = new() { Stretch = Stretch.Uniform, FlowDirection = FlowDirection.LeftToRight };
    private readonly Func<Settings> settings;
    private readonly PluginCatalog catalog;
    private readonly ComboBox serviceSelector=new();
    private readonly ComboBox language=new();
    private readonly TextBlock heading = new() { FontWeight=FontWeights.SemiBold, TextWrapping=TextWrapping.Wrap,
        Margin=new Thickness(2,2,2,6) };
    private readonly TextBox output = new() { AcceptsReturn=true, TextWrapping=TextWrapping.Wrap, IsReadOnly=true,
        VerticalScrollBarVisibility=ScrollBarVisibility.Auto, Background=Brushes.Transparent,
        BorderThickness=new Thickness(0), Margin=new Thickness(0), Padding=new Thickness(10,8,10,4) };
    private bool updatingSelectors;
    private readonly TextBlock status=new() {TextWrapping=TextWrapping.Wrap};
    private readonly Button retry=ActionButton(UiText.Get("重新识别"),"arrow_clockwise");
    private readonly Button translate=ActionButton(UiText.Get("翻译"),"translate");
    private readonly Button copyText=ActionButton(UiText.Get("复制文本"),"copy");
    private CancellationTokenSource? pending;
    private bool confirmingRemote;
    internal bool SelectingImage { get; set; }
    internal bool SuspendAutoClose => SelectingImage || confirmingRemote;
    internal OcrWindow(Func<Settings> currentSettings,PluginCatalog catalog,Action<string> translateText)
    {
        settings=currentSettings;this.catalog=catalog;
        if(TryFindResource(typeof(Window)) is Style windowStyle) Style=windowStyle;
        if (UiText.Language == "ar") FlowDirection = FlowDirection.RightToLeft;
        Title="VOFELO";Width=800;Height=420;MinWidth=630;MinHeight=310;
        WindowLayout.Track(this);
        WindowStyle=WindowStyle.None;
        WindowChrome.SetWindowChrome(this,new WindowChrome {CaptionHeight=36,ResizeBorderThickness=new Thickness(6),GlassFrameThickness=new Thickness(0),UseAeroCaptionButtons=false});
        var root=new DockPanel {Margin=new Thickness(8)};Content=root;
        var toolbar=new Grid {Height=36,Margin=new Thickness(-8,-8,-8,8),Background=Palette.Canvas};
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(46)});
        toolbar.ColumnDefinitions.Add(new ColumnDefinition());
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(46)});
        var pin=CaptionButton(UiText.Get("置顶窗口"),"pin",()=>{});
        pin.Click+=(_,_)=>{Topmost=!Topmost;pin.Background=Topmost?Palette.Selected:Brushes.Transparent;pin.Foreground=Topmost?Palette.Accent:Palette.Muted;pin.ToolTip=Topmost?UiText.Get("已置顶，点击取消置顶"):UiText.Get("置顶窗口");};
        Grid.SetColumn(pin,0);toolbar.Children.Add(pin);
        var titleContent=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};
        titleContent.Children.Add(new Image {Source=new BitmapImage(new Uri("pack://application:,,,/VOFELO;component/Assets/AppIcon.ico")),Width=18,Height=18,Margin=new Thickness(0,0,7,0)});
        titleContent.Children.Add(new TextBlock {Text="VOFELO",FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center});
        var centeredTitle=new ContentControl {Content=titleContent,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center,IsHitTestVisible=false};
        Grid.SetColumn(centeredTitle,0);Grid.SetColumnSpan(centeredTitle,3);toolbar.Children.Add(centeredTitle);
        var close=CaptionButton(UiText.Get("关闭"),"dismiss",Close,true);Grid.SetColumn(close,2);toolbar.Children.Add(close);
        DockPanel.SetDock(toolbar,Dock.Top);root.Children.Add(toolbar);
        language.MinWidth=95;language.Height=32;language.Margin=new Thickness(2);language.Padding=new Thickness(6,0,22,0);language.ToolTip=UiText.Get("识别语言");
        serviceSelector.MinWidth=125;serviceSelector.Height=32;serviceSelector.Margin=new Thickness(2);serviceSelector.Padding=new Thickness(6,0,22,0);serviceSelector.ToolTip=UiText.Get("选择文字识别插件");
        serviceSelector.DisplayMemberPath=nameof(PluginInstance.Name);
        serviceSelector.SelectedValuePath=nameof(PluginInstance.Key);
        serviceSelector.SelectionChanged += async (_, _) =>
        {
            if (updatingSelectors) return;
            await Identify(serviceChanged: true);
        };
        language.SelectionChanged += async (_, _) =>
        {
            if (updatingSelectors || language.SelectedItem == null) return;
            await Identify(modelChanged: true);
        };
        retry.Click+=async (_,_)=>await Identify();
        translate.Click+=(_,_)=>translateText(CombinedResults());
        DockPanel.SetDock(status,Dock.Bottom);root.Children.Add(status);
        var grid=new Grid();grid.ColumnDefinitions.Add(new ColumnDefinition());grid.ColumnDefinitions.Add(new ColumnDefinition());root.Children.Add(grid);
        DockPanel Pane(int column)
        {
            var panel=new DockPanel();
            var frame=new Border {CornerRadius=new CornerRadius(8),BorderThickness=new Thickness(1),BorderBrush=Palette.Line,Background=Palette.Card,Margin=new Thickness(4),Padding=new Thickness(6),Child=panel};
            Grid.SetColumn(frame,column);grid.Children.Add(frame);return panel;
        }
        var left=Pane(0);var right=Pane(1);
        WrapPanel Tools(DockPanel parent)
        {
            var row=new WrapPanel {Orientation=Orientation.Horizontal};DockPanel.SetDock(row,Dock.Bottom);parent.Children.Add(row);return row;
        }
        var leftTools=Tools(left);
        leftTools.Children.Add(serviceSelector);
        leftTools.Children.Add(language);
        var copy=ActionButton(UiText.Get("复制图片"),"copy");leftTools.Children.Add(copy);copy.Click+=(_,_)=>Clipboard.SetImage((BitmapSource)preview.Source);
        left.Children.Add(preview);
        DockPanel.SetDock(heading, Dock.Top);
        right.Children.Add(heading);
        var editor = new DockPanel();
        right.Children.Add(new Border { Background=Palette.Field, BorderBrush=Palette.Line,
            BorderThickness=new Thickness(1), CornerRadius=new CornerRadius(6), Child=editor });
        var actions = new StackPanel { Orientation=Orientation.Horizontal, Margin=new Thickness(4),
            HorizontalAlignment=FlowDirection == FlowDirection.RightToLeft ? HorizontalAlignment.Left : HorizontalAlignment.Right };
        DockPanel.SetDock(actions, Dock.Bottom);
        actions.Children.Add(retry);
        actions.Children.Add(copyText);
        actions.Children.Add(translate);
        copyText.Click += (_, _) => Clipboard.SetText(CombinedResults());
        editor.Children.Add(actions);
        editor.Children.Add(output);
        UpdateActions();
        Deactivated += (_, _) =>
        {
            if (!SuspendAutoClose)
                Dispatcher.InvokeAsync(DismissIfInactive, System.Windows.Threading.DispatcherPriority.Background);
        };
        Closed+=(_,_)=>CancelRecognition();
    }

    internal void DismissIfInactive()
    {
        if (!IsVisible || SuspendAutoClose) return;
        TranslationPopupFocus.DismissIfOutside();
    }

    private void CancelRecognition()
    {
        var previous = pending;
        pending = null;
        previous?.Cancel();
    }

    internal Task ShowImageAsync(BitmapSource source, System.Windows.Forms.Screen screen)
    {
        CancelRecognition();
        preview.Source = source;
        WindowState = WindowState.Normal;
        WindowLayout.CenterOn(this, screen);
        if (!IsVisible) Show();
        if (ShowActivated) Activate();
        return Identify();
    }

    private static Button CaptionButton(string title,string icon,Action action,bool close=false)
    {
        var color=Palette.Muted;
        var frame=new FrameworkElementFactory(typeof(Border));frame.Name="Frame";
        frame.SetBinding(Border.BackgroundProperty,new System.Windows.Data.Binding("Background"){RelativeSource=System.Windows.Data.RelativeSource.TemplatedParent});
        var presenter=new FrameworkElementFactory(typeof(ContentPresenter));
        presenter.SetValue(HorizontalAlignmentProperty,HorizontalAlignment.Center);
        presenter.SetValue(VerticalAlignmentProperty,VerticalAlignment.Center);
        frame.AppendChild(presenter);
        var template=new ControlTemplate(typeof(Button)){VisualTree=frame};
        var hover=new Trigger {Property=IsMouseOverProperty,Value=true};
        hover.Setters.Add(new Setter(Border.BackgroundProperty,close?Palette.Selected:Palette.Hover,"Frame"));
        template.Triggers.Add(hover);
        var button=new Button {Content=Icons.Glyph(icon,16),ToolTip=title,Width=46,Height=36,Padding=new Thickness(0),
            Margin=new Thickness(0),Background=Brushes.Transparent,BorderThickness=new Thickness(0),Focusable=false,Foreground=color,Template=template};
        button.Click+=(_,_)=>action();
        WindowChrome.SetIsHitTestVisibleInChrome(button,true);
        return button;
    }

    private static Button ActionButton(string title,string icon)=>new()
    {
        Content=Icons.Glyph(icon,16),ToolTip=title,Width=36,Height=32,MinWidth=36,MinHeight=32,
        Padding=new Thickness(0),Margin=new Thickness(2),Focusable=false
    };

    private void RememberModel()
    {
        if (serviceSelector.SelectedItem is not PluginInstance service ||
            language.SelectedItem is not ComboBoxItem { Tag: string model }) return;
        var current = settings();
        current.OcrServiceKey = service.Key;
        current.OcrModels ??= new();
        current.OcrModels[service.Key] = model;
        try { Storage.Save(current); }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, UiText.Get("保存失败")); }
    }

    // Rebuilding the model list raises SelectionChanged too. Only the outer change starts OCR.
    private void RefreshSelectors(string? requested, string? model, HashSet<string>? failed)
    {
        updatingSelectors = true;
        try
        {
            var current = settings();
            var available = catalog.Available("recognize")
                .Where(pair => failed?.Contains(pair.Service.Key) != true).ToList();
            var (selected, package) = available.FirstOrDefault(pair => pair.Service.Key == requested,
                available.FirstOrDefault());
            var services = available.Select(pair => pair.Service).ToList();
            if (!serviceSelector.Items.Cast<PluginInstance>().SequenceEqual(services))
                serviceSelector.ItemsSource = services;
            serviceSelector.SelectedItem = selected;
            heading.Text = selected?.Name ?? "";
            language.Items.Clear();
            if (package != null)
            {
                foreach(var pair in package.Language)
                    language.Items.Add(new ComboBoxItem {Tag=pair.Key,Content=pair.Key switch {
                        "auto"=>package.Id==PotPackage.PaddleId?UiText.Get("中文模型"):UiText.Get("自动"),
                        "zh_cn"=>UiText.Get("简体中文"),"zh_tw"=>UiText.Get("繁体中文"),"en"=>UiText.Get("英语"),"ja"=>UiText.Get("日语"),"ko"=>UiText.Get("韩语"),_=>pair.Value }});
            }
            if (language.Items.Count == 0)
                language.Items.Add(new ComboBoxItem { Tag="auto", Content=UiText.Get("服务默认") });
            var saved = selected == null ? null : selected.Key == requested && model != null
                ? model : current.OcrModels?.GetValueOrDefault(selected.Key);
            var match = language.Items.OfType<ComboBoxItem>().FirstOrDefault(item => Equals(item.Tag, saved));
            language.SelectedItem = match ?? language.Items[0];
        }
        finally { updatingSelectors = false; }
    }

    private void UpdateActions()
    {
        retry.IsEnabled = pending == null && preview.Source != null &&
            serviceSelector.SelectedItem is PluginInstance { Enabled:true, Kind:"recognize" };
        translate.IsEnabled = copyText.IsEnabled = pending == null && !string.IsNullOrWhiteSpace(output.Text);
    }

    internal string CombinedResults() => output.Text.Trim();

    private async Task Identify(bool serviceChanged = false, bool modelChanged = false, HashSet<string>? failed = null)
    {
        CancelRecognition();
        output.Clear();
        var requested = serviceChanged || modelChanged || failed != null
            ? (serviceSelector.SelectedItem as PluginInstance)?.Key
            : settings().OcrServiceKey;
        var selectedModel = modelChanged ? (language.SelectedItem as ComboBoxItem)?.Tag as string : null;
        RefreshSelectors(requested, selectedModel, failed);
        UpdateActions();
        if (preview.Source is not BitmapSource image || language.SelectedItem is not ComboBoxItem model) return;
        if (serviceSelector.SelectedItem is not PluginInstance { Enabled:true, Kind:"recognize" } selected)
        {
            status.Text = catalog.Services.Any(s => s.Enabled && s.Kind == "recognize")
                ? UiText.Get("插件资源缺失或损坏")
                : UiText.Get("没有启用的文字识别服务。请在外接服务中启用一个插件。");
            return;
        }
        if ((serviceChanged || modelChanged) && requested == selected.Key) RememberModel();
        using var cancel = new CancellationTokenSource();
        pending = cancel;
        UpdateActions();
        try
        {
            var current=settings();
            if (!selected.LocalOnly)
            {
                MessageBoxResult answer;
                confirmingRemote = true;
                try { answer = MessageBox.Show(this,UiText.Get("将选区图片发送给已启用的远程 OCR 插件，继续？"),UiText.Get("文字识别"),MessageBoxButton.YesNo); }
                finally { confirmingRemote = false; }
                if (pending != cancel) return;
                if (answer != MessageBoxResult.Yes) { status.Text=UiText.Get("已取消远程服务");return; }
            }
            status.Text = UiText.Get("识别中…");
            using var stream = new MemoryStream();
            var encoder = new PngBitmapEncoder();
            encoder.Frames.Add(BitmapFrame.Create(image));
            encoder.Save(stream);
            var text = await PotRuntime.InvokeAsync(selected, Convert.ToBase64String(stream.ToArray()),
                (string)model.Tag, "", current, cancel.Token);
            if (pending != cancel) return;
            output.Text = text;
            status.Text = UiText.Get("识别完成");
        }
        catch (OperationCanceledException)
        {
            if (pending == cancel) status.Text = UiText.Get("识别已取消或超时");
        }
        catch (Exception ex)
        {
            if (pending != cancel) return;
            // Native dependencies can fail only when the worker runs. Never retry a
            // cancellation or replay an ordinary remote request on a different service.
            if (serviceSelector.Items.Count > 1 && (selected.LocalOnly || selected.CheckPackage(out _) == null))
            {
                failed ??= new();
                failed.Add(selected.Key);
                pending = null;
                await Identify(failed: failed);
                return;
            }
            status.Text = UiText.Get("识别失败：") + ex.Message;
        }
        finally
        {
            if (pending == cancel)
            {
                pending = null;
                UpdateActions();
            }
        }
    }
}
