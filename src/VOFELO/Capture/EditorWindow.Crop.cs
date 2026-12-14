using System;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace VOFELO;

public sealed partial class EditorWindow
{
    private sealed record CropEdit(BitmapSource Before,BitmapSource After,int X,int Y,bool ClippedBefore):Change;
    private Button cropButton=null!;
    private CropBorder? cropFrame;
    private Point cropStart;
    private Int32Rect dragBox;
    private int cropHandle=-1;
    internal bool Cropping { get; private set; }
    internal IReadOnlyList<Rect>? CropWindows { get; set; }
    private bool followCropPointer;
    internal Action<int,int,int,int>? InlineCropChanged;

    private void AddCropTool(Panel bar)
    {
        cropButton=Icons.Button("裁剪",true);
        cropButton.ToolTip=UiText.Get("裁剪：拖动边框调整范围，Enter 应用，Esc 取消");
        bar.Children.Add(cropButton);
        cropButton.Click+=(_,_)=>{
            if(Cropping) { ConfirmCrop();return; }
            if(original.PixelWidth<2 || original.PixelHeight<2)return;
            CommitText();
            CancelUnfinishedDrawing();
            SelectAnnotation(null);
            DrawingToolSelected=false;
            refreshToolSelection();
            HideToolSettings();
            Cropping=true;
            followCropPointer=CropWindows!=null;
            cropFrame=new CropBorder(original.PixelWidth,original.PixelHeight);
            canvas.Children.Add(cropFrame);
            Panel.SetZIndex(cropFrame,int.MaxValue);
            Selector.SetIsSelected(cropButton,true);
            canvas.Cursor=Cursors.Arrow;
            canvas.Focus();
        };
        bar.AddHandler(ButtonBase.ClickEvent,new RoutedEventHandler((_,e)=>{
            if(e.OriginalSource!=cropButton)CancelCrop();
        }),true);
    }

    internal bool CancelCrop()
    {
        if(!Cropping)return false;
        Cropping=false;
        cropHandle=-1;
        if(cropFrame!=null)canvas.Children.Remove(cropFrame);
        cropFrame=null;
        if(canvas.IsMouseCaptured)canvas.ReleaseMouseCapture();
        canvas.ClearValue(CursorProperty);
        Selector.SetIsSelected(cropButton,false);
        return true;
    }

    private void ConfirmCrop()
    {
        if(cropFrame==null)return;
        var box=cropFrame.Bounds;
        CancelCrop();
        CropTo(new Rect(box.X,box.Y,box.Width,box.Height));
    }

    internal bool HandleCropKey(KeyEventArgs e)
    {
        if(!Cropping)return false;
        if(e.Key==Key.Escape)CancelCrop();
        else if(e.Key==Key.Enter)ConfirmCrop();
        else if(e.Key==Key.G && Keyboard.Modifiers==ModifierKeys.None && InlineRecord!=null)
        { ConfirmCrop();InlineRecord(); }
        else if(e.Key==Key.L && Keyboard.Modifiers==ModifierKeys.None && InlineLongScreenshot!=null)
        {
            ConfirmCrop();
            InlineLongScreenshot();
        }
        e.Handled=true;
        return true;
    }

    private void DragCrop(Point end)
    {
        if(cropFrame==null || cropHandle<0)return;
        cropFrame.Bounds=SelectionGeometry.Resize(dragBox,cropHandle,(int)Math.Round(end.X-cropStart.X),
            (int)Math.Round(end.Y-cropStart.Y),original.PixelWidth,original.PixelHeight);
        cropFrame.InvalidateVisual();
    }

    private bool StartCropDrag(Point point)
    {
        if(cropFrame==null)return false;
        RecommendCrop(point);
        followCropPointer=false;
        cropStart=point;
        cropHandle=cropFrame.HitEdge(point);
        dragBox=cropFrame.Bounds;
        return cropHandle>=0;
    }

