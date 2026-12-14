using System;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Text;
using System.Windows.Interop;
using Forms = System.Windows.Forms;

namespace VOFELO;

internal sealed class TranslationPlacement
{
    internal static (string Text, Rectangle Bounds) ReadSelection(nint origin, Rectangle fallback)
    {
        try
        {
            var window = AutomationElement.FromHandle(origin);
            var focused = AutomationElement.FocusedElement;
            var walker = TreeWalker.ControlViewWalker;
            var ancestors = new List<AutomationElement>();
            bool readAncestors = false;
            // The focused element may be a link or a pane inside the text provider.
            for (var element = focused; element != null && ancestors.Count < 16; element = walker.GetParent(element))
            {
                ancestors.Add(element);
                if (element.Equals(window) || element.Current.NativeWindowHandle == origin)
                {
                    readAncestors = true;
                    foreach (var candidate in ancestors)
                    {
                        var selected = ReadElement(candidate, fallback);
                        if (selected.Text.Length > 0)
                            return selected;
                    }
                    break;
                }
            }

            // Some providers put the active document under a different branch than the focused control.
            var documentType = new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Document);
            var visible = new PropertyCondition(AutomationElement.IsOffscreenProperty, false);
            foreach (AutomationElement document in window.FindAll(TreeScope.Descendants, new AndCondition(documentType, visible)))
            {
                if (readAncestors && ancestors.Any(candidate => candidate.Equals(document)))
                    continue;
                var selected = ReadElement(document, fallback);
                if (selected.Text.Length > 0)
                    return selected;
            }
        }
        catch (Exception ex) when (IsUnavailable(ex)) { }

