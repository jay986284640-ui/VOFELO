using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Threading;
using Microsoft.Win32;

namespace VOFELO;

internal sealed partial class PluginServicesPage : DockPanel
{
    private readonly PluginCatalog catalog;
    private readonly Func<Settings> currentSettings;
    private readonly StackPanel rows=new();
    private readonly TextBlock status=new() {TextWrapping=TextWrapping.Wrap};
    private readonly Dictionary<string,Button> categories=new();
    private readonly Canvas dragOverlayCanvas=new() {IsHitTestVisible=false,ClipToBounds=false};
    private string kind="translate";
    private Window Owner=>Window.GetWindow(this);


    internal PluginServicesPage(PluginCatalog catalog, Func<Settings> currentSettings)
    {
        this.catalog=catalog;this.currentSettings=currentSettings;Margin=new Thickness(8);
        var tabs=new WrapPanel {Orientation=Orientation.Horizontal};
        tabs.HorizontalAlignment=HorizontalAlignment.Center;
        tabs.Margin=new Thickness(0,0,0,12);
        SetDock(tabs,Dock.Top);Children.Add(tabs);
        foreach(var (id,title) in new[]{("translate",UiText.Get("翻译")),("recognize",UiText.Get("文字识别")),("tts",UiText.Get("语音合成")),("collection",UiText.Get("单词本"))})
        {
            var tab=new Button {Content=title,Padding=new Thickness(14,6,14,6),Margin=new Thickness(1)};
            AutomationProperties.SetName(tab,title);categories.Add(id,tab);tabs.Children.Add(tab);tab.Click+=(_,_)=>SelectCategory(id);
        }
        var card=new DockPanel {Margin=new Thickness(12)};
        var body=new Grid();
        body.Children.Add(new Border {Background=Palette.Card,CornerRadius=new CornerRadius(10),Child=card});
        Panel.SetZIndex(dragOverlayCanvas,1);body.Children.Add(dragOverlayCanvas);Children.Add(body);
        var add=Icons.Button("添加插件");add.Content=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,
            Children={Icons.Glyph("plug_connected",18),new TextBlock {Text=UiText.Get("添加插件"),Margin=new Thickness(7,0,0,0),VerticalAlignment=VerticalAlignment.Center}}};
        add.ToolTip=UiText.Get("导入插件；选择已安装插件的新版本时会替换旧版本并保留配置");add.HorizontalAlignment=HorizontalAlignment.Stretch;
        add.Click+=(_,_)=>Run(Install);SetDock(add,Dock.Bottom);card.Children.Add(add);
        SetDock(status,Dock.Bottom);card.Children.Add(status);
        pluginViewport.Content = rows;
        card.Children.Add(pluginViewport);
        Focusable = true;
        Unloaded += (_, _) => EndRowDrag();
        SelectCategory(kind);
    }
    internal void SelectCategory(string category)
    {
        kind=category;
        foreach(var (id,button) in categories)Selector.SetIsSelected(button,id==kind);
        Refresh();
    }
    private void Run(Action action)
    {
        try {action();Refresh();} catch(Exception ex){status.Text=ex.Message;}
    }
    private void Refresh()
    {
        EndRowDrag();
        var oldPositions=new Dictionary<PluginInstance,double>();
        foreach(var card in rows.Children.OfType<Border>())
            if(card.Tag is PluginInstance previous)
                oldPositions[previous]=card.TransformToAncestor(rows).Transform(new Point(0,0)).Y;
        rows.Children.Clear();status.Text=string.Join(Environment.NewLine,catalog.LoadErrors);
        foreach(var item in catalog.Services.Where(s=>s.Kind==kind))
        {
            item.CheckPackage(out var error);
            AddRow(item, item.Name, error);
        }
        if(oldPositions.Count==0 || !IsLoaded)return;
        Dispatcher.BeginInvoke(DispatcherPriority.Loaded,new Action(()=>
        {
            rows.UpdateLayout();
            foreach(var card in rows.Children.OfType<Border>())
            {
                if(card.Tag is not PluginInstance current || !oldPositions.TryGetValue(current,out var oldY))continue;
                var newY=card.TransformToAncestor(rows).Transform(new Point(0,0)).Y;
                var offset=oldY-newY;
                if(Math.Abs(offset)<1)continue;
                var move=new TranslateTransform(0,offset);card.RenderTransform=move;
                var animation=new DoubleAnimation(offset,0,new Duration(TimeSpan.FromMilliseconds(190)))
                {EasingFunction=new CubicEase {EasingMode=EasingMode.EaseOut},FillBehavior=FillBehavior.HoldEnd};
                animation.Completed+=(_,_)=>{move.BeginAnimation(TranslateTransform.YProperty,null);move.Y=0;};
                move.BeginAnimation(TranslateTransform.YProperty,animation);
            }
        }));
    }
    private void AddRow(PluginInstance? item,string label,string? error)
    {
        var row=new DockPanel {LastChildFill=true,Margin=new Thickness(9,4,9,4)};
        var rowCard=new Border {Child=row,Tag=item,Background=Palette.Field,CornerRadius=new CornerRadius(6),MinHeight=52,Margin=new Thickness(0,0,0,7)};
        rows.Children.Add(rowCard);
        var actions=new StackPanel {Orientation=Orientation.Horizontal,VerticalAlignment=VerticalAlignment.Center};
        SetDock(actions,Dock.Right);row.Children.Add(actions);
        void ActionButton(string title,string icon,Action action,bool active=true)
        {
            var button=Icons.Button(title,true);button.Content=Icons.Glyph(icon,16);
            button.IsEnabled=active;button.MinWidth=28;button.Padding=new Thickness(5);button.Margin=new Thickness(2);
            button.Click+=(_,_)=>Run(action);actions.Children.Add(button);
        }
        if(item!=null)
        {
            var toggle=new Button {Content=new Border {Width=32,Height=18,CornerRadius=new CornerRadius(9),Background=item.Enabled?Palette.Accent:Palette.Grip,
                Child=new Border {Width=12,Height=12,Margin=new Thickness(3),CornerRadius=new CornerRadius(6),Background=item.Enabled?Palette.OnAccent:Palette.Card,
                    HorizontalAlignment=item.Enabled?HorizontalAlignment.Right:HorizontalAlignment.Left}},ToolTip=item.Enabled?UiText.Get("禁用"):UiText.Get("启用"),
                Padding=new Thickness(2),Margin=new Thickness(2)};
            AutomationProperties.SetName(toggle,(item.Enabled?UiText.Get("禁用 "):UiText.Get("启用 "))+label);
            toggle.Click+=(_,_)=>Run(()=>{item.Enabled=!item.Enabled;catalog.Save();});actions.Children.Add(toggle);
        }
        if(item!=null)ActionButton(UiText.Get("配置插件 ")+label,"settings",()=>Edit(item),error == null);
        if(item!=null)
        {
            var peers=catalog.Services.Where(s=>s.Kind==kind).ToList();int index=peers.IndexOf(item);
            void Move(int step)
            {
                int targetCategory=index+step;if(targetCategory<0 || targetCategory>=peers.Count)return;
                var target=peers[targetCategory];catalog.Services.Remove(item);
                int targetIndex=catalog.Services.IndexOf(target)+(step>0?1:0);catalog.Services.Insert(targetIndex,item);catalog.Save();
            }
            void MoveButton(string tooltip,string icon,int step,bool enabled)
            {
                var button=Icons.Button(tooltip,true);button.Content=Icons.Glyph(icon,16);button.IsEnabled=enabled;
                button.MinWidth=28;button.Padding=new Thickness(5);button.Margin=new Thickness(2);
                button.Click+=(_,_)=>Run(()=>Move(step));actions.Children.Add(button);
            }
            MoveButton(UiText.Get("上移"),"arrow_upload",-1,index>0);MoveButton(UiText.Get("下移"),"arrow_download",1,index<peers.Count-1);

            rowCard.PreviewMouseLeftButtonDown += BeginRowDrag;
        }
        if(item!=null)ActionButton(UiText.Get("删除 ")+label,"delete",()=>{
            catalog.Services.Remove(item);catalog.Save();
        });
        var glyph=new ContentControl {Content=Icons.Glyph(kind switch {"tts"=>"speaker_2","translate"=>"translate","collection"=>"grid",_=>"scan_text"},19),
            Foreground=Palette.AccentText,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(4,0,7,0)};
        row.Children.Add(glyph);
        if (error != null)
        {
            var warning = new TextBlock { Text="⚠", Foreground=Palette.Danger, VerticalAlignment=VerticalAlignment.Center,
                ToolTip=new TextBlock { Text=error, TextWrapping=TextWrapping.Wrap, MaxWidth=360 } };
            AutomationProperties.SetName(warning, error);
            row.Children.Add(warning);
        }
        row.Children.Add(new TextBlock {Text=label,TextTrimming=TextTrimming.CharacterEllipsis,ToolTip=label,VerticalAlignment=VerticalAlignment.Center,
            FontWeight=FontWeights.SemiBold,Opacity=item?.Enabled==false?0.55:1});
    }
    private static bool HasButtonAncestor(DependencyObject? source)
    {
        while(source!=null)
        {
            if(source is Button)return true;
            if(source is not Visual)return false;
            source=VisualTreeHelper.GetParent(source);
        }
        return false;
    }
    private void Install()
    {
        var file=new OpenFileDialog {Filter=UiText.Get("Pot 插件 (*.potext)|*.potext")};
        if(file.ShowDialog(Owner)!=true)return;
        SelectCategory(catalog.Install(file.FileName).Kind);
    }
    private void Edit(PluginInstance item) => CreatePluginDialog(item).ShowDialog();

    internal Window CreatePluginDialog(PluginInstance item)
    {
        string heading=UiText.Get("配置插件 · ")+item.Name;
        var dialog=new Window {FlowDirection=FlowDirection,Title=heading,Owner=Owner,
            WindowStartupLocation=WindowStartupLocation.CenterOwner,Width=620,Height=600,MinWidth=540,MinHeight=440,
            WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.NoResize,AllowsTransparency=true,Background=Brushes.Transparent,ShowInTaskbar=false};
        var shell=new Border {Background=Palette.Canvas,BorderBrush=Palette.Line,
            BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(10),Padding=new Thickness(10)};
        dialog.Content=shell;
        var layout=new Grid();layout.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
        layout.RowDefinitions.Add(new RowDefinition {Height=new GridLength(1,GridUnitType.Star)});
        layout.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});shell.Child=layout;
        var titleBar=new DockPanel {Margin=new Thickness(6,2,2,6),LastChildFill=true};
        var close=Icons.Button("关闭",true);close.Content=Icons.Glyph("dismiss",18);close.Padding=new Thickness(7);close.Click+=(_,_)=>dialog.Close();
        SetDock(close,Dock.Right);titleBar.Children.Add(close);
        titleBar.Children.Add(new TextBlock {Text=heading,TextWrapping=TextWrapping.Wrap,FontSize=17,FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(8,0,8,0)});
        titleBar.MouseLeftButtonDown+=(_,e)=>{if(e.ButtonState==MouseButtonState.Pressed && e.OriginalSource is not Button)dialog.DragMove();};
        Grid.SetRow(titleBar,0);layout.Children.Add(titleBar);
        var contentLayout = new StackPanel { Margin = new Thickness(4,8,4,4) };
        var fields = new StackPanel { Margin = new Thickness(12) };
        var pluginFields = new StackPanel { Margin = new Thickness(12) };
        fields.Children.Add(new TextBlock {Text=UiText.Get("常规设置"),FontSize=15,FontWeight=FontWeights.SemiBold,Margin=new Thickness(0,0,0,8)});
        pluginFields.Children.Add(new TextBlock {Text=UiText.Get("插件配置"),FontSize=15,FontWeight=FontWeights.SemiBold,Margin=new Thickness(0,0,0,8)});
        pluginFields.Children.Add(new TextBlock {Text=UiText.Get("配置项由插件声明，保存后会加密存储，并在运行时传给插件。"),TextWrapping=TextWrapping.Wrap,Opacity=0.7,Margin=new Thickness(0,0,0,10)});
        contentLayout.Children.Add(new Border { Background=Palette.Card,BorderBrush=Palette.Line,BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(8),Margin=new Thickness(0,0,0,8),Child=fields });
        contentLayout.Children.Add(new Border { Background=Palette.Card,BorderBrush=Palette.Line,BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(8),Child=pluginFields });
        var viewport = new ScrollViewer
        {
            Content = contentLayout, VerticalScrollBarVisibility = ScrollBarVisibility.Auto,
            HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled
        };
        Grid.SetRow(viewport,1);layout.Children.Add(viewport);
        var footer=new DockPanel {Margin=new Thickness(4,8,4,2)};
        var local=new CheckBox {Content=new TextBlock { Text=UiText.Get("禁止此插件发起网络请求"), TextWrapping=TextWrapping.Wrap, Margin=new Thickness(0) },IsChecked=item.LocalOnly,MinHeight=32,Padding=new Thickness(0),VerticalAlignment=VerticalAlignment.Center,VerticalContentAlignment=VerticalAlignment.Center,Margin=new Thickness(8,0,0,0)};
        AutomationProperties.SetName(local,UiText.Get("禁止此插件发起网络请求"));
        var footerButtons=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right};
        Action commit=()=>{};
        var save=Icons.Button("保存配置");var cancel=Icons.Button("取消");
        save.Click+=(_,_)=>{try{commit();dialog.DialogResult=true;}catch(Exception ex){MessageBox.Show(dialog,ex.Message,UiText.Get("保存失败"));}};
        cancel.Click+=(_,_)=>dialog.DialogResult=false;footerButtons.Children.Add(cancel);footerButtons.Children.Add(save);
        SetDock(footerButtons,Dock.Right);footer.Children.Add(footerButtons);
        footer.Children.Add(local);
        Grid.SetRow(footer,2);layout.Children.Add(footer);
        dialog.KeyDown+=(_,e)=>{if(e.Key==Key.Escape){dialog.DialogResult=false;e.Handled=true;}};
        void AddField(string title, Control input)
        {
            var row = new Grid { Margin = new Thickness(0, 4, 0, 4) };
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(160) });
            row.ColumnDefinitions.Add(new ColumnDefinition());
            row.Children.Add(new TextBlock
            {
                Text = title, TextWrapping = TextWrapping.Wrap,
                VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 4, 12, 4)
            });
            input.MinHeight = 38;
            input.Margin = new Thickness(0);
            input.Padding = new Thickness(10, 5, input is ComboBox ? 30 : 10, 5);
            input.VerticalAlignment = VerticalAlignment.Center;
            input.VerticalContentAlignment = VerticalAlignment.Center;
            Grid.SetColumn(input, 1);
            row.Children.Add(input);
            fields.Children.Add(row);
        }
        Func<string> Field(string title,string value,bool secret=false)
        {
            if (secret)
            {
                var password = new PasswordBox { Password = value };
                AddField(title, password);
                return () => password.Password;
            }
            var text = new TextBox { Text = value, TextWrapping = TextWrapping.Wrap,
                MaxLines = 4, VerticalScrollBarVisibility = ScrollBarVisibility.Auto };
            AddField(title, text);
            return () => text.Text;
        }
        var package=item.Package();
        Dictionary<string,string> config;
        try
        {
            config=string.IsNullOrWhiteSpace(item.ProtectedConfig)?new():
                JsonSerializer.Deserialize<Dictionary<string,string>>(WindowsSecrets.Unprotect(item.ProtectedConfig))??new();
        }
        catch(Exception ex) when(ex is System.Security.Cryptography.CryptographicException or JsonException or FormatException)
        {throw new InvalidOperationException(UiText.Get("插件配置无法读取，请重新填写配置项。"),ex);}
        var name=Field(UiText.Get("VOFELO 中显示的名称"),item.Name);
        var values=new Dictionary<string,Func<string>>();
        fields = pluginFields;
        foreach(var field in package.Needs)
        {
            string value=config.TryGetValue(field.Key,out var configured)?configured:
                field.Default is { } defaultValue?(defaultValue.ValueKind==JsonValueKind.String?defaultValue.GetString()??"":defaultValue.ToString()):"";
            string display=string.IsNullOrWhiteSpace(field.Display)?field.Key:field.Display;
            if(package.Kind=="collection" && field.Type=="dynamic-select")
            {
                var picker=DynamicChoice(item,field.Key,display,value,()=>
                {
                    var draft=new Dictionary<string,string>(config);
                    foreach(var pair in values)draft[pair.Key]=pair.Value();
                    return (draft, local.IsChecked==true);
                });
                picker.ContentTemplate=(DataTemplate)FindResource("PluginChoiceText");
                AddField(display, picker);
                values[field.Key]=()=>(string)picker.Tag;
            }
            else if(string.Equals(field.Type,"select",StringComparison.OrdinalIgnoreCase) && field.Options!=null)
            {
                var choices=field.Options.Select(option=>new KeyValuePair<string,string>(option.Key,
                    option.Value.ValueKind==JsonValueKind.String?option.Value.GetString()??option.Key:option.Value.ToString())).ToList();
                var picker=new ComboBox {ItemsSource=choices,ItemTemplate=(DataTemplate)FindResource("PluginOptionText"),SelectedValuePath="Key",SelectedValue=value};
                if(picker.SelectedIndex<0 && choices.Count>0)picker.SelectedIndex=0;
                AddField(display, picker);
                values[field.Key]=()=>picker.SelectedValue as string??"";
            }
            else
            {
                bool secret=new[]{"key","secret","token","password"}.Any(k=>field.Key.Contains(k,StringComparison.OrdinalIgnoreCase) || display.Contains(k,StringComparison.OrdinalIgnoreCase)) ||
                    new[]{"password","secret"}.Contains(field.Type,StringComparer.OrdinalIgnoreCase);
                values[field.Key]=Field(display,value,secret);
            }
        }
        if(package.Needs.Count==0)fields.Children.Add(new TextBlock {Text=UiText.Get("此插件没有声明额外配置项。"),Opacity=0.7,Margin=new Thickness(0,6,0,0)});
        commit=()=>{
            foreach(var value in values)config[value.Key]=value.Value();
            item.ProtectedConfig=WindowsSecrets.Protect(JsonSerializer.Serialize(config));
            item.Name=string.IsNullOrWhiteSpace(name())?package.Display:name().Trim();item.LocalOnly=local.IsChecked==true;catalog.Save();};
        WindowLayout.Track(dialog);
        return dialog;
    }

}
