using System;
using System.Collections.Generic;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using Microsoft.Win32;

namespace VOFELO;
public sealed partial class EditorWindow : Window
{
    private readonly Canvas canvas;
    internal Panel InlineBar=null!;
    internal KeyEventHandler InlineKeys=null!;
    internal Action? InlineClose;
    internal Action? InlineEscape;
    internal Action<BitmapSource>? InlinePinImage;
    internal Action? InlineLongScreenshot;
    internal Action? InlineRecord;
    internal Button InlineRecordButton=null!;
    internal Button InlineLongScreenshotButton=null!;
    internal bool DrawingToolSelected { get; private set; }
    private Action refreshToolSelection = null!;
    internal void ExitLongAnnotation(object sender, KeyEventArgs e)
    {
        if(HandleCropKey(e))return;
        if (e.Key != Key.Escape || !DrawingToolSelected) return;
        if (textEditor is TextBox draft)
        {
            textEditor = null;
            canvas.Children.Remove(draft);
        }
        CancelUnfinishedDrawing();
        SelectAnnotation(null);
        DrawingToolSelected = false;
        HideToolSettings();
        refreshToolSelection();
        canvas.Focus();
        e.Handled = true;
    }
    internal Action<Int32Rect>? InlineBoundsChanged;
    internal Func<Rect>? InlinePinBounds;
    private void Dismiss() { if(InlineClose!=null)InlineClose(); else Close(); }
    private bool inlineEditing;
    private Rect? inlineWorkspace;
    internal FrameworkElement DetachSurface() { inlineEditing=true;canvas.ClipToBounds=false;if(CaptureData.Items.TryGetValue(original,out var capture))inlineWorkspace=new Rect(-capture.X,-capture.Y,capture.Desktop.PixelWidth,capture.Desktop.PixelHeight); ((ScrollViewer)((DockPanel)Content).Children[2]).Content=null; ((DockPanel)Content).Children.Remove(InlineBar); Content=null; return canvas; }
    internal BitmapSource Export()=>Render();
    internal void HideToolSettings() { if(toolSettingsPopup!=null)toolSettingsPopup.IsOpen=false; }
    private abstract record Change;
    private sealed record Edit(UIElement Item,int Index,bool Removed):Change;
    internal void RefreshToolSettingsPosition()
    {
        if(toolSettingsPopup==null || !toolSettingsPopup.IsOpen || PresentationSource.FromVisual(InlineBar)==null)return;
        InlineBar.UpdateLayout();
        var origin=InlineBar.PointToScreen(new Point(0,0));
        var screen=System.Windows.Forms.Screen.FromPoint(new System.Drawing.Point((int)origin.X,(int)origin.Y));
        double available=(screen.WorkingArea.Right-origin.X)/VisualTreeHelper.GetDpi(InlineBar).DpiScaleX-8;
        if(toolSettingsPopup.Child is Border frame)
        {
            frame.MaxWidth=Math.Max(32,available);
            if(frame.Child is ScrollViewer scroller)scroller.MaxWidth=Math.Max(1,frame.MaxWidth-10);
        }
        // A Popup is a separate native window; moving its canvas anchor does not reposition it automatically.
        double offset=toolSettingsPopup.HorizontalOffset;
        toolSettingsPopup.HorizontalOffset=offset+0.01;toolSettingsPopup.HorizontalOffset=offset;
    }    private readonly Stack<Change> undo=new(),redo=new();
    private UIElement? selectedAnnotation;
    private SelectionOutline? selectionOutline;
    private readonly ComboBox tools = new() { Width = 85, ItemsSource = new[] { "矩形", "椭圆", "箭头", "直线", "虚线", "书写", "文字", "标号", "马赛克" }, SelectedIndex = 0 };
    private SolidColorBrush ColorBrush { get; set; }=Brushes.Red;
    private readonly (string Name,Color Color)[] AnnotationColors={
        (UiText.Get("红色"),Colors.Red),(UiText.Get("橙色"),Colors.DarkOrange),(UiText.Get("金色"),Colors.Gold),(UiText.Get("黄色"),Colors.Yellow),(UiText.Get("嫩绿"),Colors.GreenYellow),
        (UiText.Get("绿色"),Colors.LimeGreen),(UiText.Get("墨绿"),Colors.DarkGreen),(UiText.Get("青色"),Colors.Cyan),(UiText.Get("湖蓝"),Colors.Turquoise),(UiText.Get("天蓝"),Colors.DeepSkyBlue),
        (UiText.Get("蓝色"),Colors.DodgerBlue),(UiText.Get("藏蓝"),Colors.Navy),(UiText.Get("紫色"),Colors.BlueViolet),(UiText.Get("洋红"),Colors.Magenta),(UiText.Get("粉色"),Colors.HotPink),
        (UiText.Get("棕色"),Colors.SaddleBrown),(UiText.Get("黑色"),Colors.Black),(UiText.Get("灰色"),Colors.Gray),(UiText.Get("白色"),Colors.White)
    };
    private readonly ComboBox widths = new() { Width=50, ItemsSource=new[] { "2", "4", "8", "16" }, SelectedIndex=1 };
    private Point start;
    private Shape? drawing;
    private BitmapSource original;
    private string mosaicMode="矩形",mosaicStyle="像素化";
    private BitmapSource? cachedMosaicSource;
    private string? cachedMosaicStyle;
    private Brush? cachedMosaicBrush;
    private readonly List<Point> mosaicPoints=new();
    private bool fillShapes;
    private UIElement? movingAnnotation;
    private Point dragStart,dragOffset;
    private Rect dragBounds;
    private int number = 1;
    private double annotationFontSize=24,numberFontSize=24;
    private bool annotationBold,annotationItalic,annotationOutline;
    private FontSizePicker fontSizePicker=null!;
    private FontFamily annotationFontFamily=new("Microsoft YaHei UI");
    private TextBox? textEditor;
    private System.Windows.Controls.Primitives.Popup toolSettingsPopup=null!;
    public EditorWindow(BitmapSource image, Action<BitmapSource> completed, Action<BitmapSource> ocr, IReadOnlyList<BitmapSource>? history=null, bool longImage=false)
    {
        original=image; Title=UiText.Get("截图编辑 · Esc 取消 · Ctrl+Z 撤回 · Ctrl+Y 重做"); Width=1050; Height=750;
        WindowLayout.Track(this);
        Style=(Style)Application.Current.FindResource(typeof(Window));
        var hint=CaptureKeys.Tip();
        var root=new DockPanel(); DockPanel.SetDock(hint,Dock.Bottom);root.Children.Add(hint); var bar=new WrapPanel(); var toolbar=new StackPanel();toolbar.Children.Add(bar); DockPanel.SetDock(toolbar,Dock.Top); root.Children.Add(toolbar); InlineBar=toolbar;
        BuildAnnotationTools(bar,toolbar);
        void Button(string name, Action action) { var b=Icons.Button(name,true); b.Click+=(_,_)=> { try { action(); } catch(Exception ex) { MessageBox.Show(ex.Message,UiText.Get("操作失败")); } }; bar.Children.Add(b); }
        Button("撤回",Undo); Button("重做",Redo);
        AddCropTool(bar);
        Button("保存",()=> { var dialog=new SaveFileDialog { Filter=UiText.Get("PNG 图片|*.png|JPEG 图片|*.jpg"), FileName=UiText.Get("截图_")+DateTime.Now.ToString("yyyyMMdd_HHmmss"), OverwritePrompt=true }; if(dialog.ShowDialog()!=true)return; var result=Render(); BitmapEncoder encoder=dialog.FilterIndex==2?new JpegBitmapEncoder():new PngBitmapEncoder(); encoder.Frames.Add(BitmapFrame.Create(result)); using var stream=File.Create(dialog.FileName); encoder.Save(stream); completed(result); Dismiss(); });
        InlineLongScreenshotButton=Icons.Button("截长图模式",true) as Button ?? throw new InvalidOperationException(UiText.Get("截长图按钮创建失败"));
        InlineLongScreenshotButton.Visibility=Visibility.Collapsed;
        InlineLongScreenshotButton.Click+=(_,_)=> { ConfirmCrop(); InlineLongScreenshot?.Invoke(); };
        bar.Children.Add(InlineLongScreenshotButton);
        InlineRecordButton=Icons.Button("区域录制",true);
        InlineRecordButton.Visibility=Visibility.Collapsed;
        InlineRecordButton.Click+=(_,_)=> { ConfirmCrop();InlineRecord?.Invoke(); };
        bar.Children.Add(InlineRecordButton);
        Button("贴图置顶",()=> {
            var bounds=InlinePinBounds?.Invoke() ?? GetPinBounds();
            if(longImage && Window.GetWindow(canvas) is Window host)
                bounds=new Rect(host.PointToScreen(new Point()),new Size(original.PixelWidth,original.PixelHeight));
            PinCurrent(completed,bitmap=>PresentPin(bitmap,bounds,ocr));
        }); Button("OCR",()=>ocr(Render())); Button("取消",Dismiss);
        Button("复制",()=> { var result=Render(); Clipboard.SetImage(result); completed(result); Dismiss(); });
        canvas=CreateDrawingCanvas(image,new ImageBrush(image));
        AttachCropInput();
        var viewport = new ScrollViewer { Content=canvas, HorizontalScrollBarVisibility=ScrollBarVisibility.Auto, VerticalScrollBarVisibility=ScrollBarVisibility.Auto };
        if (longImage)
        {
            toolSettingsPopup.PreviewKeyDown += ExitLongAnnotation;
            hint.Visibility=Visibility.Collapsed;
            viewport.Content=null;
            var zoom=new ScaleTransform(1,1);
            var frame = new Border
            {
                Child = new Border { Child=canvas, LayoutTransform=zoom },
                BorderBrush = Palette.Accent, BorderThickness = new Thickness(1),
                Background = Palette.Card, Padding = new Thickness(5),
                Margin = new Thickness(3), HorizontalAlignment = HorizontalAlignment.Left,
                VerticalAlignment = VerticalAlignment.Top
            };
            frame.PreviewMouseLeftButtonDown += (_,e) =>
            {
                if (canvas.IsMouseOver && (Cropping || DrawingToolSelected || HitsAnnotation(e))) return;
                var host = Window.GetWindow(frame);
                if (host == null || e.LeftButton != MouseButtonState.Pressed) return;
                e.Handled = true;
                host.DragMove();
                RefreshToolSettingsPosition();
            };
            viewport.Content=frame;
            viewport.ToolTip=UiText.Get("Ctrl + 滚轮缩放");
            viewport.PreviewMouseWheel+=(_,e)=>{
                if(Keyboard.Modifiers!=ModifierKeys.Control)return;
                zoom.ScaleX=zoom.ScaleY=Math.Clamp(zoom.ScaleX*Math.Pow(1.2,e.Delta/120d),0.05,4);
                e.Handled=true;
            };
        }
        root.Children.Add(viewport); Content=root;
        var snapshots=new List<BitmapSource>(history ?? Array.Empty<BitmapSource>());
        int index=snapshots.IndexOf(image);if(index<0) { snapshots.Add(image);index=snapshots.Count-1; }
        var states=new Dictionary<int,(List<UIElement> Items,Change[] Undo,Change[] Redo,int Number,BitmapSource Image)>();
        void Background(BitmapSource value) { original=value;canvas.Width=value.PixelWidth;canvas.Height=value.PixelHeight;canvas.Background=new ImageBrush(value); }
        InlineKeys=(_,e)=>
        {
            if(HandleCropKey(e))return;
            if(CaptureKeys.Typing())return;
            if(e.Key==Key.Delete && Keyboard.Modifiers==ModifierKeys.None) { DeleteSelected();e.Handled=true;return; }
            if(e.Key==Key.Escape) { if(InlineEscape!=null)InlineEscape();else Dismiss();e.Handled=true;return; }
            if(Keyboard.Modifiers==ModifierKeys.Control) { if(e.Key==Key.Z)Undo();else if(e.Key==Key.Y)Redo();else if(e.Key==Key.C)Clipboard.SetImage(Render());else return;e.Handled=true;return; }
            if(Keyboard.Modifiers!=ModifierKeys.None)return;
            if(CaptureKeys.MoveMouse(e.Key)) { e.Handled=true;return; }
            if(e.Key==Key.OemComma || e.Key==Key.OemPeriod)
            {
                int next=index+(e.Key==Key.OemComma?-1:1);
                if(next>=0 && next<snapshots.Count)
                {
                    var items=new List<UIElement>(); foreach(UIElement item in canvas.Children)items.Add(item);
                    states[index]=(items,undo.ToArray(),redo.ToArray(),number,original);SelectAnnotation(null);canvas.Children.Clear();undo.Clear();redo.Clear();index=next;
                    if(states.TryGetValue(index,out var state)) { Background(state.Image);foreach(var item in state.Items)canvas.Children.Add(item);for(int i=state.Undo.Length-1;i>=0;i--)undo.Push(state.Undo[i]);for(int i=state.Redo.Length-1;i>=0;i--)redo.Push(state.Redo[i]);number=state.Number; }
                    else { Background(snapshots[index]);number=1; }
                }
                e.Handled=true;return;
            }
            int dx=e.Key==Key.Left?-1:e.Key==Key.Right?1:0,dy=e.Key==Key.Up?-1:e.Key==Key.Down?1:0;
            if(e.Key==Key.Oem3 || dx!=0 || dy!=0)
            {
                UpdateCaptureRegion(dx,dy,e.Key==Key.Oem3);
                e.Handled=true;
            }
        };
        KeyDown+=InlineKeys;
    }
    private Canvas CreateDrawingCanvas(BitmapSource image,Brush background)
    {
        var surface=new Canvas { Width=image.PixelWidth,Height=image.PixelHeight,Background=background,ClipToBounds=true,Focusable=true };
        surface.MouseLeftButtonDown+=Begin;surface.MouseMove+=Move;
        surface.MouseLeftButtonUp+=(_,_)=>{surface.ReleaseMouseCapture();FinishDrawing();movingAnnotation=null;selectionOutline?.InvalidateVisual();};
        return surface;
    }
    private readonly Func<BitmapSource>? recordingPixels;
    internal EditorWindow(Func<BitmapSource> recordingPixels)
    {
        this.recordingPixels=recordingPixels;
        original=recordingPixels();
        canvas=CreateDrawingCanvas(original,Brushes.Transparent);
        InlineBar=new StackPanel { Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Left };
        BuildAnnotationTools(InlineBar,InlineBar);
        tools.SelectedIndex=5;
        toolSettingsPopup.Opened+=(_,_)=>RecordingWindow.ExcludeControls(toolSettingsPopup.Child);
    }
    internal Canvas RecordingSurface=>canvas;
    internal void SetRecordingInput(bool enabled)
    {
        if(!enabled)
        {
            CommitText();FinishDrawing();CancelPointerAction();SelectAnnotation(null);HideToolSettings();
        }
        DrawingToolSelected=enabled;
        canvas.Background=enabled?new SolidColorBrush(Color.FromArgb(1,0,0,0)):Brushes.Transparent;
        refreshToolSelection();
    }
    internal void RecordingKeys(object sender,KeyEventArgs e)
    {
        if(CaptureKeys.Typing())return;
        if(e.Key==Key.Delete)DeleteSelected();
        else if(Keyboard.Modifiers==ModifierKeys.Control && e.Key==Key.Z)Undo();
        else if(Keyboard.Modifiers==ModifierKeys.Control && e.Key==Key.Y)Redo();
        else return;
        e.Handled=true;
    }
    private void BuildAnnotationTools(Panel bar,Panel optionsHost)
    {
        Button widthButton=null!,familyButton=null!,colorButton=null!;
        FrameworkElement fontButton=null!;
        StackPanel fillToggle=null!,textStyles=null!,mosaicOptions=null!,options=null!;
        var selected=new List<Button>();
        var types=new StackPanel { Orientation=Orientation.Horizontal,VerticalAlignment=VerticalAlignment.Center };
        var settingsContent=new StackPanel { Orientation=Orientation.Horizontal };settingsContent.Children.Add(types);
        toolSettingsPopup=new System.Windows.Controls.Primitives.Popup { AllowsTransparency=true,StaysOpen=true,Placement=System.Windows.Controls.Primitives.PlacementMode.Bottom,Child=new Border { Background=Palette.Field,BorderBrush=Palette.Line,BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(8),Height=68,Padding=new Thickness(4),Child=new ScrollViewer { Content=settingsContent,HorizontalScrollBarVisibility=ScrollBarVisibility.Auto,VerticalScrollBarVisibility=ScrollBarVisibility.Disabled,MaxWidth=Math.Max(240,SystemParameters.WorkArea.Width-48) } } };
        TransientPopup.Track(toolSettingsPopup, InlineBar, () => Window.GetWindow(canvas));
        var shapeButton=Icons.Button("形状",true);shapeButton.Content=Icons.Glyph("rectangle_landscape");shapeButton.Focusable=false;
        var lineButton=Icons.Button("线条",true);lineButton.Content=Icons.Glyph("arrow_up_right");lineButton.Focusable=false;
        var secondary=new List<Button>();
        void ShowSettings(Button anchor,int category)
        {
            for(int i=0;i<secondary.Count;i++)secondary[i].Visibility=(category==0?i<2:category==1?i>=2: false)?Visibility.Visible:Visibility.Collapsed;
            types.Visibility=category<2?Visibility.Visible:Visibility.Collapsed;
            toolSettingsPopup.PlacementTarget=InlineBar;
            toolSettingsPopup.Placement=System.Windows.Controls.Primitives.PlacementMode.Custom;
            toolSettingsPopup.CustomPopupPlacementCallback=(popup,target,_)=>PinnedChrome.PlaceToolbar(InlineBar,popup,target);
            if(toolSettingsPopup.Child is Border frame)
            {
                double available=SystemParameters.WorkArea.Width-32;
                if(PresentationSource.FromVisual(InlineBar)!=null)
                {
                    var origin=InlineBar.PointToScreen(new Point(0,0));
                    var screen=System.Windows.Forms.Screen.FromPoint(new System.Drawing.Point((int)origin.X,(int)origin.Y));
                    available=(screen.WorkingArea.Right-origin.X)/VisualTreeHelper.GetDpi(InlineBar).DpiScaleX-8;
                }
                frame.Width=double.NaN;frame.MaxWidth=Math.Max(32,available);
                if(frame.Child is ScrollViewer scroller)scroller.MaxWidth=Math.Max(1,frame.MaxWidth-10);
            }
            toolSettingsPopup.IsOpen=true;
        }
        string[] names={ "矩形", "椭圆", "箭头", "直线", "虚线", "书写", "文字", "标号", "马赛克" };
        string[] glyphs={ "rectangle_landscape", "circle", "arrow_up_right", "line", "line", "pen", "text_font", "number_symbol", "grid" };
        Panel group=recordingPixels==null?new WrapPanel():new StackPanel { Orientation=Orientation.Horizontal };
        group.Margin=new Thickness(recordingPixels==null?3:0);
        group.VerticalAlignment=VerticalAlignment.Center;
        bar.Children.Add(group);group.Children.Add(shapeButton);group.Children.Add(lineButton);
        shapeButton.Click+=(_,_)=> { DrawingToolSelected=true;if(tools.SelectedIndex>1)tools.SelectedIndex=0;UpdateSelection();ShowSettings(shapeButton,0); };
        lineButton.Click+=(_,_)=> { DrawingToolSelected=true;if(tools.SelectedIndex<2 || tools.SelectedIndex>4)tools.SelectedIndex=2;UpdateSelection();ShowSettings(lineButton,1); };
        for(int i=0;i<names.Length;i++)
        {
            int index=i;
            var button=new Button { Content=Icons.Glyph(glyphs[i]),ToolTip=UiText.Get(names[i]),Padding=new Thickness(7),Margin=new Thickness(2),MinWidth=34,Tag=names[i],Focusable=false };
            if(names[i]=="虚线")
            {
                var line=new Line { X1=1,Y1=10,X2=21,Y2=10,StrokeThickness=2,StrokeDashArray=new DoubleCollection {2,2},Width=22,Height=20 };
                line.SetBinding(Shape.StrokeProperty,new System.Windows.Data.Binding("Foreground") { Source=button });button.Content=line;
            }
            System.Windows.Automation.AutomationProperties.SetName(button,UiText.Get(names[i]));
            button.Click+=(_,_)=> { DrawingToolSelected=true;tools.SelectedIndex=index;UpdateSelection();if(index>=5)ShowSettings(button,2); };
            selected.Add(button);if(i<5) { secondary.Add(button);types.Children.Add(button); } else group.Children.Add(button);
        }
        void Divider()
        {
            if(recordingPixels==null)bar.Children.Add(new Border { Width=1,Height=26,Background=Palette.Line,Margin=new Thickness(5,3,5,3) });
        }
        Divider();
        options=new StackPanel { Orientation=Orientation.Horizontal, VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(5,0,5,3) };settingsContent.Children.Add(options);
        Button MenuButton(string title,object content)
        {
            var button=Icons.MenuButton(title,content);
            options.Children.Add(button);return button;
        }
        void Highlight(Control control,bool selected)
        {
            control.Background=selected?Palette.Selected:Brushes.Transparent;
            control.Foreground=selected?Palette.Accent:Palette.Text;
        }
        fillToggle=new StackPanel { Orientation=Orientation.Horizontal };
        var fill=new Button { Content=Icons.Glyph("paint_bucket"),ToolTip=UiText.Get("使用当前颜色填充内部"),Margin=new Thickness(2),Padding=new Thickness(8,5,8,5),Focusable=false };
        void FillSelection(bool value) { fillShapes=value;Highlight(fill,value);System.Windows.Automation.AutomationProperties.SetHelpText(fill,value?UiText.Get("填充已开启"):UiText.Get("填充已关闭")); }
        System.Windows.Automation.AutomationProperties.SetName(fill,UiText.Get("填充"));
        fill.Click+=(_,_)=>FillSelection(!fillShapes);FillSelection(fillShapes);
        fillToggle.Children.Add(fill);options.Children.Add(fillToggle);        var swatch=new Border { Width=19,Height=19,CornerRadius=new CornerRadius(3),Background=ColorBrush,BorderBrush=Brushes.Gray,BorderThickness=new Thickness(1) };
        colorButton=MenuButton(UiText.Get("标注颜色"),swatch);
        var menu=colorButton.ContextMenu!;
        var grid=new FrameworkElementFactory(typeof(System.Windows.Controls.Primitives.UniformGrid));
        grid.SetValue(System.Windows.Controls.Primitives.UniformGrid.ColumnsProperty,5);
        menu.ItemsPanel=new ItemsPanelTemplate(grid);
        void ApplyColor(Color value)
        {
            ColorBrush=new SolidColorBrush(value);
            ColorBrush.Freeze();
            swatch.Background=ColorBrush;
            if(textEditor!=null)textEditor.Foreground=ColorBrush;
            foreach(MenuItem entry in menu.Items)entry.IsChecked=entry.Tag is Color preset && preset==value;
        }
        MenuItem ColorOption(string label,FrameworkElement content)
        {
            var item=new MenuItem { Header=content,ToolTip=label,Padding=new Thickness(6),
                Style=(Style)Application.Current.FindResource("DropdownMenuItem") };
            System.Windows.Automation.AutomationProperties.SetName(item,label);
            menu.Items.Add(item);
            return item;
        }
        foreach(var (name,value) in AnnotationColors)
        {
            var chip=new Border { Width=23,Height=20,CornerRadius=new CornerRadius(4),
                Background=new SolidColorBrush(value),BorderBrush=Brushes.Gray,BorderThickness=new Thickness(1) };
            var item=ColorOption($"{name} #{value.R:X2}{value.G:X2}{value.B:X2}",chip);
            item.Tag=value;
            item.IsChecked=value==ColorBrush.Color;
            item.Click+=(_,_)=>ApplyColor(value);
        }
        var picker=ColorOption(UiText.Get("屏幕取色（单击选取，Esc 取消）"),Icons.Glyph("color",20));
        picker.Click+=(_,_)=>{
            var owner=Window.GetWindow(InlineBar);
            if(owner==null) owner=Window.GetWindow(canvas);
            if(owner==null)return;
            menu.IsOpen=false;
            toolSettingsPopup.IsOpen=false;
            Dispatcher.InvokeAsync(()=>{
                if(!owner.IsVisible)return;
                try
                {
                    if(ScreenColorPicker.Pick(owner) is Color color)ApplyColor(color);
                }
                catch(Exception ex) { MessageBox.Show(owner,ex.Message,UiText.Get("屏幕取色失败")); }
                finally { if(owner.IsVisible && InlineBar.IsLoaded)toolSettingsPopup.IsOpen=true; }
            },System.Windows.Threading.DispatcherPriority.ApplicationIdle);
        };
        var widthLabel=new StackPanel { Orientation=Orientation.Horizontal,VerticalAlignment=VerticalAlignment.Center };
        var widthPreview=new Grid { Width=20,Height=16 };var widthLine=new Line { X1=1,Y1=8,X2=19,Y2=8,StrokeThickness=2 };widthPreview.Children.Add(widthLine);widthLabel.Children.Add(widthPreview);
        widthButton=MenuButton(UiText.Get("线条粗细"),widthLabel);
        widthLine.SetBinding(Shape.StrokeProperty,new System.Windows.Data.Binding("Foreground") { Source=widthButton });
        var widthValue=Icons.ButtonText(widthButton,"4 px");widthValue.Margin=new Thickness(5,0,0,0);widthLabel.Children.Add(widthValue);
        var widthItems=new List<MenuItem>();
        for(int i=0;i<widths.Items.Count;i++)
        {
            int index=i;string value=widths.Items[i].ToString()!;var item=new MenuItem { Style=(Style)Application.Current.FindResource("DropdownMenuItem"),Header=value+" px",IsCheckable=false,IsChecked=i==widths.SelectedIndex };
            item.Click+=(_,_)=> { widths.SelectedIndex=index;widthValue.Text=value+" px";foreach(var entry in widthItems)entry.IsChecked=entry==item; };widthItems.Add(item);widthButton.ContextMenu!.Items.Add(item);
        }
        var fontLabel=new StackPanel { Orientation=Orientation.Horizontal,VerticalAlignment=VerticalAlignment.Center };
        fontSizePicker=new FontSizePicker();fontLabel.Children.Add(fontSizePicker);
        fontButton=fontLabel;options.Children.Add(fontLabel);
        fontSizePicker.SelectionChanged+=(_,_)=> { if(fontSizePicker.SelectedSize is int size) { if(tools.SelectedItem?.ToString()=="标号")numberFontSize=size;else { annotationFontSize=size;if(textEditor!=null)textEditor.FontSize=size; } } };        var familyLabel=new TextBlock { Text=annotationFontFamily.Source,MaxWidth=145,TextTrimming=TextTrimming.CharacterEllipsis,Margin=new Thickness(0) };
        familyButton=MenuButton(UiText.Get("标注字体"),familyLabel);
        familyButton.ContextMenu!.Opened+=(_,_)=>
        {
            if(familyButton.ContextMenu.Items.Count>0)return;
            var families=new List<FontFamily>(Fonts.SystemFontFamilies);families.Sort((a,b)=>string.Compare(a.Source,b.Source,StringComparison.CurrentCultureIgnoreCase));
            foreach(var family in families)
            {
                var item=new MenuItem { Style=(Style)Application.Current.FindResource("DropdownMenuItem"),Header=family.Source,IsCheckable=false,IsChecked=family.Source==annotationFontFamily.Source };
                item.Click+=(_,_)=> { annotationFontFamily=family;familyLabel.Text=family.Source;foreach(MenuItem entry in familyButton.ContextMenu.Items)entry.IsChecked=entry==item;if(textEditor!=null)textEditor.FontFamily=family; };
                familyButton.ContextMenu.Items.Add(item);
            }
        };
        familyButton.ContextMenu.MaxHeight=360;
        textStyles=new StackPanel { Orientation=Orientation.Horizontal,VerticalAlignment=VerticalAlignment.Center };options.Children.Add(textStyles);
        void TextStyle(string caption,string tooltip,Func<bool> get,Action<bool> set)
        {
            var button=new Button { Content=caption=="描边"?(object)Icons.Glyph("text_effects"):caption,ToolTip=tooltip,Focusable=false,Padding=new Thickness(8,6,8,6),Margin=new Thickness(2) };
            if(caption!="描边") { button.Content=Icons.ButtonText(button,caption);button.Width=48; }
            if(caption=="B")button.FontWeight=FontWeights.Bold;if(caption=="I")button.FontStyle=FontStyles.Italic;
            System.Windows.Automation.AutomationProperties.SetName(button,tooltip);
            void Refresh() { Highlight(button,get());System.Windows.Automation.AutomationProperties.SetHelpText(button,get()?UiText.Get("已开启"):UiText.Get("已关闭")); }
            button.Click+=(_,_)=> { set(!get());Refresh();if(textEditor!=null) { textEditor.FontWeight=annotationBold?FontWeights.Bold:FontWeights.Normal;textEditor.FontStyle=annotationItalic?FontStyles.Italic:FontStyles.Normal; } };
            Refresh();textStyles.Children.Add(button);
        }
        TextStyle("B",UiText.Get("加粗"),()=>annotationBold,value=>annotationBold=value);
        TextStyle("I",UiText.Get("斜体"),()=>annotationItalic,value=>annotationItalic=value);
        TextStyle("描边",UiText.Get("文字描边"),()=>annotationOutline,value=>annotationOutline=value);
        mosaicOptions=new StackPanel { Orientation=Orientation.Horizontal };
        void MosaicChoices(string heading,string[] values,Func<string> get,Action<string> set)
        {

            var choices=new List<Button>();
            foreach(var value in values)
            {
                string icon=value switch {"画笔"=>"pen","矩形"=>"rectangle_landscape","椭圆"=>"circle","像素化"=>"grid","模糊"=>"blur",_=>"square_filled"};
                var choice=new Button {Content=Icons.Glyph(icon),ToolTip=UiText.Get("马赛克")+" "+UiText.Get(heading)+" · "+UiText.Get(value),Tag=value,Padding=new Thickness(7),Margin=new Thickness(2),MinWidth=34,Focusable=false};
                System.Windows.Automation.AutomationProperties.SetName(choice,UiText.Get("马赛克")+" "+UiText.Get(heading)+" · "+UiText.Get(value));
                choice.Click+=(_,_)=> {set(value);foreach(var button in choices) {bool active=(string)button.Tag==get();Highlight(button,active);System.Windows.Automation.AutomationProperties.SetHelpText(button,active?UiText.Get("已选中"):UiText.Get("点击选择"));}};
                Highlight(choice,value==get());System.Windows.Automation.AutomationProperties.SetHelpText(choice,value==get()?UiText.Get("已选中"):UiText.Get("点击选择"));choices.Add(choice);mosaicOptions.Children.Add(choice);
            }
        }
        MosaicChoices("形状",new[] {"画笔","矩形","椭圆"},()=>mosaicMode,value=>mosaicMode=value);
        MosaicChoices("样式",new[] {"像素化","模糊","纯色遮挡"},()=>mosaicStyle,value=>mosaicStyle=value);
        options.Children.Add(mosaicOptions);        void UpdateSelection()
        {
            for(int i=0;i<selected.Count;i++)
            {
                bool active=DrawingToolSelected && i==tools.SelectedIndex;
                System.Windows.Controls.Primitives.Selector.SetIsSelected(selected[i],active);
                System.Windows.Automation.AutomationProperties.SetHelpText(selected[i],active?UiText.Get("已选中"):UiText.Get("点击选择工具"));
            }
            void Primary(Button button,bool active)=>System.Windows.Controls.Primitives.Selector.SetIsSelected(button,active);
            Primary(shapeButton,DrawingToolSelected && tools.SelectedIndex<2);Primary(lineButton,DrawingToolSelected && tools.SelectedIndex>=2 && tools.SelectedIndex<=4);
            textStyles.Visibility=tools.SelectedItem?.ToString()=="文字"?Visibility.Visible:Visibility.Collapsed;
            familyButton.Visibility=tools.SelectedItem?.ToString()=="文字"?Visibility.Visible:Visibility.Collapsed;
            colorButton.Visibility=tools.SelectedItem?.ToString()=="马赛克"?Visibility.Collapsed:Visibility.Visible;
            FrameworkElement[] ordered={fillToggle,textStyles,familyButton,fontButton,widthButton,colorButton,mosaicOptions};
            if(tools.SelectedItem?.ToString()=="马赛克")ordered=new FrameworkElement[] {fillToggle,textStyles,familyButton,fontButton,colorButton,mosaicOptions,widthButton};
            foreach(var control in ordered) { options.Children.Remove(control);options.Children.Add(control); }            mosaicOptions.Visibility=tools.SelectedItem?.ToString()=="马赛克"?Visibility.Visible:Visibility.Collapsed;
            fillToggle.Visibility=tools.SelectedIndex<2?Visibility.Visible:Visibility.Collapsed;
            fontButton.Visibility=tools.SelectedItem?.ToString() is "文字" or "标号"?Visibility.Visible:Visibility.Collapsed;
            widthButton.Visibility=tools.SelectedItem?.ToString() is "文字" or "标号"?Visibility.Collapsed:Visibility.Visible;
            fontButton.IsEnabled=tools.SelectedItem?.ToString() is "文字" or "标号";
            fontSizePicker.SelectedSize=(int)(tools.SelectedItem?.ToString()=="标号"?numberFontSize:annotationFontSize);
            widthButton.IsEnabled=tools.SelectedItem?.ToString() is not ("文字" or "标号");
        }
        void NormalizePropertyControls(DependencyObject parent)
        {
            foreach(var child in LogicalTreeHelper.GetChildren(parent))
            {
                if(child is Button button) { button.Height=32;button.FontSize=13;button.Padding=new Thickness(4);button.Margin=new Thickness(2);button.VerticalAlignment=VerticalAlignment.Center; }
                else if(child is DependencyObject node)NormalizePropertyControls(node);
            }
        }
        NormalizePropertyControls(settingsContent);
        refreshToolSelection = UpdateSelection;
        UpdateSelection();Divider();
        Closed+=(_,_)=>toolSettingsPopup.IsOpen=false;
    }
    private void Begin(object sender,MouseButtonEventArgs e)
    {
        if(e.OriginalSource is DependencyObject target) { for(DependencyObject? node=target;node!=null;node=VisualTreeHelper.GetParent(node))if(node==textEditor)return; }
        CommitText();SelectAnnotation(null);
        start=e.GetPosition(canvas);if(!new Rect(0,0,canvas.Width,canvas.Height).Contains(start))return; redo.Clear(); var tool=tools.SelectedItem?.ToString(); var thickness=double.Parse(widths.SelectedItem!.ToString()!);
        if(tool=="文字") { StartText(start);e.Handled=true;return; }
        if(tool=="标号")
        {
            var label=new TextBlock { Text=(number++).ToString(),Foreground=ColorBrush,FontFamily=new FontFamily("Microsoft YaHei UI"),FontSize=numberFontSize,FontWeight=FontWeights.Bold,FontStyle=FontStyles.Normal,Background=Brushes.Transparent,Margin=new Thickness(0) };
            Canvas.SetLeft(label,start.X); Canvas.SetTop(label,start.Y); canvas.Children.Add(label);MakeMovable(label); return;
        }
        drawing=tool switch { "椭圆"=>new Ellipse(),"直线" or "虚线"=>new Line(),"箭头" or "马赛克"=>new System.Windows.Shapes.Path(),"书写"=>new Polyline(),_=>new Rectangle() };
        drawing.Stroke=ColorBrush; drawing.StrokeThickness=thickness;
        if(tool is "矩形" or "椭圆")drawing.Fill=fillShapes?ColorBrush:Brushes.Transparent;
        if(tool=="马赛克") { if(recordingPixels!=null)original=recordingPixels();drawing.Stroke=null;drawing.Fill=CreateMosaicBrush();mosaicPoints.Clear();mosaicPoints.Add(start); }
        if(tool=="箭头") { drawing.Fill=ColorBrush;drawing.Stroke=null; }
        if(tool=="虚线")drawing.StrokeDashArray=new DoubleCollection { 4,3 };
        if(drawing is Polyline poly)poly.Points.Add(start);
        if(drawing is Line line) { line.X1=start.X; line.Y1=start.Y; line.X2=start.X; line.Y2=start.Y; }
        if(drawing is Rectangle || drawing is Ellipse) { drawing.Width=0;drawing.Height=0; Canvas.SetLeft(drawing,start.X); Canvas.SetTop(drawing,start.Y); }
        canvas.Children.Add(drawing);MakeMovable(drawing); canvas.CaptureMouse();
    }
    private void StartText(Point position)
    {
        double x=Math.Clamp(position.X,0,Math.Max(0,canvas.Width-24)),y=Math.Clamp(position.Y,0,Math.Max(0,canvas.Height-24));
        var editor=new TextBox { Text="",FontFamily=annotationFontFamily,FontSize=annotationFontSize,Foreground=ColorBrush,FontWeight=annotationBold?FontWeights.Bold:FontWeights.Normal,FontStyle=annotationItalic?FontStyles.Italic:FontStyles.Normal,AcceptsReturn=true,TextWrapping=TextWrapping.Wrap,Background=new SolidColorBrush(Color.FromArgb(90,25,25,25)),BorderBrush=Brushes.DeepSkyBlue,BorderThickness=new Thickness(1),Margin=new Thickness(0),Padding=new Thickness(0),MinWidth=Math.Min(120,canvas.Width-x),MaxWidth=canvas.Width-x,ToolTip=UiText.Get("输入文字；Enter 确认，Shift+Enter 换行，Esc 取消") };
        textEditor=editor;Canvas.SetLeft(editor,x);Canvas.SetTop(editor,y);canvas.Children.Add(editor);
        editor.PreviewKeyDown+=(_,e)=>
        {
            if(e.Key==Key.Escape) { textEditor=null;canvas.Children.Remove(editor);e.Handled=true;canvas.Focus(); }
            else if(e.Key==Key.Enter && !Keyboard.Modifiers.HasFlag(ModifierKeys.Shift)) { CommitText();e.Handled=true;canvas.Focus(); }
        };
        editor.LostKeyboardFocus+=(_,_)=> { if(textEditor==editor)CommitText(); };
        editor.Focus();Keyboard.Focus(editor);
    }
    private void CommitText()
    {
        var editor=textEditor;if(editor==null)return;textEditor=null;
        double x=Canvas.GetLeft(editor),y=Canvas.GetTop(editor);canvas.Children.Remove(editor);
        if(string.IsNullOrWhiteSpace(editor.Text))return;
        var label=new AnnotationText { HasOutline=annotationOutline,FontStyle=editor.FontStyle,Text=editor.Text,FontFamily=editor.FontFamily,FontSize=editor.FontSize,FontWeight=editor.FontWeight,Foreground=editor.Foreground,TextWrapping=TextWrapping.Wrap,MaxWidth=canvas.Width-x,Background=Brushes.Transparent,Margin=new Thickness(0),Padding=new Thickness(0) };
        Canvas.SetLeft(label,x);Canvas.SetTop(label,y);canvas.Children.Add(label);MakeMovable(label);redo.Clear();
    }    private void FinishDrawing()
    {
        var item=drawing;drawing=null;if(item==null)return;
        bool valid=item switch {
            Rectangle or Ellipse=>item.Width>=2 && item.Height>=2,
            Line line=>Math.Abs(line.X2-line.X1)>=2 || Math.Abs(line.Y2-line.Y1)>=2,
            System.Windows.Shapes.Path path=>path.Data!=null && !path.Data.IsEmpty(),
            Polyline line=>line.Points.Count>1,
            _=>true
        };
        if(valid)return;
        canvas.Children.Remove(item);
        if(undo.TryPeek(out var change) && change is Edit edit && edit.Item==item && !edit.Removed)undo.Pop();
        if(selectedAnnotation==item)SelectAnnotation(null);
    }    private void Move(object sender,MouseEventArgs e)
    {
        if(movingAnnotation!=null && canvas.IsMouseCaptured)
        {
            MoveAnnotation(e.GetPosition(canvas));e.Handled=true;return;
        }
        if(!canvas.IsMouseCaptured || drawing==null)return; var p=e.GetPosition(canvas); string? tool=tools.SelectedItem?.ToString();
        if(tool=="马赛克" && drawing is System.Windows.Shapes.Path mask) { UpdateMosaic(mask,p);return; }
        if(drawing is System.Windows.Shapes.Path arrow)arrow.Data=ArrowGeometry(start,p,drawing.StrokeThickness);
        else if(drawing is Line line) { line.X2=p.X; line.Y2=p.Y; }
        else if(drawing is Polyline poly)
        {
            if(tool=="书写")poly.Points.Add(p);
            else { var angle=Math.Atan2(p.Y-start.Y,p.X-start.X); const double size=16; poly.Points=new PointCollection { start,p,new(p.X-size*Math.Cos(angle-.5),p.Y-size*Math.Sin(angle-.5)),p,new(p.X-size*Math.Cos(angle+.5),p.Y-size*Math.Sin(angle+.5)) }; }
        }
        else
        {
            double left=Math.Min(start.X,p.X),top=Math.Min(start.Y,p.Y),w=Math.Abs(p.X-start.X),h=Math.Abs(p.Y-start.Y);
            Canvas.SetLeft(drawing,left); Canvas.SetTop(drawing,top); drawing.Width=w; drawing.Height=h;

        }
    }
    private Brush CreateMosaicBrush()
    {
        if(mosaicStyle=="纯色遮挡")return Brushes.Black;
        if(ReferenceEquals(cachedMosaicSource,original) && cachedMosaicStyle==mosaicStyle && cachedMosaicBrush!=null)return cachedMosaicBrush;
        BitmapSource source;
        if(mosaicStyle=="模糊")
        {
            var visual=new Image { Source=original,Width=original.PixelWidth,Height=original.PixelHeight,Stretch=Stretch.Fill,Effect=new System.Windows.Media.Effects.BlurEffect { Radius=18 } };
            visual.Measure(new Size(original.PixelWidth,original.PixelHeight));visual.Arrange(new Rect(0,0,original.PixelWidth,original.PixelHeight));
            var image=new RenderTargetBitmap(original.PixelWidth,original.PixelHeight,96,96,PixelFormats.Pbgra32);image.Render(visual);image.Freeze();source=image;
        }
        else source=new TransformedBitmap(original,new ScaleTransform(Math.Max(1d/original.PixelWidth,1d/12),Math.Max(1d/original.PixelHeight,1d/12)));
        cachedMosaicSource=original;cachedMosaicStyle=mosaicStyle;
        cachedMosaicBrush=new ImageBrush(source) { ViewportUnits=BrushMappingMode.Absolute,Viewport=new Rect(0,0,original.PixelWidth,original.PixelHeight),Stretch=Stretch.Fill,TileMode=TileMode.None };
        cachedMosaicBrush.Freeze();return cachedMosaicBrush;
    }
    private void UpdateMosaic(System.Windows.Shapes.Path mask,Point point)
    {
        point.X=Math.Clamp(point.X,0,canvas.Width);point.Y=Math.Clamp(point.Y,0,canvas.Height);
        RenderOptions.SetBitmapScalingMode(mask,mosaicStyle=="像素化"?BitmapScalingMode.NearestNeighbor:BitmapScalingMode.HighQuality);
        if(mosaicMode=="画笔")
        {
            mosaicPoints.Add(point);var path=new StreamGeometry();using(var context=path.Open()) { context.BeginFigure(start,false,false);context.PolyLineTo(mosaicPoints,true,false); }
            mask.Data=path.GetWidenedPathGeometry(new Pen(Brushes.Black,Math.Max(12,double.Parse(widths.SelectedItem!.ToString()!)*4)) { StartLineCap=PenLineCap.Round,EndLineCap=PenLineCap.Round,LineJoin=PenLineJoin.Round });
        }
        else
        {
            var bounds=new Rect(start,point);if(bounds.Width<2||bounds.Height<2) { mask.Data=Geometry.Empty;return; }
            mask.Data=mosaicMode=="椭圆"?new EllipseGeometry(bounds):new RectangleGeometry(bounds);
        }
    }    internal void MoveRegionTo(int x,int y)
    {
        if(CaptureData.Items.TryGetValue(original,out var data))UpdateCaptureRegion(x-data.X,y-data.Y,false);
    }
    internal bool HitsAnnotation(MouseEventArgs e)
    {
        var point=e.GetPosition(canvas);
        for(int i=canvas.Children.Count-1;i>=0;i--)
        {
            var child=canvas.Children[i];var inverse=child.TransformToAncestor(canvas).Inverse;
            if(inverse!=null && VisualTreeHelper.HitTest(child,inverse.Transform(point))!=null)return true;
        }
        return false;
    }
    internal void CancelPointerAction() { canvas.ReleaseMouseCapture();drawing=null;movingAnnotation=null; }
    internal void CancelUnfinishedDrawing() { if(drawing!=null)canvas.Children.Remove(drawing);CancelPointerAction(); }
    internal void PresentPin(BitmapSource image,Rect? bounds,Action<BitmapSource>? recognize)
    {
        if(InlinePinImage is Action<BitmapSource> replace)replace(image);else Pin(image,bounds,recognize);
    }
    private bool UpdateCaptureRegion(int dx,int dy,bool togglePointer)
    {
        if(!CaptureData.Items.TryGetValue(original,out var data))return false;
        return UpdateCaptureBounds(new Int32Rect(Math.Clamp(data.X+dx,0,data.Desktop.PixelWidth-data.Width),Math.Clamp(data.Y+dy,0,data.Desktop.PixelHeight-data.Height),data.Width,data.Height),togglePointer);
    }
    internal bool UpdateCaptureBounds(Int32Rect bounds,bool togglePointer=false)
    {
        if(!CaptureData.Items.TryGetValue(original,out var data) || bounds.X<0 || bounds.Y<0 || bounds.Width<2 || bounds.Height<2 || bounds.X+bounds.Width>data.Desktop.PixelWidth || bounds.Y+bounds.Height>data.Desktop.PixelHeight)return false;
        var next=new CaptureData {Desktop=data.Desktop,Cursor=data.Cursor,X=bounds.X,Y=bounds.Y,Width=bounds.Width,Height=bounds.Height,ScreenX=data.ScreenX,ScreenY=data.ScreenY,Show=togglePointer?!data.Show:data.Show};
        int movedX=next.X-data.X,movedY=next.Y-data.Y;
        if(inlineEditing)inlineWorkspace=new Rect(-next.X,-next.Y,next.Desktop.PixelWidth,next.Desktop.PixelHeight);
        foreach(UIElement annotation in canvas.Children)
        {
            var offset=annotation.RenderTransform as TranslateTransform;
            annotation.RenderTransform=new TranslateTransform((offset?.X ?? 0)-movedX,(offset?.Y ?? 0)-movedY);
        }
        var image=next.Render();CaptureData.Items.Add(image,next);original=image;canvas.Width=next.Width;canvas.Height=next.Height;canvas.Background=new ImageBrush(image);
        InlineBoundsChanged?.Invoke(new Int32Rect(next.X,next.Y,next.Width,next.Height));
        selectionOutline?.InvalidateVisual();return true;
    }    private Rect GetPinBounds()=>new Rect(canvas.PointToScreen(new Point(0,0)),canvas.PointToScreen(new Point(canvas.Width,canvas.Height)));
    private void PinCurrent(Action<BitmapSource> completed,Action<BitmapSource> present)
    {
        var result=Render();completed(result);HideToolSettings();Dismiss();present(result);
    }    private void MoveAnnotation(Point point)
    {
        if(movingAnnotation==null)return;
        double dx=point.X-dragStart.X,dy=point.Y-dragStart.Y;
        var workspace=inlineWorkspace ?? new Rect(0,0,canvas.Width,canvas.Height);
        dx=Math.Clamp(dx,workspace.Left-dragBounds.Left,Math.Max(workspace.Left-dragBounds.Left,workspace.Right-dragBounds.Right));
        dy=Math.Clamp(dy,workspace.Top-dragBounds.Top,Math.Max(workspace.Top-dragBounds.Top,workspace.Bottom-dragBounds.Bottom));
        movingAnnotation.RenderTransform=new TranslateTransform(dragOffset.X+dx,dragOffset.Y+dy);selectionOutline?.InvalidateVisual();
    }    private void MakeMovable(UIElement item)
    {
        undo.Push(new Edit(item,canvas.Children.IndexOf(item),false));redo.Clear();SelectAnnotation(item);
        if(item is FrameworkElement element)element.Cursor=Cursors.SizeAll;
        item.MouseLeftButtonDown+=(_,e)=>
        {
            if(drawing!=null)return;
            BeginAnnotationDrag(item,e.GetPosition(canvas));e.Handled=true;
        };
    }
    private void BeginAnnotationDrag(UIElement item,Point point)
    {
        CommitText();canvas.UpdateLayout();SelectAnnotation(item);canvas.Focus();Keyboard.Focus(canvas);
        movingAnnotation=item;dragStart=point;
        var transform=item.RenderTransform as TranslateTransform;
        dragOffset=new Point(transform?.X ?? 0,transform?.Y ?? 0);
        dragBounds=item.TransformToAncestor(canvas).TransformBounds(VisualTreeHelper.GetDescendantBounds(item));
        canvas.CaptureMouse();
    }
    internal bool HandleOutsideAnnotation(MouseButtonEventArgs e)=>TrySelectOutsideAnnotation(e.GetPosition(canvas));
    internal bool TrySelectOutsideAnnotation(Point point)
    {
        if(!inlineEditing || new Rect(0,0,canvas.Width,canvas.Height).Contains(point))return false;
        CommitText();canvas.UpdateLayout();
        for(int i=canvas.Children.Count-1;i>=0;i--)
        {
            var item=canvas.Children[i];var inverse=item.TransformToAncestor(canvas).Inverse;
            if(inverse!=null && VisualTreeHelper.HitTest(item,inverse.Transform(point))!=null)
            { BeginAnnotationDrag(item,point);return true; }
        }
        return false;
    }    internal static Geometry ArrowGeometry(Point start,Point end,double width)
    {
        Vector direction=end-start;double length=direction.Length;
        if(length<0.5)return Geometry.Empty;
        direction.Normalize();var normal=new Vector(-direction.Y,direction.X);
        double head=Math.Min(length*0.65,Math.Max(12,width*3.2));
        double half=Math.Min(width/2,length/8),wing=Math.Min(Math.Max(5,width*1.7),length*0.4);
        Point neck=end-direction*head;
        var geometry=new StreamGeometry();
        using(var context=geometry.Open())
        {
            context.BeginFigure(start+normal*half,true,true);
            context.PolyLineTo(new[] { neck+normal*half,neck+normal*wing,end,neck-normal*wing,neck-normal*half,start-normal*half },true,false);
        }
        geometry.Freeze();return geometry;
    }    private void SelectAnnotation(UIElement? item)
    {
        selectedAnnotation=item;
        if(selectionOutline==null && recordingPixels==null)
        {
            var layer=System.Windows.Documents.AdornerLayer.GetAdornerLayer(canvas);
            if(layer!=null) { selectionOutline=new SelectionOutline(canvas,()=>selectedAnnotation);layer.Add(selectionOutline); }
        }
        selectionOutline?.InvalidateVisual();
    }
    private void DeleteSelected()
    {
        var item=selectedAnnotation;if(item==null)return;
        int index=canvas.Children.IndexOf(item);if(index<0) { SelectAnnotation(null);return; }
        canvas.ReleaseMouseCapture();movingAnnotation=null;drawing=null;
        canvas.Children.Remove(item);undo.Push(new Edit(item,index,true));redo.Clear();SelectAnnotation(null);
    }
    internal void Undo()
    {
        CommitText();SelectAnnotation(null);
        if(!undo.TryPop(out var change))return;
        if(change is CropEdit crop)ApplyCropImage(crop.Before,-crop.X,-crop.Y,crop.ClippedBefore);
        else if(change is Edit edit) { if(edit.Removed)canvas.Children.Insert(Math.Min(edit.Index,canvas.Children.Count),edit.Item);else canvas.Children.Remove(edit.Item); }
        redo.Push(change);
    }
    internal void Redo()
    {
        SelectAnnotation(null);if(!redo.TryPop(out var change))return;
        if(change is CropEdit crop)ApplyCropImage(crop.After,crop.X,crop.Y,true);
        else if(change is Edit edit) { if(edit.Removed)canvas.Children.Remove(edit.Item);else canvas.Children.Insert(Math.Min(edit.Index,canvas.Children.Count),edit.Item); }
        undo.Push(change);
    }
    private sealed class SelectionOutline : System.Windows.Documents.Adorner
    {
        private readonly Func<UIElement?> selected;
        public SelectionOutline(UIElement canvas,Func<UIElement?> selected):base(canvas) { this.selected=selected;IsHitTestVisible=false; }
        protected override void OnRender(DrawingContext context)
        {
            var item=selected();if(item==null || !((Canvas)AdornedElement).Children.Contains(item))return;
            var bounds=item.TransformToAncestor(AdornedElement).TransformBounds(VisualTreeHelper.GetDescendantBounds(item));
            if(bounds.IsEmpty)return;bounds.Inflate(3,3);
            context.DrawRectangle(null,new Pen(Brushes.DeepSkyBlue,1) { DashStyle=DashStyles.Dash },bounds);
        }
    }    private BitmapSource Render() { ConfirmCrop(); CommitText(); canvas.UpdateLayout(); var bitmap=new RenderTargetBitmap((int)canvas.Width,(int)canvas.Height,96,96,PixelFormats.Pbgra32); bitmap.Render(canvas); bitmap.Freeze(); return bitmap; }
    [System.Runtime.InteropServices.DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr handle,IntPtr after,int x,int y,int width,int height,uint flags);
    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
    private struct NativeBounds { public int Left,Top,Right,Bottom; }
    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
    private struct TrackLimits { public System.Drawing.Point Reserved,MaxSize,MaxPosition,MinTrack,MaxTrack; }
    [System.Runtime.InteropServices.DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr handle,out NativeBounds bounds);
    internal static bool MovePinnedWindow(Window window,Key key)
    {
        int dx=key==Key.Left?-1:key==Key.Right?1:0,dy=key==Key.Up?-1:key==Key.Down?1:0;
        if(dx==0 && dy==0)return false;
        var handle=new System.Windows.Interop.WindowInteropHelper(window).Handle;
        if(handle==IntPtr.Zero || !GetWindowRect(handle,out var bounds))return false;
        // Native screen coordinates keep each step at one physical pixel under any DPI.
        return SetWindowPos(handle,IntPtr.Zero,bounds.Left+dx,bounds.Top+dy,0,0,0x0001|0x0004|0x0010);
    }
    internal static bool ShouldMovePinned(bool drawingToolSelected,bool annotationHit)=>!drawingToolSelected && !annotationHit;
    internal static bool ShouldExitPinnedEditing(bool editing,bool typing)=>editing && !typing;
    internal static bool PositionDraggedPin(Window window,System.Drawing.Point cursor,System.Drawing.Point grabOffset)
    {
        var hwnd=new System.Windows.Interop.WindowInteropHelper(window).Handle;
        return SetWindowPos(hwnd,IntPtr.Zero,cursor.X-grabOffset.X,cursor.Y-grabOffset.Y,0,0,0x0001|0x0004|0x0010);
    }
    public static void Pin(BitmapSource image,Rect? screenBounds=null,Action<BitmapSource>? recognize=null)
    {
        BitmapSource currentImage=image;
        var picture=new Image { Source=currentImage, Stretch=Stretch.Uniform,Focusable=true };
        var chrome=new PinnedChrome(picture);const double padding=PinnedChrome.Inset*2;
        var work=SystemParameters.WorkArea;
        double factor=Math.Min(1,Math.Min(work.Width*0.75/image.PixelWidth,work.Height*0.75/image.PixelHeight));
        var window=new Window { Title=UiText.Get("截图贴图 · 方向键微调 · 拖动移动 · 滚轮缩放 · 右键菜单 · Esc 关闭"), Content=chrome,AllowsTransparency=true,Background=Brushes.Transparent, Width=Math.Max(40,image.PixelWidth*factor)+padding, Height=Math.Max(40,image.PixelHeight*factor)+padding, MinWidth=40+padding,MinHeight=40+padding,Topmost=true,WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.NoResize,ShowInTaskbar=false,WindowStartupLocation=WindowStartupLocation.CenterScreen };
        System.Drawing.Point? dragOffset=null;
        void BeginPinDrag()
        {
            var hwnd=new System.Windows.Interop.WindowInteropHelper(window).Handle;
            var cursor=System.Windows.Forms.Cursor.Position;
            if(GetWindowRect(hwnd,out var rect) && window.CaptureMouse())
                dragOffset=new System.Drawing.Point(cursor.X-rect.Left,cursor.Y-rect.Top);
        }
        window.PreviewMouseMove+=(_,e)=>
        {
            if(dragOffset is not System.Drawing.Point offset)return;
            if(e.LeftButton==MouseButtonState.Pressed)
                PositionDraggedPin(window,System.Windows.Forms.Cursor.Position,offset);
            else window.ReleaseMouseCapture();
            e.Handled=true;
        };
        window.PreviewMouseLeftButtonUp+=(_,e)=>
        {
            if(dragOffset==null)return;
            window.ReleaseMouseCapture();
            e.Handled=true;
        };
        window.LostMouseCapture+=(_,_)=>dragOffset=null;
        picture.MouseLeftButtonDown+=(_,e)=> { window.Activate();picture.Focus();Keyboard.Focus(picture);BeginPinDrag();e.Handled=true; };
        double targetWidth=window.Width-padding,targetHeight=window.Height-padding;
        double thumbnailScale=targetWidth/image.PixelWidth;
        window.MinWidth=padding+1;
        window.MinHeight=padding+1;
        // WPF uses the native track size limit when measuring the window.
        // Let a pinned image extend past the monitor at its original resolution.
        window.MaxWidth=Math.Max(work.Width+padding,image.PixelWidth+padding);
        window.MaxHeight=Math.Max(work.Height+padding,image.PixelHeight+padding);
        window.SourceInitialized+=(_,_) =>
        {
            var source=(System.Windows.Interop.HwndSource)PresentationSource.FromVisual(window);
            source.AddHook((IntPtr hwnd,int message,IntPtr wParam,IntPtr lParam,ref bool handled) =>
            {
                if(message==0x24) // WM_GETMINMAXINFO: Windows supplies screen-sized maximum track dimensions.
                {
                    var limits=System.Runtime.InteropServices.Marshal.PtrToStructure<TrackLimits>(lParam);
                    var dpi=VisualTreeHelper.GetDpi(window);
                    limits.MaxTrack.X=Math.Max(limits.MaxTrack.X,(int)Math.Ceiling(window.MaxWidth*dpi.DpiScaleX));
                    limits.MaxTrack.Y=Math.Max(limits.MaxTrack.Y,(int)Math.Ceiling(window.MaxHeight*dpi.DpiScaleY));
                    System.Runtime.InteropServices.Marshal.StructureToPtr(limits,lParam,false);
                }
                return IntPtr.Zero;
            });
        };
        var resizeTimer=new System.Windows.Threading.DispatcherTimer(System.Windows.Threading.DispatcherPriority.Background) { Interval=TimeSpan.FromMilliseconds(24) };
        var qualityTimer=new System.Windows.Threading.DispatcherTimer { Interval=TimeSpan.FromMilliseconds(180) };
        qualityTimer.Tick+=(_,_)=> { qualityTimer.Stop(); RenderOptions.SetBitmapScalingMode(picture,BitmapScalingMode.HighQuality); };
        var zoomLabel=new TextBlock { Foreground=Brushes.White, FontSize=14 };
        var zoomBadge=new Border
        {
            HorizontalAlignment=HorizontalAlignment.Left, VerticalAlignment=VerticalAlignment.Top,
            Margin=new Thickness(PinnedChrome.Inset+4,PinnedChrome.Inset+4,0,0),
            Background=Brushes.Black, CornerRadius=new CornerRadius(4), Padding=new Thickness(8,3,8,3),
            IsHitTestVisible=false, Visibility=Visibility.Collapsed, Child=zoomLabel
        };
        chrome.Children.Add(zoomBadge);
        Panel.SetZIndex(zoomBadge,8);
        var zoomTimer=new System.Windows.Threading.DispatcherTimer { Interval=TimeSpan.FromMilliseconds(850) };
        zoomTimer.Tick+=(_,_)=> { zoomTimer.Stop(); zoomBadge.Visibility=Visibility.Collapsed; };
        void ShowZoom(double scale)
        {
            zoomLabel.Text=scale.ToString("0.#%");
            zoomBadge.Visibility=Visibility.Visible;
            zoomTimer.Stop();
            zoomTimer.Start();
        }
        void ApplySize()
        {
            var dpi=VisualTreeHelper.GetDpi(window);
            double left=window.Left,top=window.Top;
            chrome.SetImageSize(targetWidth,targetHeight);
            window.Width=Math.Ceiling((targetWidth+padding)*dpi.DpiScaleX)/dpi.DpiScaleX;
            window.Height=Math.Ceiling((targetHeight+padding)*dpi.DpiScaleY)/dpi.DpiScaleY;
            window.Left=left;window.Top=top;
        }
        resizeTimer.Tick+=(_,_)=>
        {
            resizeTimer.Stop();
            ApplySize();
            qualityTimer.Stop();qualityTimer.Start();
        };
        window.SizeToContent=SizeToContent.Manual;
        picture.MouseWheel+=(_,e)=>
        {
            e.Handled=true;
            double f=Math.Pow(1.1,e.Delta/120d);
            var dpi=VisualTreeHelper.GetDpi(window);
            double originalScale=1/dpi.DpiScaleX;
            double min=Math.Min(thumbnailScale,Math.Min(originalScale,Math.Max(40d/currentImage.PixelWidth,40d/currentImage.PixelHeight)));
            double max=Math.Max(originalScale,Math.Min(work.Width/currentImage.PixelWidth,work.Height/currentImage.PixelHeight));
            double previous=targetWidth/currentImage.PixelWidth;
            double scale=Math.Clamp(previous*f,min,max);
            if ((previous-originalScale)*(scale-originalScale)<0) scale=originalScale;
            double nextWidth=currentImage.PixelWidth*scale,nextHeight=currentImage.PixelHeight*scale;
            ShowZoom(nextWidth*dpi.DpiScaleX/currentImage.PixelWidth);
            // Wheel events at either limit must not schedule layout or change rendering quality.
            if(Math.Abs(nextWidth-targetWidth)<0.01 && Math.Abs(nextHeight-targetHeight)<0.01)return;
            targetWidth=nextWidth;targetHeight=nextHeight;
            RenderOptions.SetBitmapScalingMode(picture,BitmapScalingMode.LowQuality);
            if(!resizeTimer.IsEnabled)resizeTimer.Start();
        };
        EditorWindow? activeEditor=null;MenuItem? editingItem=null;
        void CloseEditing()
        {
            var current=activeEditor;activeEditor=null;chrome.CloseEditor();
            if(current!=null) { current.HideToolSettings();current.InlineClose=null;current.Close(); }
            if(editingItem?.IsChecked==true)editingItem.IsChecked=false;
        }
        void CommitAndCloseEditing()
        {
            var current=activeEditor;
            if(current!=null) { current.CancelUnfinishedDrawing();currentImage=current.Export();picture.Source=currentImage; }
            CloseEditing();
        }
        void OpenEditing()
        {
            if(activeEditor!=null)return;
            chrome.CloseEditor();
            var current=new EditorWindow(currentImage,updated=> { currentImage=updated;picture.Source=currentImage;CloseEditing(); },recognize ?? (_=>{}),new[] { currentImage });
            activeEditor=current;current.InlineClose=CloseEditing;
            current.InlineEscape=CommitAndCloseEditing;
            current.InlinePinImage=updated=> { currentImage=updated;picture.Source=currentImage; };
            current.InlineCropChanged=(dx,dy,w,h)=>{
                double scale=targetWidth/currentImage.PixelWidth;
                targetWidth=w*scale;targetHeight=h*scale;
                window.Left+=dx*scale;window.Top+=dy*scale;
                ApplySize();
                currentImage=current.Export();picture.Source=currentImage;
                chrome.RefreshToolbarPosition();
            };
            var surface=current.DetachSurface();
            var handle=new System.Windows.Interop.WindowInteropHelper(window).Handle;double availableWidth=SystemParameters.WorkArea.Width-24;
            if(handle!=IntPtr.Zero && GetWindowRect(handle,out var rect))
            {
                var screen=System.Windows.Forms.Screen.FromPoint(new System.Drawing.Point((rect.Left+rect.Right)/2,(rect.Top+rect.Bottom)/2));double scale=CaptureWindow.GetDpi(screen)/96d;
                availableWidth=Math.Max(240,screen.WorkingArea.Width/scale-24);
            }
            chrome.MeasureEditorToolbar(current.InlineBar,availableWidth);
            chrome.ShowEditor(surface,e=>
            {
                if(current.Cropping || !ShouldMovePinned(current.DrawingToolSelected,current.HitsAnnotation(e)))return false;
                current.CancelPointerAction();BeginPinDrag();return true;
            },(_,e)=>current.InlineKeys(window,e));
        }
        window.LocationChanged+=(_,_)=> { chrome.RefreshToolbarPosition();activeEditor?.RefreshToolSettingsPosition(); };
        window.PreviewKeyDown+=(_,e)=>
        {
            if(activeEditor?.HandleCropKey(e)==true)return;
            if(e.Key!=Key.Escape || !ShouldExitPinnedEditing(activeEditor!=null,CaptureKeys.Typing()))return;
            CommitAndCloseEditing();e.Handled=true;
        };
        window.Closed+=(_,_)=> { resizeTimer.Stop();qualityTimer.Stop();zoomTimer.Stop();CloseEditing(); };
        var menu=new ContextMenu();
        void Item(string title,Action action) { var item=new MenuItem { Header=UiText.Get(title), Icon=Icons.Glyph(Icons.Name(title) ?? "info",16) }; item.Click+=(_,_)=> { try { action(); } catch(Exception ex) { MessageBox.Show(ex.Message,UiText.Get("贴图操作失败")); } }; menu.Items.Add(item); }
        Item("复制图片",()=>Clipboard.SetImage(currentImage));
        editingItem=new MenuItem { Header=UiText.Get("显示编辑操作栏"),ToolTip=UiText.Get("按 Esc 退出标注，再拖动贴图移动位置。"),Icon=Icons.Glyph(Icons.Name("编辑") ?? "edit",16),IsCheckable=true };editingItem.Click+=(_,_)=> { if(editingItem.IsChecked)OpenEditing();else CloseEditing(); };menu.Items.Add(editingItem);
        var topmost=new MenuItem { Header=UiText.Get("保持置顶"),IsCheckable=true,IsChecked=true };topmost.Checked+=(_,_)=>window.Topmost=true;topmost.Unchecked+=(_,_)=>window.Topmost=false;menu.Items.Add(topmost);
        var shadow=new MenuItem { Header=UiText.Get("显示边框和阴影"),IsCheckable=true,IsChecked=true };shadow.Checked+=(_,_)=>chrome.SetVisible(true);shadow.Unchecked+=(_,_)=>chrome.SetVisible(false);menu.Items.Add(shadow);
        var opacityMenu=new MenuItem { Header=UiText.Get("透明度"), Icon=Icons.Glyph("blur",16) };
        var opacityOptions=new List<(double Value,Border Row)>();
        var opacityPopup=new System.Windows.Controls.Primitives.Popup { PlacementTarget=opacityMenu, Placement=System.Windows.Controls.Primitives.PlacementMode.Right, AllowsTransparency=true, StaysOpen=true };
        TransientPopup.Track(opacityPopup, window, menu:menu);
        var opacityList=new StackPanel { MinWidth=88 };
        opacityPopup.Child=new Border { Background=Palette.Field, BorderThickness=new Thickness(0), CornerRadius=new CornerRadius(6), Padding=new Thickness(3), Child=opacityList };
        void HighlightOpacity(double value)
        {
            foreach(var entry in opacityOptions)
            {
                bool selected=Math.Abs(entry.Value-value)<0.001;
                entry.Row.Background=selected?Palette.Selected:Palette.Field;
                if(entry.Row.Child is TextBlock label)label.Foreground=selected?Palette.Accent:Palette.Text;
            }
        }
        foreach(double value in new[] { .25,.5,.75,1d })
        {
            string label=$"{value*100:0}%";
            var row=new Border { CornerRadius=new CornerRadius(6), Padding=new Thickness(12,6,12,6), Margin=new Thickness(0,1,0,1), Cursor=Cursors.Hand };
            row.Child=new TextBlock { Text=label, Foreground=Palette.Text, VerticalAlignment=VerticalAlignment.Center };
            row.MouseEnter+=(_,_)=> { if(Math.Abs(window.Opacity-value)>=0.001)row.Background=Palette.Hover; };
            row.MouseLeave+=(_,_)=>HighlightOpacity(window.Opacity);
            row.MouseLeftButtonUp+=(_,e)=> { window.Opacity=value;HighlightOpacity(value);opacityPopup.IsOpen=false;menu.IsOpen=false;e.Handled=true; };
            opacityOptions.Add((value,row));opacityList.Children.Add(row);
        }
        HighlightOpacity(window.Opacity);
        opacityMenu.MouseEnter+=(_,_)=> { HighlightOpacity(window.Opacity);opacityPopup.IsOpen=true; };
        opacityMenu.PreviewMouseLeftButtonDown+=(_,e)=> { HighlightOpacity(window.Opacity);opacityPopup.IsOpen=true;e.Handled=true; };
        opacityMenu.PreviewKeyDown+=(_,e)=> { if(e.Key is Key.Enter or Key.Space or Key.Right) { HighlightOpacity(window.Opacity);opacityPopup.IsOpen=true;e.Handled=true; } };
        menu.Closed+=(_,_)=>opacityPopup.IsOpen=false;
        menu.Items.Add(opacityMenu);
        Item("恢复原始大小",()=> {
            var dpi=VisualTreeHelper.GetDpi(window);
            targetWidth=currentImage.PixelWidth/dpi.DpiScaleX;
            targetHeight=currentImage.PixelHeight/dpi.DpiScaleY;
            ShowZoom(1);
            resizeTimer.Start();
        });
        Item("关闭贴图（Esc）",window.Close); picture.ContextMenu=menu;
        window.KeyDown+=(_,e)=> { if(Keyboard.Modifiers==ModifierKeys.None && MovePinnedWindow(window,e.Key)) { e.Handled=true;return; } if(e.Key==Key.Escape) { window.Close();e.Handled=true; } else if(e.Key==Key.C && Keyboard.Modifiers==ModifierKeys.Control) { Clipboard.SetImage(currentImage);e.Handled=true; } };
        window.Opacity=0;
        window.WindowStartupLocation=WindowStartupLocation.Manual;
        window.Show();
        {
            var anchor=screenBounds is Rect bounds
                ? new System.Drawing.Point((int)Math.Round(bounds.X),(int)Math.Round(bounds.Y))
                : System.Windows.Forms.Cursor.Position;
            var screen=System.Windows.Forms.Screen.FromPoint(anchor);
            var area=screen.WorkingArea;
            double scale=CaptureWindow.GetDpi(screen)/96d;
            int inset=(int)Math.Ceiling(PinnedChrome.Inset*scale);
            int availableWidth=Math.Max(1,area.Width-2*inset-2);
            int availableHeight=Math.Max(1,area.Height-2*inset-2);
            double fit=Math.Min(1,Math.Min((double)availableWidth/image.PixelWidth,(double)availableHeight/image.PixelHeight));
            int w=Math.Max(1,(int)Math.Floor(image.PixelWidth*fit));
            int h=Math.Max(1,(int)Math.Floor(image.PixelHeight*fit));
            int left=screenBounds.HasValue?anchor.X-inset:area.Left+(area.Width-w)/2-inset;
            int top=screenBounds.HasValue?anchor.Y-inset:area.Top+(area.Height-h)/2-inset;
            if(fit<1 || !screenBounds.HasValue)
            {
                left=Math.Clamp(left,area.Left,area.Right-w-2*inset);
                top=Math.Clamp(top,area.Top,area.Bottom-h-2*inset);
            }
            SetWindowPos(new System.Windows.Interop.WindowInteropHelper(window).Handle,new IntPtr(-1),left,top,w+2*inset,h+2*inset,0x10);
            targetWidth=image.PixelWidth*fit/scale;
            targetHeight=image.PixelHeight*fit/scale;
            thumbnailScale=targetWidth/image.PixelWidth;
            ApplySize();
        }
        window.Opacity=1;window.Activate();
    }
}
