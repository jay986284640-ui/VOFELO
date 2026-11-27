using System;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
namespace VOFELO;
internal sealed class AnnotationText : Control
{
    public static readonly DependencyProperty TextProperty=DependencyProperty.Register(nameof(Text),typeof(string),typeof(AnnotationText),new FrameworkPropertyMetadata("",FrameworkPropertyMetadataOptions.AffectsMeasure|FrameworkPropertyMetadataOptions.AffectsRender));
    public string Text { get=>(string)GetValue(TextProperty);set=>SetValue(TextProperty,value); }
    public bool HasOutline { get; set; }
    public TextWrapping TextWrapping { get; set; }=TextWrapping.Wrap;
    private double Edge=>HasOutline?Math.Clamp(FontSize/12,1.5,4)/2:0;
    private FormattedText Format(double width)
    {
        var formatted=new FormattedText(Text,CultureInfo.CurrentUICulture,FlowDirection,new Typeface(FontFamily,FontStyle,FontWeight,FontStretch),FontSize,Foreground,VisualTreeHelper.GetDpi(this).PixelsPerDip);
        if(!double.IsInfinity(width)&&width>0)formatted.MaxTextWidth=Math.Max(1,width-Padding.Left-Padding.Right-Edge*2);
        return formatted;
    }
    protected override Size MeasureOverride(Size available)
    {
        var text=Format(available.Width);return new Size(text.WidthIncludingTrailingWhitespace+Padding.Left+Padding.Right+Edge*2,text.Height+Padding.Top+Padding.Bottom+Edge*2);
    }
    protected override void OnRender(DrawingContext context)
    {
        context.DrawRectangle(Background,null,new Rect(RenderSize));
        var geometry=Format(ActualWidth).BuildGeometry(new Point(Padding.Left+Edge,Padding.Top+Edge));
        Brush stroke=Foreground is SolidColorBrush brush && brush.Color.R+brush.Color.G+brush.Color.B<180?Brushes.White:Brushes.Black;
        // Paint the outline first, then restore the full glyph fill on top.
        if(HasOutline)context.DrawGeometry(null,new Pen(stroke,Edge*2) { LineJoin=PenLineJoin.Round },geometry);
        context.DrawGeometry(Foreground,null,geometry);
    }
}
