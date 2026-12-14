using System;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;

namespace VOFELO;

internal sealed class ProxySettingsEditor : Grid
{
    private readonly ComboBox mode = new() { ItemsSource = new[] { UiText.Get("不使用代理"), UiText.Get("网络代理"), UiText.Get("系统代理") } };
    private readonly ComboBox protocol = new() { ItemsSource = new[] { "http", "https", "socks5" } };
    private readonly TextBox host = new();
    private readonly TextBox port = new();
    private readonly TextBox username = new();
    private readonly PasswordBox password = new();

    internal ProxySettingsEditor(Settings settings)
    {
        mode.SelectedIndex = settings.ProxyMode switch { "Direct" => 0, "Custom" => 1, _ => 2 };
        ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1.2, GridUnitType.Star) });
        ColumnDefinitions.Add(new ColumnDefinition());
        for (int i = 0; i < 3; i++) RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        AddField(UiText.Get("连接方式"), mode, 0, 0);
        var manualFields = new[] {
            AddField(UiText.Get("协议"), protocol, 0, 1),
            AddField(UiText.Get("主机地址"), host, 1, 0), AddField(UiText.Get("端口"), port, 1, 1),
            AddField(UiText.Get("用户名（可选）"), username, 2, 0), AddField(UiText.Get("密码（可选）"), password, 2, 1)
        };

        Uri.TryCreate(settings.ProxyUrl, UriKind.Absolute, out var saved);
        protocol.SelectedItem = saved?.Scheme ?? "http";
        host.Text = saved?.Host ?? "127.0.0.1";
        port.Text = saved is { Port: > 0 } ? saved.Port.ToString() : "7890";
        username.Text = settings.ProxyUsername;
        try { password.Password = WindowsSecrets.Unprotect(settings.ProtectedProxyPassword); }
        catch (Exception ex) when (ex is System.Security.Cryptography.CryptographicException or FormatException)
        {
            password.ToolTip = UiText.Get("原密码无法解密，请重新输入。");
        }
        void UpdateAvailability()
        {
            foreach (var field in manualFields)
            {
                field.IsEnabled = mode.SelectedIndex == 1;
                field.Opacity = field.IsEnabled ? 1 : 0.7;
            }
        }
        mode.SelectionChanged += (_, _) => UpdateAvailability();
        UpdateAvailability();
    }

    private DockPanel AddField(string label, Control input, int row, int column)
    {
        var field = new DockPanel { Margin = new Thickness(column == 0 ? 5 : 12, 2, 5, 2) };
        field.Children.Add(new TextBlock { Text = label, TextWrapping = TextWrapping.Wrap, Width = 112, FontSize = 12,
            Margin = new Thickness(0), VerticalAlignment = VerticalAlignment.Center });
        input.FontSize = 13;
        input.Height = 30;
        input.Margin = new Thickness(0);
        input.Padding = new Thickness(7, 0, input is ComboBox ? 25 : 7, 0);
        input.VerticalContentAlignment = VerticalAlignment.Center;
        if (input is ComboBox combo) combo.ItemTemplate = (DataTemplate)FindResource("CompactDelayText");
        AutomationProperties.SetName(input, label);
        field.Children.Add(input);
        SetRow(field, row);
        SetColumn(field, column);
        Children.Add(field);
        return field;
    }

    internal void Apply(Settings updated, Settings previous)
    {
        updated.ProxyMode = mode.SelectedIndex switch { 0 => "Direct", 1 => "Custom", _ => "System" };
        if (updated.ProxyMode != "Custom")
        {
            updated.ProxyUrl = previous.ProxyUrl;
            updated.ProxyUsername = previous.ProxyUsername;
            updated.ProtectedProxyPassword = previous.ProtectedProxyPassword;
            return;
        }
        string address = host.Text.Trim();
        if (Uri.CheckHostName(address) == UriHostNameType.Unknown)
            throw new InvalidOperationException(UiText.Get("主机地址请填写域名或 IP，协议和端口请分别设置。"));
        if (!int.TryParse(port.Text.Trim(), out int number) || number is < 1 or > 65535)
            throw new InvalidOperationException(UiText.Get("代理端口必须是 1 到 65535 之间的整数。"));
        if (protocol.SelectedItem is not string scheme)
            throw new InvalidOperationException(UiText.Get("请选择代理协议。"));
        updated.ProxyUsername = username.Text.Trim();
        if (password.Password.Length > 0 && updated.ProxyUsername.Length == 0)
            throw new InvalidOperationException(UiText.Get("请填写代理用户名，或清空密码以使用匿名代理。"));
        updated.ProxyUrl = new UriBuilder(scheme, address, number).Uri.AbsoluteUri;
        updated.ProtectedProxyPassword = WindowsSecrets.Protect(password.Password);
    }
}
