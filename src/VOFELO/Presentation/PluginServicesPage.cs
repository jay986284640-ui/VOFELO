using System;
using System.Collections.Generic;
using System.IO;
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
    private static SolidColorBrush Gray(byte value)=>new(Color.FromRgb(value,value,value));

    internal PluginServicesPage(PluginCatalog catalog, Func<Settings> currentSettings)
    {
        this.catalog=catalog;this.currentSettings=currentSettings;Margin=new Thickness(8);
        var tabs=new StackPanel {Orientation=Orientation.Horizontal};
        tabs.HorizontalAlignment=HorizontalAlignment.Center;
        tabs.Margin=new Thickness(0,0,0,12);
        SetDock(tabs,Dock.Top);Children.Add(tabs);
        foreach(var (id,title) in new[]{("translate","翻译"),("recognize","文字识别"),("tts","语音合成"),("collection","单词本")})
        {
            var tab=new Button {Content=title,Padding=new Thickness(14,6,14,6),Margin=new Thickness(1)};
            AutomationProperties.SetName(tab,title);categories.Add(id,tab);tabs.Children.Add(tab);tab.Click+=(_,_)=>SelectCategory(id);
        }
        var card=new DockPanel {Margin=new Thickness(12)};
        var body=new Grid();
        body.Children.Add(new Border {Background=Gray(42),CornerRadius=new CornerRadius(10),Child=card});
        Panel.SetZIndex(dragOverlayCanvas,1);body.Children.Add(dragOverlayCanvas);Children.Add(body);
        var add=Icons.Button("添加插件");add.Content=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,
            Children={Icons.Glyph("plug_connected",18),new TextBlock {Text="添加插件",Margin=new Thickness(7,0,0,0),VerticalAlignment=VerticalAlignment.Center}}};
        add.ToolTip="导入插件；选择已安装插件的新版本时会替换旧版本并保留配置";add.HorizontalAlignment=HorizontalAlignment.Stretch;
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
        foreach(var item in catalog.Services.Where(s=>s.Kind==kind))AddRow(item,item.Name);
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
    private void AddRow(PluginInstance? item,string label)
    {
        var row=new DockPanel {LastChildFill=true,Margin=new Thickness(9,4,9,4)};
        var rowCard=new Border {Child=row,Tag=item,Background=Gray(51),CornerRadius=new CornerRadius(6),MinHeight=52,Margin=new Thickness(0,0,0,7)};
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
            var toggle=new Button {Content=new Border {Width=32,Height=18,CornerRadius=new CornerRadius(9),Background=item.Enabled?Brushes.Teal:Gray(79),
                Child=new Border {Width=12,Height=12,Margin=new Thickness(3),CornerRadius=new CornerRadius(6),Background=Brushes.White,
                    HorizontalAlignment=item.Enabled?HorizontalAlignment.Right:HorizontalAlignment.Left}},ToolTip=item.Enabled?"禁用":"启用",
                Padding=new Thickness(2),Margin=new Thickness(2)};
            AutomationProperties.SetName(toggle,(item.Enabled?"禁用 ":"启用 ")+label);
            toggle.Click+=(_,_)=>Run(()=>{item.Enabled=!item.Enabled;catalog.Save();});actions.Children.Add(toggle);
        }
        if(item!=null)ActionButton("配置插件 "+label,"settings",()=>Edit(item));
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
            MoveButton("上移","arrow_upload",-1,index>0);MoveButton("下移","arrow_download",1,index<peers.Count-1);

            rowCard.PreviewMouseLeftButtonDown += BeginRowDrag;
        }
        if(item!=null)ActionButton("删除 "+label,"delete",()=>{
            catalog.Services.Remove(item);catalog.Save();
        });
        var glyph=new ContentControl {Content=Icons.Glyph(kind switch {"tts"=>"speaker_2","translate"=>"translate","collection"=>"grid",_=>"scan_text"},19),
            Foreground=Brushes.Turquoise,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(4,0,7,0)};
        row.Children.Add(glyph);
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
        var file=new OpenFileDialog {Filter="Pot 插件 (*.potext)|*.potext"};
        if(file.ShowDialog(Owner)!=true)return;
        var package=PotPackage.Install(file.FileName);
        var directory=System.IO.Path.GetRelativePath(System.IO.Path.Combine(Storage.Root,"plugins"),package.DirectoryPath);
        var matches=catalog.Services.Where(service=>
        {
            try{return service.Package().Id==package.Id;}
            catch(Exception ex) when(ex is IOException or InvalidDataException or System.Text.Json.JsonException){return false;}
        }).ToList();
        if(matches.Any(service=>service.Kind!=package.Kind))throw new InvalidOperationException("同一插件 ID 的服务类型不一致");
        var oldDirectories=matches.ToDictionary(service=>service,service=>service.Directory);
        PluginInstance? added=null;
        if(matches.Count==0)added=catalog.Add(package);
        else foreach(var service in matches)service.Directory=directory;
        try{catalog.Save();}
        catch
        {
            if(added!=null)catalog.Services.Remove(added);
            else foreach(var pair in oldDirectories)pair.Key.Directory=pair.Value;
            throw;
        }
        PotPackage.PruneInstalledVersions(package.Id,package.DirectoryPath);
        SelectCategory(package.Kind);
    }
    private void Edit(PluginInstance item)
    {
        var dialog=new Window {Title=item==null?"编辑服务":"配置插件 · "+item.Name,Owner=Owner,
            WindowStartupLocation=WindowStartupLocation.CenterOwner,Width=620,Height=600,MinWidth=540,MinHeight=440,
            WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.NoResize,AllowsTransparency=true,Background=Brushes.Transparent,ShowInTaskbar=false};
        var shell=new Border {Background=new SolidColorBrush(Color.FromRgb(32,32,32)),BorderBrush=new SolidColorBrush(Color.FromRgb(73,73,73)),
            BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(10),Padding=new Thickness(10)};
        dialog.Content=shell;
        var layout=new Grid();layout.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
        layout.RowDefinitions.Add(new RowDefinition {Height=new GridLength(1,GridUnitType.Star)});
        layout.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});shell.Child=layout;
        string heading=item==null?"服务配置":"配置插件 · "+item.Name;
        var titleBar=new DockPanel {Margin=new Thickness(6,2,2,6),LastChildFill=true};
        var close=Icons.Button("关闭",true);close.Content=Icons.Glyph("dismiss",18);close.Padding=new Thickness(7);close.Click+=(_,_)=>dialog.Close();
        SetDock(close,Dock.Right);titleBar.Children.Add(close);
        titleBar.Children.Add(new TextBlock {Text=heading,FontSize=17,FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(8,0,8,0)});
        titleBar.MouseLeftButtonDown+=(_,e)=>{if(e.ButtonState==MouseButtonState.Pressed && e.OriginalSource is not Button)dialog.DragMove();};
        Grid.SetRow(titleBar,0);layout.Children.Add(titleBar);
        var contentLayout = new StackPanel { Margin = new Thickness(4,8,4,4) };
        var fields = new StackPanel { Margin = new Thickness(12) };
        var pluginFields = new StackPanel { Margin = new Thickness(12) };
        fields.Children.Add(new TextBlock {Text="常规设置",FontSize=15,FontWeight=FontWeights.SemiBold,Margin=new Thickness(0,0,0,8)});
        pluginFields.Children.Add(new TextBlock {Text="插件配置",FontSize=15,FontWeight=FontWeights.SemiBold,Margin=new Thickness(0,0,0,8)});
        pluginFields.Children.Add(new TextBlock {Text="配置项由插件声明，保存后会加密存储，并在运行时传给插件。",TextWrapping=TextWrapping.Wrap,Opacity=0.7,Margin=new Thickness(0,0,0,10)});
        contentLayout.Children.Add(new Border { Background=Gray(42),BorderBrush=Gray(58),BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(8),Margin=new Thickness(0,0,0,8),Child=fields });
        contentLayout.Children.Add(new Border { Background=Gray(42),BorderBrush=Gray(58),BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(8),Child=pluginFields });
        Grid.SetRow(contentLayout,1);layout.Children.Add(contentLayout);
        var footer=new DockPanel {LastChildFill=false,Margin=new Thickness(4,8,4,2)};
        var local=new CheckBox {Content="禁止此插件发起网络请求",IsChecked=item.LocalOnly,Height=32,Padding=new Thickness(0),VerticalAlignment=VerticalAlignment.Center,VerticalContentAlignment=VerticalAlignment.Center,Margin=new Thickness(8,0,0,0)};
        SetDock(local,Dock.Left);footer.Children.Add(local);
        var footerButtons=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right};
        Action commit=()=>{};
        var save=Icons.Button("保存配置");var cancel=Icons.Button("取消");
        save.Click+=(_,_)=>{try{commit();dialog.DialogResult=true;}catch(Exception ex){MessageBox.Show(dialog,ex.Message,"保存失败");}};
        cancel.Click+=(_,_)=>dialog.DialogResult=false;footerButtons.Children.Add(cancel);footerButtons.Children.Add(save);
        SetDock(footerButtons,Dock.Right);footer.Children.Add(footerButtons);
        Grid.SetRow(footer,2);layout.Children.Add(footer);
        dialog.KeyDown+=(_,e)=>{if(e.Key==Key.Escape){dialog.DialogResult=false;e.Handled=true;}};
        Func<string> Field(string title,string value,bool secret=false,bool multiline=false)
        {
            var label=new TextBlock {Text=title,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(0,4,12,4)};
            Control input;
            Func<string> read;
            if(secret){var box=new PasswordBox {Password=value,Margin=multiline?new Thickness(0,0,0,8):new Thickness(0),Height=multiline?68:36,VerticalContentAlignment=VerticalAlignment.Center};input=box;read=()=>box.Password;}
            else {var text=new TextBox {Text=value,AcceptsReturn=multiline,TextWrapping=TextWrapping.Wrap,Margin=multiline?new Thickness(0,0,0,8):new Thickness(0),Height=multiline?68:36,VerticalContentAlignment=VerticalAlignment.Center};input=text;read=()=>text.Text;}
            if(multiline)
            {
                fields.Children.Add(label);
                fields.Children.Add(input);
            }
            else
            {
                var row=new Grid {Height=42};
                row.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(160)});
                row.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(1,GridUnitType.Star)});
                row.Children.Add(label);Grid.SetColumn(input,1);row.Children.Add(input);fields.Children.Add(row);
            }
            return read;
        }
        var package=item.Package();
        Dictionary<string,string> config;
        try
        {
            config=string.IsNullOrWhiteSpace(item.ProtectedConfig)?new():
                JsonSerializer.Deserialize<Dictionary<string,string>>(WindowsSecrets.Unprotect(item.ProtectedConfig))??new();
        }
        catch(Exception ex) when(ex is System.Security.Cryptography.CryptographicException or JsonException or FormatException)
        {throw new InvalidOperationException("插件配置无法读取，请重新填写配置项。",ex);}
        var name=Field("VOFELO 中显示的名称",item.Name);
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
                var row=new DockPanel {Margin=new Thickness(0,2,0,2)};
                row.Children.Add(new TextBlock {Text=display,Width=148,VerticalAlignment=VerticalAlignment.Center});
                row.Children.Add(picker);fields.Children.Add(row);
                values[field.Key]=()=>(string)picker.Tag;
            }
            else if(string.Equals(field.Type,"select",StringComparison.OrdinalIgnoreCase) && field.Options!=null)
            {
                var choices=field.Options.Select(option=>new KeyValuePair<string,string>(option.Key,
                    option.Value.ValueKind==JsonValueKind.String?option.Value.GetString()??option.Key:option.Value.ToString())).ToList();
                var picker=new ComboBox {ItemsSource=choices,DisplayMemberPath="Value",SelectedValuePath="Key",SelectedValue=value,Height=52,Margin=new Thickness(0),Padding=new Thickness(4,0,30,0),VerticalContentAlignment=VerticalAlignment.Center};
                if(picker.SelectedIndex<0 && choices.Count>0)picker.SelectedIndex=0;
                var row=new Grid {Height=54};
                row.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(160)});
                row.ColumnDefinitions.Add(new ColumnDefinition {Width=new GridLength(1,GridUnitType.Star)});
                row.Children.Add(new TextBlock {Text=display,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(0,4,12,4)});
                Grid.SetColumn(picker,1);row.Children.Add(picker);fields.Children.Add(row);
                values[field.Key]=()=>picker.SelectedValue as string??"";
            }
            else
            {
                bool secret=new[]{"key","secret","token","password"}.Any(k=>field.Key.Contains(k,StringComparison.OrdinalIgnoreCase) || display.Contains(k,StringComparison.OrdinalIgnoreCase)) ||
                    new[]{"password","secret"}.Contains(field.Type,StringComparer.OrdinalIgnoreCase);
                values[field.Key]=Field(display,value,secret);
            }
        }
        if(package.Needs.Count==0)fields.Children.Add(new TextBlock {Text="此插件没有声明额外配置项。",Opacity=0.7,Margin=new Thickness(0,6,0,0)});
        commit=()=>{
            foreach(var value in values)config[value.Key]=value.Value();
            item.ProtectedConfig=WindowsSecrets.Protect(JsonSerializer.Serialize(config));
            item.Name=string.IsNullOrWhiteSpace(name())?package.Display:name().Trim();item.LocalOnly=local.IsChecked==true;catalog.Save();};
        dialog.ShowDialog();
    }

}