        return ("", fallback);
    }

    private static (string Text, Rectangle Bounds) ReadElement(AutomationElement element, Rectangle fallback)
    {
        Rectangle selection = Rectangle.Empty;
        var selectedText = new List<string>();
        try
        {
            if (element.TryGetCurrentPattern(TextPattern.Pattern, out var pattern))
                foreach (var range in ((TextPattern)pattern).GetSelection())
                {
                    if (range.CompareEndpoints(TextPatternRangeEndpoint.Start, range, TextPatternRangeEndpoint.End) == 0)
                        continue;
                    string text = range.GetText(-1);
                    if (!string.IsNullOrWhiteSpace(text))
                        selectedText.Add(text);

                    foreach (var rect in range.GetBoundingRectangles())
                        if (rect.Width > 0 && rect.Height > 0)
                        {
                            var line = Rectangle.FromLTRB((int)Math.Floor(rect.Left), (int)Math.Floor(rect.Top),
                                (int)Math.Ceiling(rect.Right), (int)Math.Ceiling(rect.Bottom));
                            selection = selection.IsEmpty ? line : Rectangle.Union(selection, line);
                        }
                }
        }
        catch (Exception ex) when (IsUnavailable(ex)) { }
        return (string.Join(Environment.NewLine, selectedText), selection.IsEmpty ? fallback : selection);
    }

    private static bool IsUnavailable(Exception exception) =>
        exception is ElementNotAvailableException or InvalidOperationException or COMException or NotSupportedException or UnauthorizedAccessException;

    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int w, int h, uint flags);

    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(IntPtr window, out NativeRect rect);

    [StructLayout(LayoutKind.Sequential)]
    private struct NativeRect { public int Left, Top, Right, Bottom; }

    private readonly Window window;
    private readonly FrameworkElement[] sections;
    private Rectangle? anchor;
    private bool besideWindow;
    private Rectangle workArea;
    private uint dpi;
    private bool manual, dragging, pending, fitting;

    internal TranslationPlacement(Window window, params FrameworkElement[] sections)
    {
        this.window = window;
        this.sections = sections;
        window.SourceInitialized += (_, _) =>
        {
            HwndSource.FromHwnd(new WindowInteropHelper(window).Handle)?.AddHook(OnMessage);
            Schedule();
        };
        window.DpiChanged += (_, _) => Schedule();
        window.LocationChanged += (_, _) => { if (!fitting) Schedule(); };
        foreach (var section in sections) section.SizeChanged += (_, _) => Schedule();
    }

    private IntPtr OnMessage(IntPtr hwnd, int message, IntPtr wParam, IntPtr lParam, ref bool handled)
    {
        switch (message)
        {
            case 0x0231: // WM_ENTERSIZEMOVE
                dragging = true;
                anchor = null;
                break;
            case 0x0214: // WM_SIZING, only sent for an interactive resize
                manual = true;
                break;
            case 0x0232: // WM_EXITSIZEMOVE
                dragging = false;
                Schedule();
                break;
            case 0x007E: // WM_DISPLAYCHANGE
            case 0x001A: // WM_SETTINGCHANGE (including taskbar changes)
                Schedule();
                break;
        }
        return IntPtr.Zero;
    }

    // Let WPF finish processing the native DPI change before reading the destination monitor.
    private void Schedule()
    {
        if (pending) return;
        pending = true;
        window.Dispatcher.InvokeAsync(() =>
        {
            pending = false;
            var handle = new WindowInteropHelper(window).Handle;
            if (handle == IntPtr.Zero || window.WindowState != WindowState.Normal) return;
            var screen = Forms.Screen.FromHandle(handle);
            if (screen.WorkingArea != workArea) anchor = null;
            Fit(handle, screen);
        }, System.Windows.Threading.DispatcherPriority.Loaded);
    }

    internal static System.Windows.Size AutoSize(System.Windows.Size available, double contentHeight) =>
        new(Math.Min(410, Math.Floor(available.Width * 0.35)),
            Math.Min(Math.Min(790, Math.Floor(available.Height * 0.70)), Math.Max(400, Math.Ceiling(contentHeight))));

    internal void Move(Rectangle selection, Window? beside = null)
    {
        besideWindow = false;
        // Native window and monitor bounds share physical desktop coordinates, including mixed DPI.
        if (beside is { IsVisible: true } && GetWindowRect(new WindowInteropHelper(beside).Handle, out var rect))
        {
            selection = Rectangle.FromLTRB(rect.Left, rect.Top, rect.Right, rect.Bottom);
            besideWindow = true;
        }
        anchor = selection;
        var handle = new WindowInteropHelper(window).EnsureHandle();
        var destination = Forms.Screen.FromRectangle(selection);
        if (Forms.Screen.FromHandle(handle).DeviceName != destination.DeviceName)
        {
            // The old monitor's minimum size can keep most of the HWND on that monitor
            // when the selection is near the seam. Change DPI before placing at the edge.
            window.MinWidth = window.MinHeight = 0;
            var area = destination.WorkingArea;
            SetWindowPos(handle, IntPtr.Zero, area.Left + area.Width / 4, area.Top + area.Height / 4,
                area.Width / 2, area.Height / 2, 0x0014);
        }
        Fit(handle, destination, initial: true);
        Schedule();
    }

    private void Fit(IntPtr handle, Forms.Screen screen, bool initial = false)
    {
        var area = screen.WorkingArea;
        uint newDpi = CaptureWindow.GetDpi(screen);
        bool changed = area != workArea || dpi != newDpi;
        if (changed) manual = false;
        if (dragging && !changed) return;
        workArea = area;
        dpi = newDpi;
        var available = WindowLayout.Available(area.Width, area.Height, dpi);
        var size = AutoSize(available, 16 + sections.Sum(section => section.DesiredSize.Height));
        window.MinWidth = Math.Min(360, size.Width);
        window.MinHeight = Math.Min(360, size.Height);
        window.MaxWidth = available.Width;
        window.MaxHeight = available.Height;
        double scale = dpi / 96d;
        if (!GetWindowRect(handle, out var rect)) return;
        int width = manual ? Math.Min(area.Width, rect.Right - rect.Left) : (int)Math.Round(size.Width * scale);
        int height = manual ? Math.Min(area.Height, rect.Bottom - rect.Top) : (int)Math.Round(size.Height * scale);
        var current = Rectangle.FromLTRB(rect.Left, rect.Top, rect.Right, rect.Bottom);
        Rectangle target;
        if ((initial || changed) && anchor is Rectangle selection)
            target = besideWindow
                ? PlaceBeside(area, selection, width, height, scale)
                : Place(area, selection, width, height, scale, reserveResults: !manual);
        else if (!changed && !manual && current.Width == width && area.Contains(current))
            target = ResizeInPlace(area, current, anchor, height);
        else
            target = new Rectangle(dragging ? rect.Left : Math.Clamp(rect.Left, area.Left, area.Right - width),
                dragging ? rect.Top : Math.Clamp(rect.Top, area.Top, area.Bottom - height), width, height);
        if (target == current) return;
        fitting = true;
        try { SetWindowPos(handle, IntPtr.Zero, target.X, target.Y, target.Width, target.Height, 0x0004 | 0x0010); }
        finally { fitting = false; }
    }

    // The space above the selection was reserved before showing the window.
    internal static Rectangle ResizeInPlace(Rectangle area, Rectangle current, Rectangle? anchor, int height)
    {
        if (anchor is Rectangle selection && current.Bottom <= selection.Top &&
            current.Left < selection.Right && current.Right > selection.Left)
            return current;
        return new Rectangle(current.X, current.Y, current.Width, Math.Min(height, area.Bottom - current.Top));
    }

    internal static Rectangle PlaceBeside(Rectangle area, Rectangle owner, int width, int height, double scale)
    {
        int gap = (int)Math.Ceiling(8 * scale);
        int right = area.Right - owner.Right, left = owner.Left - area.Left;
        int x = right >= width + gap || right >= left ? owner.Right + gap : owner.Left - gap - width;
        // Keep the top edges aligned even when the previous translation was unusually tall.
        int minHeight = Math.Min(height, (int)Math.Ceiling(360 * scale));
        int y = Math.Clamp(owner.Top, area.Top, area.Bottom - minHeight);
        return new Rectangle(Math.Clamp(x, area.Left, area.Right - width), y, width, Math.Min(height, area.Bottom - y));
    }

    internal static Rectangle Place(Rectangle area, Rectangle anchor, int width, int height, double scale, bool reserveResults = true)
    {
        int gap = (int)Math.Ceiling(8 * scale);
        var protectedArea = Rectangle.Inflate(anchor, gap, gap);
        if (reserveResults)
        {
            // Choose the side independently of results left over from the previous translation.
            var available = WindowLayout.Available(area.Width, area.Height, scale * 96);
            int opening = (int)Math.Round(AutoSize(available, 0).Height * scale);
            int above = protectedArea.Top - area.Top;
            int below = area.Bottom - protectedArea.Bottom;
            if (below >= opening)
                height = Math.Min(height, below);
            else if (above >= opening && protectedArea.Top <= area.Bottom)
            {
                int reserved = Math.Min(above, (int)Math.Round(AutoSize(available, 600).Height * scale));
                return new Rectangle(Math.Clamp(anchor.Left, area.Left, area.Right - width),
                    protectedArea.Top - reserved, width, reserved);
            }
        }
        Rectangle Candidate(int x, int y) => new(
            Math.Clamp(x, area.Left, area.Right - width),
            Math.Clamp(y, area.Top, area.Bottom - height), width, height);
        var candidates = new[]
        {
            Candidate(anchor.Left, protectedArea.Bottom),
            Candidate(anchor.Left, protectedArea.Top - height),
            Candidate(protectedArea.Right, anchor.Top),
            Candidate(protectedArea.Left - width, anchor.Top)
        };
        static long Overlap(Rectangle a, Rectangle b)
        {
            var intersection = Rectangle.Intersect(a, b);
            return (long)intersection.Width * intersection.Height;
        }
        var best = candidates.OrderBy(candidate => Overlap(candidate, anchor))
            .ThenBy(candidate => Overlap(candidate, protectedArea)).First();
        return best;
    }
}
