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

internal static class TranslationPlacement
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

    internal static void Move(Window window, Rectangle anchor)
    {
        var screen = Forms.Screen.FromRectangle(anchor);
        var area = screen.WorkingArea;
        double scale = CaptureWindow.GetDpi(screen) / 96d;
        int width = Math.Min(area.Width, (int)Math.Ceiling(window.Width * scale));
        int height = Math.Min(area.Height, (int)Math.Ceiling(window.Height * scale));
        int gap = (int)Math.Ceiling(8 * scale);
        var protectedArea = Rectangle.Inflate(anchor, gap, gap);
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
        SetWindowPos(new WindowInteropHelper(window).EnsureHandle(), IntPtr.Zero,
            best.Left, best.Top,
            width, height, 0x0004 | 0x0010);
    }
}
