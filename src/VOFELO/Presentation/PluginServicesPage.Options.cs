using System;
using System.Collections.Generic;
using System.Text.Json;
using System.Threading;
using System.Windows.Controls;

namespace VOFELO;

internal sealed partial class PluginServicesPage
{
    private Button DynamicChoice(PluginInstance service, string field, string label, string value,
        Func<(Dictionary<string,string> Config, bool LocalOnly)> draft)
    {
        var button = Icons.MenuButton(label, value.Length == 0 ? UiText.Get("请选择") : value);
        button.Tag = value;
        button.Focusable = true;
        var menu = button.ContextMenu;
        CancellationTokenSource? loading = null;
        void Message(string text)
        {
            menu.Items.Clear();
            menu.Items.Add(new MenuItem { Header = text, IsEnabled = false });
        }
        Message(UiText.Get("正在读取…"));
        menu.Closed += (_, _) => loading?.Cancel();
        menu.Opened += async (_, _) =>
        {
            using var cancel = new CancellationTokenSource();
            loading = cancel;
            Message(UiText.Get("正在读取…"));
            try
            {
                var (config, localOnly) = draft();
                var probe = new PluginInstance { Directory = service.Directory, Kind = service.Kind, LocalOnly = localOnly,
                    ProtectedConfig = WindowsSecrets.Protect(JsonSerializer.Serialize(config)) };
                var json = await PotRuntime.InvokeAsync(probe, "", "", "", currentSettings(), cancel.Token, configField:field);
                var names = JsonSerializer.Deserialize<string[]>(json);
                if (cancel.IsCancellationRequested) return;
                if (names is not { Length: > 0 }) { Message(UiText.Get("没有可选项")); return; }
                menu.Items.Clear();
                foreach (var name in names)
                {
                    var option = new MenuItem { Header = new TextBlock { Text = name }, IsChecked = name == (string)button.Tag };
                    option.Click += (_, _) => { button.Content = name; button.Tag = name; };
                    menu.Items.Add(option);
                }
            }
            catch (Exception ex) { if (!cancel.IsCancellationRequested) Message(ex.Message); }
            finally { if (loading == cancel) loading = null; }
        };
        return button;
    }
}
