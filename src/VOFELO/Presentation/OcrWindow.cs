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
    private readonly BitmapSource image;
    private readonly Func<Settings> settings;
    private readonly PluginCatalog catalog;
    private readonly ComboBox serviceSelector=new();
    private readonly ComboBox language=new();
    private readonly Grid results=new();
    private readonly Dictionary<string,TextBox> serviceOutputs=new();
    private readonly Dictionary<string,string> recognitionResults=new();
    private readonly TextBlock status=new() {TextWrapping=TextWrapping.Wrap};
    private readonly Button retry=ActionButton("重新识别","arrow_clockwise");
    private readonly Button translate=ActionButton("翻译","translate");
    private readonly Button copyText=ActionButton("复制文本","copy");
    private CancellationTokenSource? pending;
    internal OcrWindow(BitmapSource source,Func<Settings> currentSettings,PluginCatalog catalog,Action<string> translateText)
    {
        image=source;settings=currentSettings;this.catalog=catalog;
        Title="VOFELO";Width=800;Height=420;MinWidth=630;MinHeight=310;
        WindowStyle=WindowStyle.None;
        WindowChrome.SetWindowChrome(this,new WindowChrome {CaptionHeight=36,ResizeBorderThickness=new Thickness(6),GlassFrameThickness=new Thickness(0),UseAeroCaptionButtons=false});
        var monitor=CaptureData.Items.TryGetValue(source,out var capture)
            ? System.Windows.Forms.Screen.FromRectangle(new System.Drawing.Rectangle(capture.ScreenX+capture.X,capture.ScreenY+capture.Y,capture.Width,capture.Height))
            : System.Windows.Forms.Screen.FromPoint(System.Windows.Forms.Cursor.Position);
        var work=monitor.WorkingArea;
        double scale=CaptureWindow.GetDpi(monitor)/96d;
        Left=(work.Left+Math.Max(0,(work.Width-Width*scale)/2))/scale;
        Top=(work.Top+Math.Max(0,(work.Height-Height*scale)/2))/scale;
        var root=new DockPanel {Margin=new Thickness(8)};Content=root;
        var toolbar=new Grid {Height=36,Margin=new Thickness(-8,-8,-8,8),Background=new SolidColorBrush(Color.FromRgb(32,32,32))};
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(46)});
        toolbar.ColumnDefinitions.Add(new ColumnDefinition());
        toolbar.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(46)});
        var pin=CaptionButton("置顶窗口","pin",()=>{});
        pin.Click+=(_,_)=>{Topmost=!Topmost;pin.Background=Topmost?new SolidColorBrush(Color.FromRgb(35,81,88)):Brushes.Transparent;pin.Foreground=Topmost?new SolidColorBrush(Color.FromRgb(67,200,223)):Brushes.LightGray;pin.ToolTip=Topmost?"已置顶，点击取消置顶":"置顶窗口";};
        Grid.SetColumn(pin,0);toolbar.Children.Add(pin);
        var titleContent=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};
        titleContent.Children.Add(new Image {Source=new BitmapImage(new Uri("pack://application:,,,/VOFELO;component/Assets/AppIcon.ico")),Width=18,Height=18,Margin=new Thickness(0,0,7,0)});
        titleContent.Children.Add(new TextBlock {Text="VOFELO",FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center});
        var centeredTitle=new ContentControl {Content=titleContent,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center,IsHitTestVisible=false};
        Grid.SetColumn(centeredTitle,0);Grid.SetColumnSpan(centeredTitle,3);toolbar.Children.Add(centeredTitle);
        var close=CaptionButton("关闭","dismiss",Close,true);Grid.SetColumn(close,2);toolbar.Children.Add(close);
        DockPanel.SetDock(toolbar,Dock.Top);root.Children.Add(toolbar);
        language.MinWidth=95;language.Height=32;language.Margin=new Thickness(2);language.Padding=new Thickness(6,0,6,0);language.ToolTip="识别语言";
        serviceSelector.MinWidth=125;serviceSelector.Height=32;serviceSelector.Margin=new Thickness(2);serviceSelector.Padding=new Thickness(6,0,6,0);serviceSelector.ToolTip="选择文字识别插件";
        serviceSelector.DisplayMemberPath=nameof(PluginInstance.Name);
        serviceSelector.SelectedValuePath=nameof(PluginInstance.Key);
        serviceSelector.SelectionChanged+=(_,_)=>ShowSelectedResult();
        retry.Click+=async (_,_)=>await Identify();
        translate.Click+=(_,_)=>translateText(CombinedResults());
        DockPanel.SetDock(status,Dock.Bottom);root.Children.Add(status);
        var grid=new Grid();grid.ColumnDefinitions.Add(new ColumnDefinition());grid.ColumnDefinitions.Add(new ColumnDefinition());root.Children.Add(grid);
        DockPanel Pane(int column)
        {
            var panel=new DockPanel();
            var frame=new Border {CornerRadius=new CornerRadius(9),Background=new SolidColorBrush(Color.FromRgb(40,40,40)),Margin=new Thickness(4),Padding=new Thickness(6),Child=panel};
            Grid.SetColumn(frame,column);grid.Children.Add(frame);return panel;
        }
        var left=Pane(0);var right=Pane(1);
        StackPanel Tools(DockPanel parent)
        {
            var row=new StackPanel {Orientation=Orientation.Horizontal};DockPanel.SetDock(row,Dock.Bottom);parent.Children.Add(row);return row;
        }
        var leftTools=Tools(left);
        leftTools.Children.Add(serviceSelector);
        leftTools.Children.Add(language);
        var copy=ActionButton("复制图片","copy");leftTools.Children.Add(copy);copy.Click+=(_,_)=>Clipboard.SetImage(image);
        left.Children.Add(new Image {Source=image,Stretch=Stretch.Uniform});
        var rightTools=Tools(right);
        rightTools.Children.Add(copyText);copyText.Click+=(_,_)=>Clipboard.SetText(CombinedResults());
        rightTools.Children.Add(retry);rightTools.Children.Add(translate);
        right.Children.Add(results);
        Loaded+=async (_,_)=>{Refresh();await Identify();};
        Closed+=(_,_)=>pending?.Cancel();
    }

    private static Button CaptionButton(string title,string icon,Action action,bool close=false)
    {
        var color=Brushes.LightGray;
        var frame=new FrameworkElementFactory(typeof(Border));frame.Name="Frame";
        frame.SetBinding(Border.BackgroundProperty,new System.Windows.Data.Binding("Background"){RelativeSource=System.Windows.Data.RelativeSource.TemplatedParent});
        var presenter=new FrameworkElementFactory(typeof(ContentPresenter));
        presenter.SetValue(HorizontalAlignmentProperty,HorizontalAlignment.Center);
        presenter.SetValue(VerticalAlignmentProperty,VerticalAlignment.Center);
        frame.AppendChild(presenter);
        var template=new ControlTemplate(typeof(Button)){VisualTree=frame};
        var hover=new Trigger {Property=IsMouseOverProperty,Value=true};
        hover.Setters.Add(new Setter(Border.BackgroundProperty,new SolidColorBrush(close?Color.FromRgb(196,43,28):Color.FromRgb(56,56,56)),"Frame"));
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

    private void Refresh()
    {
        string? previous=serviceSelector.SelectedValue as string;
        var enabled=catalog.Services.Where(s=>s.Enabled && s.Kind=="recognize").ToList();
        serviceSelector.ItemsSource=enabled;
        serviceSelector.SelectedValue=enabled.Any(plugin=>plugin.Key==previous)?previous:enabled.FirstOrDefault()?.Key;
        ShowSelectedResult(serviceSelector.SelectedItem as PluginInstance);
    }
    private void ShowSelectedResult(PluginInstance? selected=null)
    {
        selected??=serviceSelector.SelectedItem as PluginInstance;
        results.Children.Clear();results.RowDefinitions.Clear();serviceOutputs.Clear();language.Items.Clear();
        if(selected is {Enabled:true,Kind:"recognize"})
        {
            var package=selected.Package();
            foreach(var pair in package.Language)
                language.Items.Add(new ComboBoxItem {Tag=pair.Key,Content=pair.Key switch {
                    "auto"=>package.Id==PotPackage.PaddleId?"中文模型":"自动",
                    "zh_cn"=>"简体中文","zh_tw"=>"繁体中文","en"=>"英语","ja"=>"日语","ko"=>"韩语",_=>pair.Value }});
            if(language.Items.Count==0)language.Items.Add(new ComboBoxItem {Tag="auto",Content="服务默认"});
            language.SelectedIndex=0;
            AddResult(selected.Key,selected.Name);
            if(recognitionResults.TryGetValue(selected.Key,out var value))serviceOutputs[selected.Key].Text=value;
            status.Text=selected.LocalOnly?"识别结果来自所选本地服务":"识别结果来自所选服务";
        }
        else
        {
            language.Items.Add(new ComboBoxItem {Tag="auto",Content="服务默认"});
            language.SelectedIndex=0;
            status.Text="没有启用的文字识别服务。请在外接服务中启用一个插件。";
        }
        UpdateActions();
    }
    private void AddResult(string key,string title)
    {
        results.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
        results.RowDefinitions.Add(new RowDefinition {Height=new GridLength(1,GridUnitType.Star)});
        var heading=new TextBlock {Text=title,FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center,
            Margin=new Thickness(2,2,2,6)};
        Grid.SetRow(heading,0);results.Children.Add(heading);
        var output=new TextBox {AcceptsReturn=true,TextWrapping=TextWrapping.Wrap,IsReadOnly=true,MinHeight=48,
            VerticalScrollBarVisibility=ScrollBarVisibility.Auto,VerticalAlignment=VerticalAlignment.Stretch};
        output.Text=recognitionResults.GetValueOrDefault(key,"");
        Grid.SetRow(output,1);results.Children.Add(output);serviceOutputs[key]=output;
    }
    private void UpdateActions()
    {
        retry.IsEnabled=pending==null && serviceSelector.SelectedItem is PluginInstance {Enabled:true,Kind:"recognize"};
        translate.IsEnabled=copyText.IsEnabled=pending==null && !string.IsNullOrWhiteSpace(CombinedResults());
    }
    private string CombinedResults()=>string.Join(Environment.NewLine+Environment.NewLine,
        serviceOutputs.Values.Select(output=>output.Text.Trim()).Where(value=>!string.IsNullOrWhiteSpace(value)));
    private async Task Identify()
    {
        if(pending!=null)return;
        if(serviceSelector.SelectedItem is not PluginInstance selected || !selected.Enabled || selected.Kind!="recognize")
        {status.Text="没有启用的文字识别服务。请在外接服务中启用一个插件。";return;}
        using var cancel=new CancellationTokenSource();pending=cancel;
        language.IsEnabled=false;serviceSelector.IsEnabled=false;retry.IsEnabled=false;UpdateActions();
        try
        {
            var current=settings();
            if(!selected.LocalOnly && MessageBox.Show(this,"将选区图片发送给已启用的远程 OCR 插件，继续？","文字识别",MessageBoxButton.YesNo)!=MessageBoxResult.Yes)
            {
                status.Text="已取消远程服务";return;
            }
            if(!serviceOutputs.TryGetValue(selected.Key,out var output))return;
            try
            {
                output.Text="识别中…";
                using var stream=new MemoryStream();var encoder=new PngBitmapEncoder();encoder.Frames.Add(BitmapFrame.Create(image));encoder.Save(stream);
                var lang=(string)((ComboBoxItem)language.SelectedItem).Tag;
                output.Text=await PotRuntime.InvokeAsync(selected,Convert.ToBase64String(stream.ToArray()),lang,"",current,cancel.Token);
                status.Text="识别完成";
            }
            catch(Exception ex){output.Text="识别失败："+ex.Message;status.Text="识别失败";}
            recognitionResults[selected.Key]=output.Text;
        }
        catch(OperationCanceledException){status.Text="识别已取消或超时";}
        catch(Exception ex){status.Text="识别失败："+ex.Message;}
        finally
        {
            pending=null;language.IsEnabled=true;serviceSelector.IsEnabled=true;UpdateActions();
        }
    }
}
