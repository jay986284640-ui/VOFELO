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

namespace VOFELO;

internal sealed class OcrWindow : Window
{
    private readonly BitmapSource image;
    private readonly Func<Settings> settings;
    private readonly PluginCatalog catalog;
    private readonly ComboBox language=new();
    private readonly StackPanel results=new();
    private readonly ScrollViewer resultScroll=new() { VerticalScrollBarVisibility=ScrollBarVisibility.Auto };
    private readonly Dictionary<string,TextBox> serviceOutputs=new();
    private readonly TextBox text=new() {AcceptsReturn=true,TextWrapping=TextWrapping.Wrap,
        VerticalScrollBarVisibility=ScrollBarVisibility.Auto,FontSize=17,BorderThickness=new Thickness(0)};
    private readonly TextBlock status=new() {TextWrapping=TextWrapping.Wrap};
    private readonly Button retry=Icons.Button("重新识别");
    private readonly Button translate=Icons.Button("翻译");
    private readonly Button copyText=Icons.Button("复制文本",true);
    private readonly Button config=Icons.Button("服务设置",true);
    private CancellationTokenSource? pending;
    private string original="";
    internal OcrWindow(BitmapSource source,Func<Settings> currentSettings,PluginCatalog catalog,Action configure,Action<string> translateText)
    {
        image=source;settings=currentSettings;this.catalog=catalog;
        Title="文字识别";Width=800;Height=420;MinWidth=630;MinHeight=310;
        var monitor=CaptureData.Items.TryGetValue(source,out var capture)
            ? System.Windows.Forms.Screen.FromRectangle(new System.Drawing.Rectangle(capture.ScreenX+capture.X,capture.ScreenY+capture.Y,capture.Width,capture.Height))
            : System.Windows.Forms.Screen.FromPoint(System.Windows.Forms.Cursor.Position);
        var work=monitor.WorkingArea;
        double scale=CaptureWindow.GetDpi(monitor)/96d;
        Left=(work.Left+Math.Max(0,(work.Width-Width*scale)/2))/scale;
        Top=(work.Top+Math.Max(0,(work.Height-Height*scale)/2))/scale;
        var root=new DockPanel {Margin=new Thickness(8)};Content=root;
        var controls=new DockPanel();DockPanel.SetDock(controls,Dock.Bottom);root.Children.Add(controls);
        var selectors=new StackPanel {Orientation=Orientation.Horizontal};DockPanel.SetDock(selectors,Dock.Left);controls.Children.Add(selectors);
        language.MinWidth=95;language.ToolTip="识别语言";
        selectors.Children.Add(language);
        var actions=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right};controls.Children.Add(actions);
        actions.Children.Add(config);actions.Children.Add(retry);actions.Children.Add(translate);
        bool refreshAfterSettings=false;
        config.Click+=(_,_)=>{refreshAfterSettings=true;configure();};
        Activated+=(_,_)=>{if(refreshAfterSettings){refreshAfterSettings=false;Refresh();}};
        retry.Click+=async (_,_)=>await Identify();
        translate.Click+=(_,_)=>translateText(text.Text);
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
        var copy=Icons.Button("复制图片",true);leftTools.Children.Add(copy);copy.Click+=(_,_)=>Clipboard.SetImage(image);
        var pin=Icons.Button("置顶",true);leftTools.Children.Add(pin);pin.Click+=(_,_)=>{Topmost=!Topmost;System.Windows.Controls.Primitives.Selector.SetIsSelected(pin,Topmost);};
        left.Children.Add(new Image {Source=image,Stretch=Stretch.Uniform});
        var rightTools=Tools(right);
        rightTools.Children.Add(copyText);copyText.Click+=(_,_)=>Clipboard.SetText(text.Text);
        var merge=Icons.Button("合并换行",true);merge.Content=Icons.Glyph("edit");rightTools.Children.Add(merge);
        merge.Click+=(_,_)=>text.Text=string.Join(" ",text.Text.Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries|StringSplitOptions.TrimEntries));
        var restore=Icons.Button("恢复原文",true);rightTools.Children.Add(restore);restore.Click+=(_,_)=>text.Text=original;
        var outputGrid=new Grid();outputGrid.RowDefinitions.Add(new RowDefinition {Height=new GridLength(1,GridUnitType.Star)});
        outputGrid.RowDefinitions.Add(new RowDefinition {Height=new GridLength(1,GridUnitType.Star)});
        Grid.SetRow(text,0);outputGrid.Children.Add(text);
        resultScroll.Content=results;Grid.SetRow(resultScroll,1);outputGrid.Children.Add(resultScroll);
        right.Children.Add(outputGrid);text.TextChanged+=(_,_)=>UpdateActions();
        Loaded+=async (_,_)=>{Refresh();await Identify();};
        Closed+=(_,_)=>pending?.Cancel();
    }

    private void Refresh()
    {
        results.Children.Clear();serviceOutputs.Clear();
        language.Items.Clear();
        var enabled=catalog.Services.Where(s=>s.Enabled && s.Kind=="recognize").ToList();
        var packages=enabled.Select(s=>s.Package()).ToList();
        foreach(var package in packages)
            foreach(var pair in package.Language)
                if(!language.Items.OfType<ComboBoxItem>().Any(x=>(string)x.Tag==pair.Key))
                    language.Items.Add(new ComboBoxItem {Tag=pair.Key,Content=pair.Key switch {
                        "auto"=>package.Id==PotPackage.PaddleId?"中文模型":"自动",
                        "zh_cn"=>"简体中文","zh_tw"=>"繁体中文","en"=>"英语","ja"=>"日语","ko"=>"韩语",_=>pair.Value }});
        if(language.Items.Count==0)language.Items.Add(new ComboBoxItem {Tag="auto",Content="服务默认"});
        language.SelectedIndex=0;
        foreach(var plugin in enabled)AddResult(plugin.Key,plugin.Name);
        if(results.Children.Count==0)status.Text="没有启用的文字识别服务。请在外接服务中启用一个插件。";
        else status.Text="将依次调用所有已启用的文字识别服务";
        UpdateActions();
    }
    private void AddResult(string key,string title)
    {
        var panel=new DockPanel {Margin=new Thickness(0,3,0,8)};
        var heading=new TextBlock {Text=title,FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center};
        DockPanel.SetDock(heading,Dock.Top);panel.Children.Add(heading);
        var output=new TextBox {AcceptsReturn=true,TextWrapping=TextWrapping.Wrap,IsReadOnly=true,MinHeight=48,MaxHeight=110,
            VerticalScrollBarVisibility=ScrollBarVisibility.Auto};
        panel.Children.Add(output);
        results.Children.Add(panel);serviceOutputs[key]=output;
    }
    private void UpdateActions()
    {
        retry.IsEnabled=pending==null && catalog.Services.Any(s=>s.Enabled && s.Kind=="recognize");
        config.IsEnabled=pending==null;
        translate.IsEnabled=copyText.IsEnabled=!string.IsNullOrWhiteSpace(text.Text);
    }
    private async Task Identify()
    {
        if(pending!=null)return;
        if(!catalog.Services.Any(s=>s.Enabled && s.Kind=="recognize"))
        {status.Text="没有启用的文字识别服务。请在外接服务中启用一个插件。";return;}
        if(text.Text!=original && MessageBox.Show(this,"重新识别将替换已编辑的文本，继续？","文字识别",MessageBoxButton.YesNo)!=MessageBoxResult.Yes)return;
        using var cancel=new CancellationTokenSource();pending=cancel;
        language.IsEnabled=false;text.IsReadOnly=true;retry.IsEnabled=false;UpdateActions();
        try
        {
            var current=settings();
            bool remote=catalog.Services.Any(s=>s.Enabled && s.Kind=="recognize" && !s.LocalOnly);
            if(remote && MessageBox.Show(this,"将选区图片发送给已启用的远程 OCR 插件，继续？","文字识别",MessageBoxButton.YesNo)!=MessageBoxResult.Yes)
            {status.Text="已取消远程服务";remote=false;}
            foreach(var selected in catalog.Services.Where(s=>s.Enabled && s.Kind=="recognize"))
            {
                if(!selected.LocalOnly && !remote)continue;
                if(!serviceOutputs.TryGetValue(selected.Key,out var output))continue;
                try
                {
                    output.Text="识别中…";
                    using var stream=new MemoryStream();var encoder=new PngBitmapEncoder();encoder.Frames.Add(BitmapFrame.Create(image));encoder.Save(stream);
                    var lang=(string)((ComboBoxItem)language.SelectedItem).Tag;
                    output.Text=await PotRuntime.InvokeAsync(selected,Convert.ToBase64String(stream.ToArray()),lang,"",current,cancel.Token);
                }
                catch(Exception ex){output.Text="识别失败："+ex.Message;}
            }
            status.Text=remote?"已完成所有已启用服务的识别":"已跳过远程服务";
        }
        catch(OperationCanceledException){status.Text="识别已取消或超时";}
        catch(Exception ex){status.Text="识别失败："+ex.Message;}
        finally
        {
            var combined=string.Join(Environment.NewLine+Environment.NewLine,serviceOutputs.Values.Where(x=>!string.IsNullOrWhiteSpace(x.Text)).Select(x=>x.Text.Trim()));
            if(combined.Length>0){text.Text=combined;original=combined;}
            pending=null;text.IsReadOnly=false;language.IsEnabled=true;UpdateActions();
        }
    }
}
