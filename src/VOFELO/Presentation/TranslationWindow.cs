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
        new("zh_tw", "繁体中文"),
        new("en", "英语"),
        new("ja", "日语"),
        new("ko", "韩语"),
        new("fr", "法语"),
        new("de", "德语"),
        new("es", "西班牙语"),
        new("pt_pt", "葡萄牙语（葡萄牙）"),
        new("pt_br", "葡萄牙语（巴西）"),
        new("it", "意大利语"),
        new("ru", "俄语"),
        new("ar", "阿拉伯语"),
        new("hi", "印地语"),
        new("id", "印度尼西亚语"),
        new("ms", "马来语"),
        new("vi", "越南语"),
        new("th", "泰语"),
        new("tr", "土耳其语"),
        new("fa", "波斯语"),
        new("nl", "荷兰语"),
        new("pl", "波兰语"),
        new("uk", "乌克兰语"),
        new("sv", "瑞典语"),
        new("da", "丹麦语"),
        new("fi", "芬兰语"),
        new("nb_no", "挪威语（书面语）"),
        new("el", "希腊语"),
        new("he", "希伯来语"),
        new("bn", "孟加拉语"),
        new("ur", "乌尔都语"),
        new("ta", "泰米尔语"),
        new("tl", "菲律宾语"),
        new("sw", "斯瓦希里语"),
        new("km", "高棉语"),
    ];

    private readonly ComboBox from = LanguageSelector(true);
    private readonly ComboBox to = LanguageSelector(false);

    private static ComboBox LanguageSelector(bool source) => new()
    {
        HorizontalContentAlignment = source ? HorizontalAlignment.Left : HorizontalAlignment.Right,
        ItemsSource = source ? Languages.Prepend(new KeyValuePair<string,string>("auto", "自动检测")).ToArray() : Languages,
        SelectedValuePath = "Key",
        SelectedValue = source ? "auto" : "zh_cn",
        FontSize = 14,
        Style = (Style)Application.Current.FindResource("LanguageComboBox")
    };
    private readonly StackPanel cards=new();
    private readonly TextBlock status=new() {TextWrapping=TextWrapping.Wrap,Margin=new Thickness(8,4,8,4)};
    private CancellationTokenSource? request;
    private long requestVersion;
    private CancellationTokenSource? speech;
    private System.Windows.Media.MediaPlayer? player;
    private string? audioPath;
    private bool collecting;
    private readonly TextBlock collectionStatus = new() { TextWrapping = TextWrapping.Wrap, Visibility = Visibility.Collapsed };
    private string translatedSource = "";
    private VocabularyTranslation? firstTranslation;

    internal TranslationWindow(PluginCatalog plugins,Func<Settings> settings)
    {
        this.plugins=plugins;this.settings=settings;
        source.FontFamily = new FontFamily("Times New Roman, Microsoft YaHei UI");
        source.FontSize = 20;
        TextOptions.SetTextFormattingMode(source, TextFormattingMode.Ideal);
        System.Windows.Documents.Typography.SetKerning(source, true);
        from.ItemTemplate=LanguageOptionTemplate();to.ItemTemplate=LanguageOptionTemplate();
        Title="VOFELO 翻译";Width=410;Height=790;MinWidth=380;MinHeight=480;ResizeMode=ResizeMode.CanResizeWithGrip;WindowStyle=WindowStyle.None;
        WindowChrome.SetWindowChrome(this,new WindowChrome {CaptionHeight=36,ResizeBorderThickness=new Thickness(6),GlassFrameThickness=new Thickness(0),UseAeroCaptionButtons=false});
        var root=new DockPanel {Margin=new Thickness(8)};Content=root;
        var top=new StackPanel();DockPanel.SetDock(top,Dock.Top);root.Children.Add(top);
        var toolbar=new Grid {Height=36,Margin=new Thickness(-8,-8,-8,10),Background=Brush("#202020")};
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(46)});
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(1,GridUnitType.Star)});
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=GridLength.Auto});
        var leftButton=new StackPanel {Orientation=Orientation.Horizontal};Grid.SetColumn(leftButton,0);toolbar.Children.Add(leftButton);
        var windowButtons=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right,VerticalAlignment=VerticalAlignment.Stretch};
        Grid.SetColumn(windowButtons,2);toolbar.Children.Add(windowButtons);
        Button CaptionButton(StackPanel parent,string title,string path,Action action,bool close=false)
        {
            var shape=new Path {Data=Geometry.Parse(path),Stroke=Brushes.LightGray,StrokeThickness=1.2,Width=10,Height=10,Stretch=Stretch.Uniform};
            var template=new ControlTemplate(typeof(Button));var frame=new FrameworkElementFactory(typeof(Border));frame.Name="Frame";
            frame.SetBinding(Border.BackgroundProperty,new System.Windows.Data.Binding("Background") {RelativeSource=new System.Windows.Data.RelativeSource(System.Windows.Data.RelativeSourceMode.TemplatedParent)});
            var presenter=new FrameworkElementFactory(typeof(ContentPresenter));presenter.SetValue(HorizontalAlignmentProperty,HorizontalAlignment.Center);presenter.SetValue(VerticalAlignmentProperty,VerticalAlignment.Center);frame.AppendChild(presenter);template.VisualTree=frame;
            var hover=new Trigger {Property=IsMouseOverProperty,Value=true};hover.Setters.Add(new Setter(Border.BackgroundProperty,Brush(close?"#C42B1C":"#383838"),"Frame"));template.Triggers.Add(hover);
            var style=new Style(typeof(Button));style.Setters.Add(new Setter(Control.TemplateProperty,template));
            var button=new Button {Content=shape,ToolTip=title,Width=46,Height=36,Padding=new Thickness(0),Margin=new Thickness(0),Background=Brushes.Transparent,BorderThickness=new Thickness(0),Focusable=false,Style=style};
            System.Windows.Automation.AutomationProperties.SetName(button,title);
            button.Click+=(_,_)=>action();WindowChrome.SetIsHitTestVisibleInChrome(button,true);parent.Children.Add(button);return button;
        }
        var pin=CaptionButton(leftButton,"置顶窗口","M5 1 L5 6 L2 9 L8 9 L5 6 M5 9 L5 13",()=>{});
        pin.Content=Icons.Glyph("pin",16);
        pin.Foreground = Brushes.LightGray;
        pin.Click += (_, _) =>
        {
            Topmost = !Topmost;
            pin.Background = Topmost ? Brush("#235158") : Brushes.Transparent;
            pin.Foreground = Topmost ? Brush("#43C8DF") : Brushes.LightGray;
            pin.ToolTip = Topmost ? "已置顶，点击取消置顶" : "置顶窗口";
        };
        Deactivated += (_, _) =>
        {
            if (!Topmost)
                Dispatcher.BeginInvoke(new Action(() =>
                {
                    if (IsLoaded && !IsActive && !Topmost) Close();
                }));
        };
        CaptionButton(windowButtons,"关闭","M1 1 L11 11 M11 1 L1 11",Close,true);
        var titleContent=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};
        titleContent.Children.Add(new Image {Source=new BitmapImage(new Uri("pack://application:,,,/VOFELO;component/Assets/AppIcon.ico")),Width=18,Height=18,Margin=new Thickness(0,0,7,0)});
        titleContent.Children.Add(new TextBlock {Text="VOFELO",FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center});
        var title=new ContentControl {Content=titleContent,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center,IsHitTestVisible=false};
        Grid.SetColumn(title,0);Grid.SetColumnSpan(title,3);toolbar.Children.Add(title);
        top.Children.Add(toolbar);
        var topCard=new Border {Background=Brush("#292929"),BorderBrush=Brush("#4A4A4A"),BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(10),Margin=new Thickness(0,0,0,8)};
        var original=new StackPanel {Background=Brush("#303030"),Margin=new Thickness(1),ClipToBounds=true};
        topCard.Child=original;top.Children.Add(topCard);
        source.PreviewKeyDown+=(_,e)=>
        {
            if(e.Key!=Key.Enter || (Keyboard.Modifiers&ModifierKeys.Shift)!=0)return;
            e.Handled=true;
            _=Dispatcher.BeginInvoke(new Action(async ()=>await Translate()));
        };
        original.Children.Add(source);
        var sourceActions=new StackPanel {Orientation=Orientation.Horizontal,Margin=new Thickness(8,3,8,8),Background=Brush("#303030")};
        var speak=IconButton("朗读原文","speaker_2");speak.Click+=(_,_)=>Speak(source.Text);
        var copy=IconButton("复制原文","copy");copy.Click+=(_,_)=>{if(source.Text.Length>0)Clipboard.SetText(source.Text);};
        var collect=IconButton("添加到单词本","grid");
        collect.IsEnabled = false;
        source.TextChanged += (_, _) => collect.IsEnabled = !string.IsNullOrWhiteSpace(source.Text);
        collect.Click += async (_, _) => await AddToCollection(source.Text, source.SelectedText, source.Text == translatedSource ? firstTranslation : null);
        sourceActions.Children.Add(speak);sourceActions.Children.Add(copy);sourceActions.Children.Add(collect);
        original.Children.Add(sourceActions);
        var languages = new Grid { Background = Brush("#303030"), Margin = new Thickness(0,0,0,8), MinHeight = 42 };
        languages.ColumnDefinitions.Add(new ColumnDefinition());
        languages.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        languages.ColumnDefinitions.Add(new ColumnDefinition());
        languages.Children.Add(from);
        var swap=IconButton("交换语言","arrow_swap");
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
        top.Children.Add(new Border {Background=Brush("#303030"),BorderBrush=Brush("#4A4A4A"),BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(8),Padding=new Thickness(5),Margin=new Thickness(0,0,0,8),Child=languages});
        DockPanel.SetDock(status,Dock.Bottom);root.Children.Add(status);
        DockPanel.SetDock(collectionStatus,Dock.Bottom);root.Children.Add(collectionStatus);
        root.Children.Add(new ScrollViewer {Content=cards,VerticalScrollBarVisibility=ScrollBarVisibility.Auto});
        Closed+=(_,_)=>{requestVersion++;request?.Cancel();StopSpeech();};
    }
    private static SolidColorBrush Brush(string color)=>(SolidColorBrush)new BrushConverter().ConvertFromString(color)!;
    private static Button IconButton(string title,string icon)
    {
        var button=Icons.Button(title,true);
        button.Content=Icons.Glyph(icon,17);
        button.Padding=new Thickness(7);
        button.Margin=new Thickness(4);
        button.Background=Brush("#373737");
        button.BorderBrush=Brush("#505050");
        return button;
    }
    private static DataTemplate LanguageOptionTemplate()
    {
        var text=new FrameworkElementFactory(typeof(TextBlock));
        text.SetBinding(TextBlock.TextProperty,new System.Windows.Data.Binding("Value"));
        text.SetValue(TextBlock.FontSizeProperty,14d);
        return new DataTemplate {VisualTree=text};
    }
    internal void ShowForText(string text, System.Drawing.Rectangle anchor)
    {
        requestVersion++;
        request?.Cancel();source.Text=text;WindowState=WindowState.Normal;
        TranslationPlacement.Move(this, anchor);
        Show();Activate();
        if(string.IsNullOrWhiteSpace(text)){source.Focus();source.CaretIndex=source.Text.Length;}
        else _=Translate();
    }
    private async Task AddToCollection(string input, string selected, VocabularyTranslation? translation, string? selectedMeaning = null)
    {
        if (collecting || string.IsNullOrWhiteSpace(input)) return;
        collectionStatus.Visibility = Visibility.Visible;
        var service = plugins.Services.FirstOrDefault(plugin => plugin.Kind == "collection" && plugin.Enabled);
        if (service is null)
        {
            collectionStatus.Text = "请在「外接服务 → 单词本」添加并启用一个插件。";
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
        collectionStatus.Text = $"正在添加到 {service.Name}…";
        try
        {
            var result = await PotRuntime.InvokeAsync(service, entry.Word, from.SelectedValue as string ?? "auto", "",
                settings(), CancellationToken.None, entry, translation.Target(entry));
            collectionStatus.Text = result == "confirmed" ? $"已添加到 {service.Name}"
                : $"{service.Name} 未确认写入，请先核对单词本再重试。";
        }
        catch (OperationCanceledException) { collectionStatus.Text = $"提交超时，请先核对 {service.Name} 再重试。"; }
        catch (Exception ex) { collectionStatus.Text = $"{service.Name} 添加失败：{ex.Message}"; }
        finally { collecting = false; }
    }
    private async Task Translate()
    {
        if(string.IsNullOrWhiteSpace(source.Text))return;
        long version=++requestVersion;
        request?.Cancel();
        var enabled=plugins.Services.Where(p=>p.Enabled && p.Kind=="translate").ToList();
        cards.Children.Clear();
        if(enabled.Count==0){status.Text="没有启用的翻译插件，请先到外接服务中启用插件。";return;}
        using var cancel=new CancellationTokenSource();request=cancel;
        string input = translatedSource = source.Text;
        firstTranslation = null;
        var calls=new List<(PluginInstance Plugin,TextBox Result)>();
        foreach(var plugin in enabled)
        {
            var card=new Border {Background=Brush("#292929"),BorderBrush=Brush("#4A4A4A"),BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(9),Margin=new Thickness(0,0,0,8)};
            var panel=new DockPanel();card.Child=panel;
            var body=new StackPanel { Margin=new Thickness(1),Background=Brush("#303030") };
            var headingContent=new Grid();headingContent.ColumnDefinitions.Add(new ColumnDefinition());headingContent.ColumnDefinitions.Add(new ColumnDefinition {Width=GridLength.Auto});
            var heading=new TextBlock {Text=plugin.Name,FontWeight=FontWeights.SemiBold,FontSize=14,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(0),TextTrimming=TextTrimming.CharacterEllipsis};headingContent.Children.Add(heading);
            var inward = Geometry.Parse("M8,0 V6 M4,2 L8,6 L12,2 M8,18 V12 M4,16 L8,12 L12,16");
            var outward = Geometry.Parse("M8,7 V0 M4,4 L8,0 L12,4 M8,11 V18 M4,14 L8,18 L12,14");
            var chevron = new Path { Data = inward, Stroke = Brushes.LightGray, StrokeThickness = 1.6,
                Width = 16, Height = 20, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(8,0,0,0) };
            Grid.SetColumn(chevron,1);headingContent.Children.Add(chevron);
            var toggle = new Button { Content = headingContent, Margin = new Thickness(0), ToolTip = "收起译文",
                Template = (ControlTemplate)FindResource("TranslationResultHeader") };
            toggle.Click += (_, _) =>
            {
                bool collapse = body.Visibility == Visibility.Visible;
                body.Visibility = collapse ? Visibility.Collapsed : Visibility.Visible;
                chevron.Data = collapse ? outward : inward;
                toggle.ToolTip = collapse ? "展开译文" : "收起译文";
                toggle.Tag = collapse ? "collapsed" : null;
            };
            DockPanel.SetDock(toggle,Dock.Top);panel.Children.Add(toggle);
            var content=new StackPanel {Background=Brush("#303030")};
            var result=new TextBox {Text="翻译中…",IsReadOnly=true,TextWrapping=TextWrapping.Wrap,
                FontSize=20,Margin=new Thickness(5,7,5,7),Padding=new Thickness(0),
                BorderThickness=new Thickness(0),Background=Brushes.Transparent,
                VerticalScrollBarVisibility=ScrollBarVisibility.Disabled,
                HorizontalScrollBarVisibility=ScrollBarVisibility.Disabled};
            var actions=new StackPanel {Orientation=Orientation.Horizontal};content.Children.Add(result);content.Children.Add(actions);
            body.Children.Add(content);panel.Children.Add(body);
            var say=IconButton("朗读译文","speaker_2");say.Click+=(_,_)=>Speak(result.Text);actions.Children.Add(say);
            var copy=IconButton("复制译文","copy");copy.Click+=(_,_)=>{if(!string.IsNullOrWhiteSpace(result.Text))Clipboard.SetText(result.Text);};actions.Children.Add(copy);
            cards.Children.Add(card);calls.Add((plugin,result));
        }
        status.Text="正在调用已启用的翻译插件…";
        try
        {
            string sourceLanguage=from.SelectedValue as string??"auto";string targetLanguage=to.SelectedValue as string??"zh_cn";
            foreach(var (plugin,result) in calls)
            {
                cancel.Token.ThrowIfCancellationRequested();
                try
                {
                    var json = await PotRuntime.InvokeAsync(plugin,input,sourceLanguage,targetLanguage,settings(),cancel.Token,jsonTranslation:true);
                    if(version!=requestVersion || cancel.IsCancellationRequested)return;
                    var translation = VocabularyTranslation.Read(json);
                    result.Text = translation.Meaning;
                    if (!string.IsNullOrWhiteSpace(result.Text)) firstTranslation ??= translation;
                }
                catch(Exception ex) when(ex is not OperationCanceledException)
                {
                    if(version!=requestVersion || cancel.IsCancellationRequested)return;
                    result.Text="翻译失败："+ex.Message;
                }
            }
            if(version==requestVersion)status.Text="翻译完成";
        }
        catch(OperationCanceledException){if(version==requestVersion)status.Text="已取消";}
        finally{if(ReferenceEquals(request,cancel))request=null;}
    }
    private async void Speak(string text)
    {
        if(string.IsNullOrWhiteSpace(text))return;
        StopSpeech();using var cancel=new CancellationTokenSource();speech=cancel;
        var services=plugins.Services.Where(p=>p.Enabled && p.Kind=="tts").ToList();
        if(services.Count==0){status.Text="没有启用的语音合成插件。";speech=null;return;}
        try
        {
            foreach(var service in services)
            {
                string encoded=await PotRuntime.InvokeAsync(service,text,text.Any(c=>c>='\u4e00' && c<='\u9fff')?"zh_cn":"en","",settings(),cancel.Token);
                var bytes=Convert.FromBase64String(encoded);string ext=bytes.AsSpan().StartsWith("RIFF"u8)?".wav":".mp3";
                audioPath=System.IO.Path.Combine(System.IO.Path.GetTempPath(),Guid.NewGuid()+ext);System.IO.File.WriteAllBytes(audioPath,bytes);
                var active=new System.Windows.Media.MediaPlayer();player=active;var ended=new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                active.MediaEnded+=(_,_)=>ended.TrySetResult(true);active.MediaFailed+=(_,e)=>ended.TrySetException(e.ErrorException);
                active.Open(new Uri(audioPath));active.Play();using(cancel.Token.Register(()=>{active.Stop();ended.TrySetCanceled(cancel.Token);}))await ended.Task;
                active.Close();player=null;System.IO.File.Delete(audioPath);audioPath=null;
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
}
