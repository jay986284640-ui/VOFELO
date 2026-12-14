using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Shapes;
namespace VOFELO;
internal static class Icons
{
    internal static string? Name(string label)
    {
        if(label=="裁剪")return "crop";
        if(label.Contains("录制"))return "record";
        if(label.Contains("置顶")||label.Contains("贴图"))return "pin";
        if(label.Contains("取消")||label.Contains("关闭")||label.Contains("退出"))return "dismiss";
        if(label.Contains("撤回")||label.Contains("撤销"))return "arrow_undo";
        if(label.Contains("重做"))return "arrow_redo";
        if(label.Contains("复制")||label.Contains("剪贴板"))return "copy";
        if(label.Contains("保存"))return "save";
        if(label.Contains("导出"))return "arrow_upload";
        if(label.Contains("导入"))return "arrow_download";
        if(label.Contains("清空")||label.Contains("删除"))return "delete";
        if(label.Contains("停止")||label.Contains("禁用"))return "stop";
        if(label.Contains("朗读")||label.Contains("发音"))return "speaker_2";
        if(label.Contains("停止")||label.Contains("禁用"))return "stop";
        if(label.Contains("OCR")||label.Contains("识别"))return "scan_text";
        if(label.Contains("翻译")||label.Contains("Google"))return "translate";
        if(label.Contains("截图")||label.Contains("选区")||label.Contains("长图"))return "camera";
        if(label.Contains("历史"))return "history";
        if(label.Contains("标注")||label.Contains("矩形")||label.Contains("椭圆")||label.Contains("箭头")||label.Contains("直线")||label.Contains("虚线")||label.Contains("书写")||label.Contains("文字")||label.Contains("标号")||label.Contains("马赛克"))return "edit";
        if(label.Contains("快捷键"))return "keyboard";
        if(label.Contains("外接服务")||label.Contains("代理"))return "plug_connected";
        if(label.Contains("关于"))return "info";
        if(label.Contains("恢复")||label.Contains("重试")||label.Contains("更新"))return "arrow_clockwise";
        if(label.Contains("目录")||label.Contains("打开"))return "folder_open";
        if(label.Contains("设置")||label.Contains("配置"))return "settings";
        return null;
    }
    internal static FrameworkElement Glyph(string name,double size=20)
    {
        var grid=new Grid { Width=size,Height=size,IsHitTestVisible=false };
        var path=new Path { Data=(Geometry)Application.Current.FindResource("Fluent."+name), };
        path.SetBinding(Shape.FillProperty,new Binding("Foreground") { RelativeSource=new RelativeSource(RelativeSourceMode.FindAncestor,typeof(Control),1) });
        var canvas=new Canvas { Width=24,Height=24 };canvas.Children.Add(path);
        grid.Children.Add(new Viewbox { Child=canvas,Stretch=Stretch.Uniform });return grid;
    }
    internal static object Label(string text,bool compact=false)
    {
        var name=Name(text);text=UiText.Get(text);if(name==null)return text;
        var row=new StackPanel { Orientation=Orientation.Horizontal,VerticalAlignment=VerticalAlignment.Center };
        row.Children.Add(Glyph(name));
        if(!compact)row.Children.Add(new TextBlock { Text=text,Margin=new Thickness(8,0,0,0),VerticalAlignment=VerticalAlignment.Center });
        return row;
    }
    internal static Button MenuButton(string title,object content)
    {
        var button=new Button { Content=content,ToolTip=title,Padding=new Thickness(7),Margin=new Thickness(2),Focusable=false };
        System.Windows.Automation.AutomationProperties.SetName(button,title);
        var menu=new ContextMenu { ItemContainerStyle=(Style)Application.Current.FindResource("DropdownMenuItem"),
            PlacementTarget=button,Placement=System.Windows.Controls.Primitives.PlacementMode.Bottom };
        button.ContextMenu=menu;
        button.Click+=(_,_)=>menu.IsOpen=true;
        return button;
    }
    internal static TextBlock ButtonText(Button owner,string text)
    {
        var label=new TextBlock { Text=text,Margin=new Thickness(0),Padding=new Thickness(0),VerticalAlignment=VerticalAlignment.Center };
        foreach(var property in new[] { TextBlock.ForegroundProperty,TextBlock.FontSizeProperty,TextBlock.FontFamilyProperty,TextBlock.FontWeightProperty,TextBlock.FontStyleProperty })
            label.SetBinding(property,new Binding(property.Name) { Source=owner });
        return label;
    }    internal static Button Button(string text,bool compact=false)
    {
        var button=new Button { Content=Label(text,compact),ToolTip=UiText.Get(text) };
        if(compact) { button.Padding=new Thickness(8);button.MinWidth=36; }
        System.Windows.Automation.AutomationProperties.SetName(button,UiText.Get(text));
        return button;
    }
}
