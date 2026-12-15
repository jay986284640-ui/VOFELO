using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Shell;

namespace VOFELO;

internal sealed class TranslationWindow : Window
{
    private readonly PluginCatalog plugins;
    private readonly Func<Settings> settings;
    private readonly TextBox source=new() {AcceptsReturn=true,TextWrapping=TextWrapping.Wrap,MinHeight=96,MaxHeight=220,
        VerticalScrollBarVisibility=ScrollBarVisibility.Auto,BorderThickness=new Thickness(0),Background=Brushes.Transparent,
        Margin=new Thickness(0),Padding=new Thickness(9,6,9,6)};
    private static readonly KeyValuePair<string,string>[] Languages =
    [
        new("zh_cn", "简体中文"),
        new("zh_tw", "繁體中文"),
        new("en", "English"),
        new("ja", "日本語"),
        new("ko", "한국어"),
        new("fr", "Français"),
        new("de", "Deutsch"),
        new("es", "Español"),
        new("pt_pt", "Português (Portugal)"),
        new("pt_br", "Português (Brasil)"),
        new("it", "Italiano"),
        new("ru", "Русский"),
        new("ar", "العربية"),
        new("hi", "हिन्दी"),
        new("id", "Bahasa Indonesia"),
        new("ms", "Bahasa Melayu"),
        new("vi", "Tiếng Việt"),
        new("th", "ไทย"),
        new("tr", "Türkçe"),
        new("fa", "فارسی"),
        new("nl", "Nederlands"),
        new("pl", "Polski"),
        new("uk", "Українська"),
        new("sv", "Svenska"),
        new("da", "Dansk"),
        new("fi", "Suomi"),
        new("nb_no", "Norsk bokmål"),
        new("el", "Ελληνικά"),
        new("he", "עברית"),
        new("bn", "বাংলা"),
        new("ur", "اردو"),
        new("ta", "தமிழ்"),
        new("tl", "Filipino"),
        new("sw", "Kiswahili"),
        new("km", "ខ្មែរ"),
    ];

    private readonly ComboBox from = LanguageSelector(true);
    private readonly ComboBox to = LanguageSelector(false);

    private static ComboBox LanguageSelector(bool source) => new()
    {
        HorizontalContentAlignment = source ? HorizontalAlignment.Left : HorizontalAlignment.Right,
        ItemsSource = source ? Languages.Prepend(new KeyValuePair<string,string>("auto", UiText.Get("自动检测"))).ToArray() : Languages,
        SelectedValuePath = "Key",
        SelectedValue = source ? "auto" : "zh_cn",
        FontSize = 14,
        Style = (Style)Application.Current.FindResource("LanguageComboBox")
    };
    private readonly StackPanel cards=new() { VerticalAlignment=VerticalAlignment.Top };
    private readonly ResultsViewer results = new();

    // Read-only result text boxes have their own scroll viewers. Scroll the whole list first.
    internal sealed class ResultsViewer : ScrollViewer
    {
        protected override void OnPreviewMouseWheel(MouseWheelEventArgs e)
        {
            base.OnPreviewMouseWheel(e);
            if (!e.Handled && ScrollableHeight > 0) base.OnMouseWheel(e);
        }
    }
    private readonly TextBlock status=new() {TextWrapping=TextWrapping.Wrap,Margin=new Thickness(8,4,8,4)};
    private CancellationTokenSource? request;
    private long requestVersion;
    internal bool IsTranslating => request is { IsCancellationRequested: false };
    private readonly SpeechPlayback speech;
    private bool dismissedOnDeactivation;
    private bool collecting;
    private readonly TextBlock collectionStatus = new() { TextWrapping = TextWrapping.Wrap, Visibility = Visibility.Collapsed };
    private string translatedSource = "";
    private VocabularyTranslation? firstTranslation;

