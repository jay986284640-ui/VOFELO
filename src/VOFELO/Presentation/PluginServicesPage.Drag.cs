using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace VOFELO;

internal sealed partial class PluginServicesPage
{
    private readonly ScrollViewer pluginViewport = new() { VerticalScrollBarVisibility = ScrollBarVisibility.Auto };
    private Border? pressedRow;
    private Border? placeholder;
    private Point pressPosition;
    private Point grabOffset;

    private void BeginRowDrag(object sender, MouseButtonEventArgs e)
    {
        if (sender is not Border row || HasButtonAncestor(e.OriginalSource as DependencyObject)) return;
        // Capture on the page so moving the row to the overlay cannot interrupt the gesture.
        if (!CaptureMouse()) return;
        pressedRow = row;
        pressPosition = e.GetPosition(dragOverlayCanvas);
        grabOffset = e.GetPosition(row);
        e.Handled = true;
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        if (pressedRow is not { } row) return;
        if (e.LeftButton != MouseButtonState.Pressed)
        {
            EndRowDrag();
            return;
        }

        var pointer = e.GetPosition(dragOverlayCanvas);
        if (placeholder == null)
        {
            var delta = pointer - pressPosition;
            if (Math.Abs(delta.X) < SystemParameters.MinimumHorizontalDragDistance &&
                Math.Abs(delta.Y) < SystemParameters.MinimumVerticalDragDistance) return;

            Focus();
            int index = rows.Children.IndexOf(row);
            placeholder = new Border { Height = row.ActualHeight, Margin = row.Margin, Background = Palette.Selected, CornerRadius = row.CornerRadius };
            row.Width = row.ActualWidth;
            row.Height = row.ActualHeight;
            row.Margin = new Thickness(0);
            row.RenderTransform = Transform.Identity;
            rows.Children.RemoveAt(index);
            rows.Children.Insert(index, placeholder);
            dragOverlayCanvas.Children.Add(row);
        }

        Canvas.SetLeft(row, pointer.X - grabOffset.X);
        Canvas.SetTop(row, pointer.Y - grabOffset.Y);
        e.Handled = true;
    }

    protected override void OnMouseLeftButtonUp(MouseButtonEventArgs e)
    {
        base.OnMouseLeftButtonUp(e);
        if (pressedRow?.Tag is not PluginInstance source) return;
        Border? target = null;
        bool append = false;
        if (placeholder != null && new Rect(dragOverlayCanvas.RenderSize).Contains(e.GetPosition(dragOverlayCanvas)))
        {
            if (new Rect(pluginViewport.RenderSize).Contains(e.GetPosition(pluginViewport)))
                target = rows.Children.OfType<Border>().FirstOrDefault(row => new Rect(row.RenderSize).Contains(e.GetPosition(row)));
            append = target == null;
        }

        EndRowDrag();
        e.Handled = true;
        var services = catalog.Services;
        int from = services.IndexOf(source);
        int to = target?.Tag is PluginInstance other ? services.IndexOf(other) :
            append ? services.FindLastIndex(plugin => plugin.Kind == source.Kind) : -1;
        if (from < 0 || to < 0 || from == to) return;
        var original = services.ToArray();
        if (append)
        {
            services.RemoveAt(from);
            services.Insert(to, source);
        }
        else
        {
            (services[from], services[to]) = (services[to], services[from]);
        }
        try { catalog.Save(); }
        catch (Exception ex)
        {
            services.Clear();
            services.AddRange(original);
            status.Text = ex.Message;
            return;
        }
        Refresh();
    }

    protected override void OnPreviewMouseWheel(MouseWheelEventArgs e)
    {
        base.OnPreviewMouseWheel(e);
        if (placeholder == null) return;
        pluginViewport.ScrollToVerticalOffset(pluginViewport.VerticalOffset - e.Delta);
        e.Handled = true;
    }

    protected override void OnPreviewKeyDown(KeyEventArgs e)
    {
        base.OnPreviewKeyDown(e);
        if (pressedRow == null || e.Key != Key.Escape) return;
        EndRowDrag();
        e.Handled = true;
    }

    protected override void OnLostMouseCapture(MouseEventArgs e)
    {
        base.OnLostMouseCapture(e);
        if (ReferenceEquals(e.OriginalSource, this)) EndRowDrag();
    }

    private void EndRowDrag()
    {
        if (pressedRow is not { } row) return;
        pressedRow = null;
        if (placeholder is { } slot)
        {
            placeholder = null;
            int index = rows.Children.IndexOf(slot);
            dragOverlayCanvas.Children.Remove(row);
            row.ClearValue(WidthProperty);
            row.ClearValue(HeightProperty);
            row.ClearValue(Canvas.LeftProperty);
            row.ClearValue(Canvas.TopProperty);
            row.Margin = slot.Margin;
            rows.Children.RemoveAt(index);
            rows.Children.Insert(index, row);
        }
        if (IsMouseCaptured) ReleaseMouseCapture();
    }
}
