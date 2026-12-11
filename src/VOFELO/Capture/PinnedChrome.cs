using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Effects;
namespace VOFELO;
internal sealed class PinnedChrome : Grid
{
    internal const double Inset=12;
    private readonly Border imageHost,outline;
    private readonly Grid imageLayer = new();
    private readonly Image picture;
    private Grid? editingLayer;
    private Border? editorToolbar;
    private System.Windows.Controls.Primitives.Popup? toolbarPopup;
    internal PinnedChrome(Image image)
    {
        RowDefinitions.Add(new RowDefinition { Height=new GridLength(1,GridUnitType.Star) });
        picture=image;
        imageLayer.Children.Add(image);
        imageHost=new Border { Margin=new Thickness(Inset),Child=imageLayer };
        outline=new Border { Margin=new Thickness(Inset),BorderBrush=new SolidColorBrush(Color.FromRgb(110,110,110)),BorderThickness=new Thickness(1),IsHitTestVisible=false };
        Children.Add(imageHost);Children.Add(outline);SetRow(imageHost,0);SetRow(outline,0);SetZIndex(outline,7);SetVisible(true);
    }
    internal void SetImageSize(double width,double height)
    {
        imageLayer.Width=width;
        imageLayer.Height=height;
    }
    internal void SetVisible(bool visible)
    {
        imageHost.Effect=visible?new DropShadowEffect { Color=Colors.Black,BlurRadius=12,ShadowDepth=3,Opacity=0.6 }:null;
        outline.Visibility=visible?Visibility.Visible:Visibility.Collapsed;
    }
    internal double MeasureEditorToolbar(FrameworkElement toolbar,double availableWidth)
    {
        editorToolbar=CreateEditorToolbar(toolbar,availableWidth);
        editorToolbar.Measure(new Size(availableWidth,double.PositiveInfinity));
        return editorToolbar.DesiredSize.Height;
    }
    internal static Border CreateEditorToolbar(FrameworkElement toolbar,double availableWidth)
    {
        if(toolbar is StackPanel root)
        {
            foreach(var wrapping in root.Children.OfType<WrapPanel>().ToArray())
            {
                int index=root.Children.IndexOf(wrapping);var row=new StackPanel { Orientation=Orientation.Horizontal,VerticalAlignment=wrapping.VerticalAlignment };
                while(wrapping.Children.Count>0) { var child=wrapping.Children[0];wrapping.Children.RemoveAt(0);row.Children.Add(child); }
                root.Children.Remove(wrapping);root.Children.Insert(index,row);
            }
        }
        var scroll=new ScrollViewer { Content=toolbar,HorizontalScrollBarVisibility=ScrollBarVisibility.Auto,VerticalScrollBarVisibility=ScrollBarVisibility.Disabled,CanContentScroll=false };
        return new Border { MaxWidth=Math.Max(2,availableWidth-8),HorizontalAlignment=HorizontalAlignment.Left,Background=new SolidColorBrush(Color.FromRgb(35,35,35)),BorderBrush=Brushes.DodgerBlue,BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(6),Child=scroll };
    }
    internal void ShowEditor(FrameworkElement surface,Func<MouseButtonEventArgs,bool> dragPinned,KeyEventHandler handleEditKey)
    {
        var layer=new Grid { Background=Brushes.Transparent,ClipToBounds=false,ContextMenu=picture.ContextMenu };
        var view=new Viewbox { Child=surface,Stretch=Stretch.Fill };
        layer.Children.Add(view);imageLayer.Children.Add(layer);editingLayer=layer;
        layer.PreviewMouseLeftButtonDown+=(_,e)=>
        {
            for(DependencyObject? node=e.OriginalSource as DependencyObject;node!=null;node=node is Visual?VisualTreeHelper.GetParent(node):LogicalTreeHelper.GetParent(node))if(ReferenceEquals(node,editorToolbar))return;
            if(dragPinned(e))e.Handled=true;
        };
        layer.PreviewKeyDown+=handleEditKey;
        toolbarPopup=new System.Windows.Controls.Primitives.Popup { AllowsTransparency=true,StaysOpen=true,Placement=System.Windows.Controls.Primitives.PlacementMode.Custom,PlacementTarget=imageHost,Child=editorToolbar };
        toolbarPopup.CustomPopupPlacementCallback=(popup,target,_)=>PlaceToolbar(imageHost,popup,target);
        editorToolbar!.PreviewKeyDown+=handleEditKey;
        toolbarPopup.PreviewKeyDown+=handleEditKey;
        toolbarPopup.IsOpen=true;
    }
    internal static CustomPopupPlacement[] PlaceToolbar(FrameworkElement anchor,Size popup,Size target)
    {
        // WPF passes device-pixel bounds to the custom placement callback.
        var origin=anchor.PointToScreen(new Point());
        var bounds=new System.Drawing.Rectangle((int)origin.X,(int)origin.Y,
            Math.Max(1,(int)Math.Ceiling(target.Width)),Math.Max(1,(int)Math.Ceiling(target.Height)));
        var work=System.Windows.Forms.Screen.FromRectangle(bounds).WorkingArea;
        double gap=4*VisualTreeHelper.GetDpi(anchor).DpiScaleY;
        double lastTop=Math.Max(work.Top,work.Bottom-popup.Height);
        double below=origin.Y+target.Height+gap,above=origin.Y-gap-popup.Height;
        double y=below>lastTop && above>=work.Top ? above : below;
        double x=Math.Clamp(origin.X,work.Left,Math.Max(work.Left,work.Right-popup.Width));
        y=Math.Clamp(y,work.Top,lastTop);
        return new[] { new CustomPopupPlacement(new Point(x-origin.X,y-origin.Y),PopupPrimaryAxis.None) };
    }
    internal void CloseEditor()
    {
        if(editingLayer!=null) { imageLayer.Children.Remove(editingLayer);editingLayer=null; }
        if(toolbarPopup!=null) { toolbarPopup.IsOpen=false;toolbarPopup.Child=null;toolbarPopup=null; }
        editorToolbar=null;
    }
    internal void RefreshToolbarPosition()
    {
        if(toolbarPopup==null || !toolbarPopup.IsOpen)return;
        double offset=toolbarPopup.HorizontalOffset;toolbarPopup.HorizontalOffset=offset+0.01;toolbarPopup.HorizontalOffset=offset;
    }
}