    internal TranslationWindow(PluginCatalog plugins,Func<Settings> settings,SpeechPlayback speech)
    {
        this.plugins=plugins;this.settings=settings;this.speech=speech;
        var target = settings().TranslationTarget;
        if (Languages.Any(language => language.Key == target))
            to.SelectedValue = target;
        to.SelectionChanged += TargetChanged;
        source.FontFamily = new FontFamily("Times New Roman, Microsoft YaHei UI");
        source.FontSize = 20;
        TextOptions.SetTextFormattingMode(source, TextFormattingMode.Ideal);
        System.Windows.Documents.Typography.SetKerning(source, true);
        from.ItemTemplate=LanguageOptionTemplate();to.ItemTemplate=LanguageOptionTemplate();
        if(TryFindResource(typeof(Window)) is Style windowStyle) Style=windowStyle;
        Title=UiText.Get("VOFELO 翻译");
        Width=TranslationPlacement.DefaultWidth;
        Height=TranslationPlacement.DefaultHeight;
        MinWidth=360;MinHeight=360;ResizeMode=ResizeMode.CanResizeWithGrip;WindowStyle=WindowStyle.None;
        SizeChanged+=(_,e)=>source.MaxHeight=Math.Clamp(e.NewSize.Height*0.28,96,220);
        WindowChrome.SetWindowChrome(this,new WindowChrome {CaptionHeight=36,ResizeBorderThickness=new Thickness(6),GlassFrameThickness=new Thickness(0),UseAeroCaptionButtons=false});
        if (UiText.Language == "ar") FlowDirection = FlowDirection.RightToLeft;
        var root=new DockPanel {Margin=new Thickness(8)};Content=root;
        var top=new StackPanel();DockPanel.SetDock(top,Dock.Top);root.Children.Add(top);
        var toolbar=new Grid {Height=36,Margin=new Thickness(-8,-8,-8,10),Background=Palette.Canvas};
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(46)});
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(1,GridUnitType.Star)});
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=GridLength.Auto});
        var leftButton=new StackPanel {Orientation=Orientation.Horizontal};Grid.SetColumn(leftButton,0);toolbar.Children.Add(leftButton);
        var windowButtons=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right,VerticalAlignment=VerticalAlignment.Stretch};
        Grid.SetColumn(windowButtons,2);toolbar.Children.Add(windowButtons);
        Button CaptionButton(StackPanel parent,string title,string path,Action action,bool close=false)
        {
            var shape=new Path {Data=Geometry.Parse(path),Stroke=Palette.Muted,StrokeThickness=1.2,Width=10,Height=10,Stretch=Stretch.Uniform};
            var template=new ControlTemplate(typeof(Button));var frame=new FrameworkElementFactory(typeof(Border));frame.Name="Frame";
            frame.SetBinding(Border.BackgroundProperty,new System.Windows.Data.Binding("Background") {RelativeSource=new System.Windows.Data.RelativeSource(System.Windows.Data.RelativeSourceMode.TemplatedParent)});
            var presenter=new FrameworkElementFactory(typeof(ContentPresenter));presenter.SetValue(HorizontalAlignmentProperty,HorizontalAlignment.Center);presenter.SetValue(VerticalAlignmentProperty,VerticalAlignment.Center);frame.AppendChild(presenter);template.VisualTree=frame;
            var hover=new Trigger {Property=IsMouseOverProperty,Value=true};hover.Setters.Add(new Setter(Border.BackgroundProperty,close?Palette.Selected:Palette.Hover,"Frame"));template.Triggers.Add(hover);
            var style=new Style(typeof(Button));style.Setters.Add(new Setter(Control.TemplateProperty,template));
            var button=new Button {Content=shape,ToolTip=title,Width=46,Height=36,Padding=new Thickness(0),Margin=new Thickness(0),Background=Brushes.Transparent,BorderThickness=new Thickness(0),Focusable=false,Style=style};
            System.Windows.Automation.AutomationProperties.SetName(button,title);
            button.Click+=(_,_)=>action();WindowChrome.SetIsHitTestVisibleInChrome(button,true);parent.Children.Add(button);return button;
        }
        var pin=CaptionButton(leftButton,UiText.Get("置顶窗口"),"M5 1 L5 6 L2 9 L8 9 L5 6 M5 9 L5 13",()=>{});
        pin.Content=Icons.Glyph("pin",16);
        pin.Foreground = Palette.Muted;
        pin.Click += (_, _) =>
        {
            Topmost = !Topmost;
            pin.Background = Topmost ? Palette.Selected : Brushes.Transparent;
            pin.Foreground = Topmost ? Palette.Accent : Palette.Muted;
            pin.ToolTip = Topmost ? UiText.Get("已置顶，点击取消置顶") : UiText.Get("置顶窗口");
        };
        Deactivated += (_, _) => Dispatcher.InvokeAsync(() =>
        {
            if (IsVisible) TranslationPopupFocus.DismissIfOutside();
        }, System.Windows.Threading.DispatcherPriority.Background);
        CaptionButton(windowButtons,UiText.Get("关闭"),"M1 1 L11 11 M11 1 L1 11",Close,true);
        var titleContent=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};
        titleContent.Children.Add(new Image {Source=new BitmapImage(new Uri("pack://application:,,,/VOFELO;component/Assets/AppIcon.ico")),Width=18,Height=18,Margin=new Thickness(0,0,7,0)});
        titleContent.Children.Add(new TextBlock {Text="VOFELO",FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center});
        var title=new ContentControl {Content=titleContent,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center,IsHitTestVisible=false};
        Grid.SetColumn(title,0);Grid.SetColumnSpan(title,3);toolbar.Children.Add(title);
        top.Children.Add(toolbar);
        var topCard=new Border {Background=Palette.Card,BorderBrush=Palette.Line,BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(10),Margin=new Thickness(0,0,0,8)};
        var original=new StackPanel {Background=Brushes.Transparent,Margin=new Thickness(1),ClipToBounds=true};
        topCard.Child=original;top.Children.Add(topCard);
        source.PreviewKeyDown+=(_,e)=>
        {
            if(e.Key!=Key.Enter || (Keyboard.Modifiers&ModifierKeys.Shift)!=0)return;
            e.Handled=true;
            _=Dispatcher.BeginInvoke(new Action(async ()=>await Translate()));
        };
        original.Children.Add(source);
        var sourceActions=new StackPanel {Orientation=Orientation.Horizontal,Margin=new Thickness(8,3,8,8),Background=Palette.Card};
        var speak=IconButton(UiText.Get("朗读原文"),"speaker_2");speak.Click+=(_,_)=>Speak(source.Text);
        var copy=IconButton(UiText.Get("复制原文"),"copy");copy.Click+=(_,_)=>{if(source.Text.Length>0)Clipboard.SetText(source.Text);};
        var collect=IconButton(UiText.Get("添加到单词本"),"grid");
        collect.IsEnabled = false;
        source.TextChanged += (_, _) =>
        {
            collect.IsEnabled = !string.IsNullOrWhiteSpace(source.Text);
            if (!collect.IsEnabled) ResetTranslation();
        };
        collect.Click += async (_, _) => await AddToCollection(source.Text, source.SelectedText, source.Text == translatedSource ? firstTranslation : null);
        sourceActions.Children.Add(speak);sourceActions.Children.Add(copy);sourceActions.Children.Add(collect);
        original.Children.Add(sourceActions);
        var languages = new Grid { Background = Palette.Card, Margin = new Thickness(0,0,0,8), MinHeight = 42 };
        languages.ColumnDefinitions.Add(new ColumnDefinition());
        languages.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        languages.ColumnDefinitions.Add(new ColumnDefinition());
        languages.Children.Add(from);
        var swap=IconButton(UiText.Get("交换语言"),"arrow_swap");
        swap.VerticalAlignment=VerticalAlignment.Center;
        swap.Height=30;
        swap.MinHeight=30;
        swap.Padding=new Thickness(5,0,5,0);
        swap.Margin=new Thickness(4,0,4,0);
        Grid.SetColumn(swap,1);languages.Children.Add(swap);
        swap.Click += (_, _) =>
        {
            if (from.SelectedValue is not string sourceLanguage || to.SelectedValue is not string targetLanguage ||
                sourceLanguage == "auto" || targetLanguage == "auto")
                return;

            from.SelectedValue = targetLanguage;
            to.SelectedValue = sourceLanguage;
        };
        Grid.SetColumn(to,2);languages.Children.Add(to);
        top.Children.Add(new Border {Background=Palette.Card,BorderBrush=Palette.Line,BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(8),Padding=new Thickness(5),Margin=new Thickness(0,0,0,8),Child=languages});
        DockPanel.SetDock(status,Dock.Bottom);root.Children.Add(status);
        DockPanel.SetDock(collectionStatus,Dock.Bottom);root.Children.Add(collectionStatus);
        results.Content = cards;
        results.VerticalScrollBarVisibility = ScrollBarVisibility.Auto;
        root.Children.Add(results);
        placement = new TranslationPlacement(this);
        Closed+=(_,_)=>{requestVersion++;request?.Cancel();if(!dismissedOnDeactivation)speech.Stop();};
    }

    private void TargetChanged(object sender, SelectionChangedEventArgs e)
    {
        if (to.SelectedItem is not KeyValuePair<string, string> language) return;
        _ = Translate();
        var current = settings();
        var previous = current.TranslationTarget;
        if (previous == language.Key) return;
        current.TranslationTarget = language.Key;
        try { Storage.Save(current); }
        catch (Exception ex)
        {
            current.TranslationTarget = previous;
            status.Text = UiText.Get("保存失败") + " · " + ex.Message;
        }
    }

    internal void DismissOnFocusLoss()
    {
        dismissedOnDeactivation=true;
        Close();
    }


    private static Button IconButton(string title,string icon)
    {
        var button=Icons.Button(title,true);
        button.Content=Icons.Glyph(icon,17);
        button.Padding=new Thickness(7);
        button.Margin=new Thickness(4);
        button.Background=Palette.Field;
        button.BorderBrush=Palette.Line;
        return button;
    }
    private static DataTemplate LanguageOptionTemplate()
    {
        var text=new FrameworkElementFactory(typeof(TextBlock));
        text.SetBinding(TextBlock.TextProperty,new System.Windows.Data.Binding("Value"));
        text.SetValue(TextBlock.FontSizeProperty,14d);
        text.SetValue(TextBlock.MarginProperty, new Thickness(0));
        text.SetValue(TextBlock.TextWrappingProperty, TextWrapping.Wrap);
        return new DataTemplate {VisualTree=text};
    }
    private readonly TranslationPlacement placement;

    internal void ShowForText(string text, System.Drawing.Rectangle anchor, Window? beside = null)
    {
        // A pinned window can receive another shortcut from a different application.
        if (beside is null && IsTranslating && (string.IsNullOrWhiteSpace(text) || text == translatedSource)) return;
        from.SelectedValue = "auto";
        source.Text = text;
        WindowState = WindowState.Normal;
        placement.Move(anchor, beside);
        Show();Activate();
        _ = Translate();
        if (string.IsNullOrWhiteSpace(text)) { source.Focus(); source.CaretIndex = source.Text.Length; }
    }
    private async Task AddToCollection(string input, string selected, VocabularyTranslation? translation, string? selectedMeaning = null)
    {
        if (collecting || string.IsNullOrWhiteSpace(input)) return;
        collectionStatus.Visibility = Visibility.Visible;
        var service = plugins.Available("collection").FirstOrDefault().Service;
        if (service is null)
        {
            collectionStatus.Text = UiText.Get("请在「外接服务 → 单词本」添加并启用一个插件。");
            return;
        }
        translation ??= new VocabularyTranslation("");
        var term = string.IsNullOrWhiteSpace(selected) ? input.Trim() : selected.Trim();
        bool fromSentence = term != input.Trim();
        if (fromSentence) translation = new VocabularyTranslation(translation.Meaning);
        var entry = new CollectionEntry(term, translation.Phonetic,
            string.IsNullOrWhiteSpace(selectedMeaning) ? translation.Meaning : selectedMeaning,
            fromSentence ? input : translation.Example);
        collecting = true;
        collectionStatus.Text = UiText.Format("正在添加到 {0}…", service.Name);
        try
        {
            var result = await PotRuntime.InvokeAsync(service, entry.Word, from.SelectedValue as string ?? "auto", "",
                settings(), CancellationToken.None, entry, translation.Target(entry));
            collectionStatus.Text = result == "confirmed" ? UiText.Format("已添加到 {0}", service.Name)
                : UiText.Format("{0} 未确认写入，请先核对单词本再重试。", service.Name);
        }
        catch (OperationCanceledException) { collectionStatus.Text = UiText.Format("提交超时，请先核对 {0} 再重试。", service.Name); }
        catch (Exception ex) { collectionStatus.Text = UiText.Format("{0} 添加失败：{1}", service.Name, ex.Message); }
        finally { collecting = false; }
    }
    private void ResetTranslation()
    {
        requestVersion++;
        var previous = request;
        request = null;
        previous?.Cancel();
        cards.Children.Clear();
        results.ScrollToTop();
        firstTranslation = null;
        translatedSource = "";
        status.Text = "";
    }

    private Task Translate()
    {
        string input = source.Text;
        string sourceLanguage = from.SelectedValue as string ?? "auto";
        string targetLanguage = to.SelectedValue as string ?? "zh_cn";
        return TranslateWith((plugin, token) => PotRuntime.InvokeAsync(plugin, input, sourceLanguage,
            targetLanguage, settings(), token, jsonTranslation: true));
    }

    internal async Task TranslateWith(Func<PluginInstance, CancellationToken, Task<string>> invoke)
    {
        ResetTranslation();
        if (string.IsNullOrWhiteSpace(source.Text)) return;
        long version = requestVersion;
        var enabled=plugins.Available("translate").Select(pair => pair.Service).ToList();
        if(enabled.Count==0){status.Text=UiText.Get("没有启用的翻译插件，请先到外接服务中启用插件。");return;}
        using var cancel=new CancellationTokenSource();request=cancel;
        translatedSource = source.Text;
        var calls=new List<(PluginInstance Plugin,TextBox Result)>();
        foreach(var plugin in enabled)
        {
            var card=new Border {Background=Palette.Card,BorderBrush=Palette.Line,BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(9),Margin=new Thickness(0,0,0,8)};
            var panel=new DockPanel();card.Child=panel;
            var body=new StackPanel { Margin=new Thickness(1),Background=Brushes.Transparent };
            var headingContent=new Grid();headingContent.ColumnDefinitions.Add(new ColumnDefinition());headingContent.ColumnDefinitions.Add(new ColumnDefinition {Width=GridLength.Auto});
            var heading=new TextBlock {Text=plugin.Name,FontWeight=FontWeights.SemiBold,FontSize=14,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(0),TextTrimming=TextTrimming.CharacterEllipsis};headingContent.Children.Add(heading);
            var inward = Geometry.Parse("M8,0 V6 M4,2 L8,6 L12,2 M8,18 V12 M4,16 L8,12 L12,16");
            var outward = Geometry.Parse("M8,7 V0 M4,4 L8,0 L12,4 M8,11 V18 M4,14 L8,18 L12,14");
            var chevron = new Path { Data = inward, Stroke = Palette.Muted, StrokeThickness = 1.6,
                Width = 16, Height = 20, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(8,0,0,0) };
            Grid.SetColumn(chevron,1);headingContent.Children.Add(chevron);
            var toggle = new Button { Content = headingContent, Margin = new Thickness(0), ToolTip = UiText.Get("收起译文"),
                Template = (ControlTemplate)FindResource("TranslationResultHeader") };
            toggle.Click += (_, _) =>
            {
                bool collapse = body.Visibility == Visibility.Visible;
                body.Visibility = collapse ? Visibility.Collapsed : Visibility.Visible;
                chevron.Data = collapse ? outward : inward;
                toggle.ToolTip = collapse ? UiText.Get("展开译文") : UiText.Get("收起译文");
                toggle.Tag = collapse ? "collapsed" : null;
            };
            DockPanel.SetDock(toggle,Dock.Top);panel.Children.Add(toggle);
            var content=new StackPanel {Background=Brushes.Transparent};
            var result=new TextBox {Text=UiText.Get("翻译中…"),IsReadOnly=true,TextWrapping=TextWrapping.Wrap,
                FontSize=20,Margin=new Thickness(5,7,5,7),Padding=new Thickness(0),
                BorderThickness=new Thickness(0),Background=Brushes.Transparent,
                VerticalScrollBarVisibility=ScrollBarVisibility.Disabled,
                HorizontalScrollBarVisibility=ScrollBarVisibility.Disabled};
            var actions=new StackPanel {Orientation=Orientation.Horizontal};content.Children.Add(result);content.Children.Add(actions);
            body.Children.Add(content);panel.Children.Add(body);
            var say=IconButton(UiText.Get("朗读译文"),"speaker_2");say.Click+=(_,_)=>Speak(result.Text);actions.Children.Add(say);
            var copy=IconButton(UiText.Get("复制译文"),"copy");copy.Click+=(_,_)=>{if(!string.IsNullOrWhiteSpace(result.Text))Clipboard.SetText(result.Text);};actions.Children.Add(copy);
            cards.Children.Add(card);calls.Add((plugin,result));
        }
        status.Text=UiText.Get("正在调用已启用的翻译插件…");
        try
        {
            foreach(var (plugin,result) in calls)
            {
                cancel.Token.ThrowIfCancellationRequested();
                try
                {
                    var json = await invoke(plugin, cancel.Token);
                    if(version!=requestVersion || cancel.IsCancellationRequested)return;
                    var translation = VocabularyTranslation.Read(json);
                    result.Text = translation.Meaning;
                    if (!string.IsNullOrWhiteSpace(result.Text)) firstTranslation ??= translation;
                }
                catch (OperationCanceledException) when (!cancel.IsCancellationRequested && version == requestVersion)
                {
                    result.Text = UiText.Get("翻译超时");
                }
                catch(Exception ex) when(ex is not OperationCanceledException)
                {
                    if(version!=requestVersion || cancel.IsCancellationRequested)return;
                    result.Text=UiText.Get("翻译失败：")+ex.Message;
                }
            }
            if(version==requestVersion)status.Text=UiText.Get("翻译完成");
        }
        catch(OperationCanceledException){if(version==requestVersion)status.Text=UiText.Get("已取消");}
        finally{if(ReferenceEquals(request,cancel))request=null;}
    }
    private async void Speak(string text)
    {
        if(string.IsNullOrWhiteSpace(text))return;
        var services=plugins.Available("tts").Select(pair => pair.Service).ToList();
        if(services.Count==0){speech.Stop();status.Text=UiText.Get("没有启用的语音合成插件。");return;}
        try
        {
            await speech.RunAsync(async token=>
            {
                string language=text.Any(c=>c>='\u4e00' && c<='\u9fff')?"zh_cn":"en";
                foreach(var service in services)
                {
                    token.ThrowIfCancellationRequested();
                    try
                    {
                        string encoded=await PotRuntime.InvokeAsync(service,text,language,"",settings(),token);
                        await SpeechPlayback.PlayAudioAsync(Convert.FromBase64String(encoded),token);
                    }
                    catch (Exception ex) when (ex is not OperationCanceledException && service != services[^1])
                    {
                        if (IsLoaded) status.Text = UiText.Get("朗读失败：") + service.Name + " · " + ex.Message;
                    }
                }
            });
        }
        catch(OperationCanceledException){}
        catch(Exception ex){if(IsLoaded)status.Text=UiText.Get("朗读失败：")+ex.Message;}
    }
}