    private void RecommendCrop(Point point)
    {
        if(!followCropPointer || cropFrame==null || CropWindows==null)return;
        CaptureData.Items.TryGetValue(original,out var data);
        var viewport=new Rect(data?.X??0,data?.Y??0,original.PixelWidth,original.PixelHeight);
        var pixel=new Point(viewport.X+point.X,viewport.Y+point.Y);
        if(!viewport.Contains(pixel))return;
        var candidate=viewport;
        foreach(var window in CropWindows)
        {
            if(!window.Contains(pixel))continue;
            var visible=Rect.Intersect(window,viewport);
            if(visible.Width<2 || visible.Height<2)continue;
            candidate=visible;
            break;
        }
        var bounds=new Int32Rect((int)(candidate.X-viewport.X),(int)(candidate.Y-viewport.Y),(int)candidate.Width,(int)candidate.Height);
        if(bounds==cropFrame.Bounds)return;
        cropFrame.Bounds=bounds;
        cropFrame.InvalidateVisual();
    }

    private void AttachCropInput()
    {
        canvas.PreviewMouseLeftButtonDown+=(_,e)=>{
            if(cropFrame==null)return;
            if(StartCropDrag(e.GetPosition(canvas)))canvas.CaptureMouse();
            e.Handled=true;
        };
        canvas.PreviewMouseMove+=(_,e)=>{
            if(cropFrame==null)return;
            var point=e.GetPosition(canvas);
            RecommendCrop(point);
            DragCrop(point);
            int hit=cropHandle>=0?cropHandle:cropFrame.HitEdge(point);
            canvas.Cursor=hit switch { 0 or 4=>Cursors.SizeNWSE,2 or 6=>Cursors.SizeNESW,1 or 5=>Cursors.SizeNS,3 or 7=>Cursors.SizeWE,_=>Cursors.Arrow };
            e.Handled=true;
        };
        canvas.PreviewMouseLeftButtonUp+=(_,e)=>{
            if(cropFrame==null)return;
            DragCrop(e.GetPosition(canvas));
            cropHandle=-1;
            if(canvas.IsMouseCaptured)canvas.ReleaseMouseCapture();
            e.Handled=true;
        };
        canvas.LostMouseCapture+=(_,_)=>cropHandle=-1;
    }

    private void CropTo(Rect box)
    {
        box.Intersect(new Rect(0,0,original.PixelWidth,original.PixelHeight));
        if(box.IsEmpty || box.Width<2 || box.Height<2)return;
        int x=(int)Math.Floor(box.Left),y=(int)Math.Floor(box.Top);
        var bounds=new Int32Rect(x,y,(int)Math.Ceiling(box.Right)-x,(int)Math.Ceiling(box.Bottom)-y);
        if(bounds.Width==original.PixelWidth && bounds.Height==original.PixelHeight)return;
        var cropped=new CroppedBitmap(original,bounds);
        cropped.Freeze();
        if(CaptureData.Items.TryGetValue(original,out var data))
            CaptureData.Items.Add(cropped,new CaptureData { Desktop=data.Desktop,Cursor=data.Cursor,X=data.X+x,Y=data.Y+y,
                ScreenX=data.ScreenX,ScreenY=data.ScreenY,Width=bounds.Width,Height=bounds.Height,Show=data.Show });
        undo.Push(new CropEdit(original,cropped,x,y,canvas.ClipToBounds));
        redo.Clear();
        ApplyCropImage(cropped,x,y,true);
    }

    private void ApplyCropImage(BitmapSource image,int dx,int dy,bool clip)
    {
        if(CaptureData.Items.TryGetValue(image,out var data) && CaptureData.Items.TryGetValue(original,out var before))
        {
            dx=data.X-before.X;dy=data.Y-before.Y;
            if(inlineEditing)inlineWorkspace=new Rect(-data.X,-data.Y,data.Desktop.PixelWidth,data.Desktop.PixelHeight);
        }
        foreach(UIElement item in canvas.Children)
        {
            var offset=item.RenderTransform as TranslateTransform;
            item.RenderTransform=new TranslateTransform((offset?.X??0)-dx,(offset?.Y??0)-dy);
        }
        original=image;
        canvas.Width=image.PixelWidth;canvas.Height=image.PixelHeight;
        canvas.ClipToBounds=clip;
        canvas.Background=new ImageBrush(image);
        if(InlineBoundsChanged!=null && data!=null)
            InlineBoundsChanged(new Int32Rect(data.X,data.Y,data.Width,data.Height));
        else InlineCropChanged?.Invoke(dx,dy,image.PixelWidth,image.PixelHeight);
    }
}
