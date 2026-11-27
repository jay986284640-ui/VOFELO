using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Effects;
namespace VOFELO;
internal sealed class PinnedChrome : Grid
{
    internal const double Inset=12;
    private readonly Border imageHost,outline;
    private Grid? editingLayer;
    private Border? editorToolbar;
    private System.Windows.Controls.Primitives.Popup? toolbarPopup;
    internal PinnedChrome(Image image)
    {
        RowDefinitions.Add(new RowDefinition { Height=new GridLength(1,GridUnitType.Star) });
        imageHost=new Border { Margin=new Thickness(Inset),Child=image };
        outline=new Border { Margin=new Thickness(Inset),BorderBrush=new SolidColorBrush(Color.FromRgb(110,110,110)),BorderThickness=new Thickness(1),IsHitTestVisible=false };
        Children.Add(imageHost);Children.Add(outline);SetRow(imageHost,0);SetRow(outline,0);SetZIndex(outline,7);SetVisible(true);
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
        toolbar.Measure(new Size(double.PositiveInfinity,double.PositiveInfinity));double naturalWidth=toolbar.DesiredSize.Width;
        if(naturalWidth<240 && toolbar is Panel panel && panel.Children.OfType<StackPanel>().FirstOrDefault(candidate=>candidate.Orientation==Orientation.Horizontal) is StackPanel fallbackRow)
        {
            naturalWidth=0;
            foreach(UIElement child in fallbackRow.Children)
            {
                child.Measure(new Size(double.PositiveInfinity,double.PositiveInfinity));double width=child.DesiredSize.Width;
                if(child is FrameworkElement element)width=Math.Max(width,double.IsNaN(element.Width)?0:element.Width)+4;
                naturalWidth+=width;
            }
        }
        naturalWidth=Math.Max(480,naturalWidth);toolbar.Width=naturalWidth;
        if(toolbar is Panel host && host.Children.OfType<StackPanel>().FirstOrDefault() is StackPanel contents)contents.Width=naturalWidth;
        double viewport=Math.Max(240,Math.Min(naturalWidth,availableWidth-10));
        var scroll=new ScrollViewer { Content=toolbar,Width=viewport,HorizontalScrollBarVisibility=ScrollBarVisibility.Auto,VerticalScrollBarVisibility=ScrollBarVisibility.Disabled,CanContentScroll=false };
        return new Border { Width=viewport+2,Background=new SolidColorBrush(Color.FromRgb(35,35,35)),BorderBrush=Brushes.DodgerBlue,BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(6),Child=scroll };
    }
    internal void ShowEditor(FrameworkElement surface,Func<MouseButtonEventArgs,bool> dragPinned,KeyEventHandler handleEditKey)
    {
        var layer=new Grid { Background=Brushes.Transparent,ClipToBounds=false,ContextMenu=((Image)imageHost.Child).ContextMenu };
        var view=new Viewbox { Child=surface,Stretch=Stretch.Fill,HorizontalAlignment=HorizontalAlignment.Stretch,VerticalAlignment=VerticalAlignment.Stretch,Margin=new Thickness(Inset),ClipToBounds=false };
        layer.Children.Add(view);Children.Add(layer);SetRow(layer,0);SetZIndex(layer,5);editingLayer=layer;
        layer.PreviewMouseLeftButtonDown+=(_,e)=>
        {
            for(DependencyObject? node=e.OriginalSource as DependencyObject;node!=null;node=node is Visual?VisualTreeHelper.GetParent(node):LogicalTreeHelper.GetParent(node))if(ReferenceEquals(node,editorToolbar))return;
            if(dragPinned(e))e.Handled=true;
        };
        layer.PreviewKeyDown+=handleEditKey;
        toolbarPopup=new System.Windows.Controls.Primitives.Popup { AllowsTransparency=true,StaysOpen=true,Placement=System.Windows.Controls.Primitives.PlacementMode.Custom,PlacementTarget=imageHost,Child=editorToolbar };
        toolbarPopup.CustomPopupPlacementCallback=(popupSize,targetSize,offset)=>new[] {
            new System.Windows.Controls.Primitives.CustomPopupPlacement(new Point(0,targetSize.Height+4),System.Windows.Controls.Primitives.PopupPrimaryAxis.Vertical),
            new System.Windows.Controls.Primitives.CustomPopupPlacement(new Point(0,-popupSize.Height-4),System.Windows.Controls.Primitives.PopupPrimaryAxis.Vertical),
            new System.Windows.Controls.Primitives.CustomPopupPlacement(new Point(targetSize.Width-popupSize.Width,targetSize.Height+4),System.Windows.Controls.Primitives.PopupPrimaryAxis.Vertical)
        };
        editorToolbar!.PreviewKeyDown+=handleEditKey;
        toolbarPopup.PreviewKeyDown+=handleEditKey;
        toolbarPopup.IsOpen=true;
    }
    internal void CloseEditor()
    {
        if(editingLayer!=null) { Children.Remove(editingLayer);editingLayer=null; }
        if(toolbarPopup!=null) { toolbarPopup.IsOpen=false;toolbarPopup.Child=null;toolbarPopup=null; }
        editorToolbar=null;
    }
    internal void RefreshToolbarPosition()
    {
        if(toolbarPopup==null || !toolbarPopup.IsOpen)return;
        double offset=toolbarPopup.HorizontalOffset;toolbarPopup.HorizontalOffset=offset+0.01;toolbarPopup.HorizontalOffset=offset;
    }
}
