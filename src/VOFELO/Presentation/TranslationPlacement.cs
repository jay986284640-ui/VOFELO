using System;
using System.Drawing;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Interop;
using Forms = System.Windows.Forms;

namespace VOFELO;

internal static class TranslationPlacement
{
    internal static Rectangle ReadSelection(Rectangle fallback)
    {
        Rectangle selection = Rectangle.Empty;
        try
        {
            var element = AutomationElement.FocusedElement;
            if (element?.TryGetCurrentPattern(TextPattern.Pattern, out var pattern) == true)
                foreach (var range in ((TextPattern)pattern).GetSelection())
                    foreach (var rect in range.GetBoundingRectangles())
                        if (rect.Width > 0 && rect.Height > 0)
                        {
                            var line = Rectangle.FromLTRB((int)Math.Floor(rect.Left), (int)Math.Floor(rect.Top),
                                (int)Math.Ceiling(rect.Right), (int)Math.Ceiling(rect.Bottom));
                            selection = selection.IsEmpty ? line : Rectangle.Union(selection, line);
                        }
        }
        catch (ElementNotAvailableException) { }
        catch (InvalidOperationException) { }
        catch (COMException) { }
        catch (NotSupportedException) { }
        return selection.IsEmpty ? fallback : selection;
    }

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
