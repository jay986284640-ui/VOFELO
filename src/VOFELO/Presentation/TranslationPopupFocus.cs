using System.Linq;
using System.Windows;

namespace VOFELO;

internal static class TranslationPopupFocus
{
    // Check after activation settles. Only the last active popup receives Deactivated.
    internal static void DismissIfOutside()
    {
        var popups = Application.Current.Windows.Cast<Window>()
            .Where(window => window.IsVisible && window is OcrWindow or TranslationWindow)
            .ToArray();
        if (popups.Any(window => window.IsActive)) return;

        foreach (var window in popups)
        {
            if (window.Topmost || window is OcrWindow { SuspendAutoClose: true }) continue;
            if (window is TranslationWindow translation) translation.DismissOnFocusLoss();
            else window.Close();
        }
    }
}
