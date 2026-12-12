using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Threading;

namespace VOFELO;

internal static class TransientPopup
{
    // Inline toolbars can move from the editor into a capture, pin or recording window.
    // Resolve both hosts when the panel opens, after the controls have been reparented.
    internal static void Track(Popup popup, FrameworkElement anchor,
        Func<Window?>? canvasHost = null, ContextMenu? menu = null)
    {
        popup.Opened += (_, _) =>
        {
            var owner = Window.GetWindow(anchor);
            var canvas = canvasHost?.Invoke();
            var app = Application.Current;
            bool attached = true;

            void Dismiss()
            {
                popup.IsOpen = false;
                if (menu != null) menu.IsOpen = false;
            }

            void CheckFocus(object? sender, EventArgs e)
            {
                // A recording canvas and its toolbar are separate top-level windows.
                popup.Dispatcher.InvokeAsync(() =>
                {
                    if (attached && owner?.IsActive != true && canvas?.IsActive != true)
                        Dismiss();
                }, DispatcherPriority.Background);
            }

            void VisibilityChanged(object sender, DependencyPropertyChangedEventArgs e)
            {
                if (!anchor.IsVisible) Dismiss();
            }

            void Unloaded(object sender, RoutedEventArgs e) => Dismiss();
            void Closed(object? sender, EventArgs e) => Dismiss();
            void StateChanged(object? sender, EventArgs e)
            {
                if (sender is Window { WindowState: WindowState.Minimized }) Dismiss();
            }

            void Watch(Window? host)
            {
                if (host == null) return;
                host.Deactivated += CheckFocus;
                host.Closed += Closed;
                host.StateChanged += StateChanged;
            }
            void Unwatch(Window? host)
            {
                if (host == null) return;
                host.Deactivated -= CheckFocus;
                host.Closed -= Closed;
                host.StateChanged -= StateChanged;
            }
            void Detach(object? sender, EventArgs e)
            {
                attached = false;
                popup.Closed -= Detach;
                anchor.Unloaded -= Unloaded;
                anchor.IsVisibleChanged -= VisibilityChanged;
                app.Deactivated -= CheckFocus;
                Unwatch(owner);
                if (canvas != owner) Unwatch(canvas);
            }

            popup.Closed += Detach;
            anchor.Unloaded += Unloaded;
            anchor.IsVisibleChanged += VisibilityChanged;
            app.Deactivated += CheckFocus;
            Watch(owner);
            if (canvas != owner) Watch(canvas);
        };
    }
}
