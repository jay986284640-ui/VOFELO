using System;

namespace VOFELO;

/// <summary>URL constructor surface used by browser-style Pot plugins.</summary>
public sealed class PluginUrl
{
    private readonly Uri uri;

    public PluginUrl(string value)
    {
        if (!Uri.TryCreate(value, UriKind.Absolute, out var parsed) || string.IsNullOrEmpty(parsed.Scheme))
            throw new UriFormatException("Invalid URL");
        uri = parsed;
    }

    public string href => uri.AbsoluteUri;
    public string protocol => uri.Scheme + ":";
    public string username => Uri.UnescapeDataString(uri.UserInfo.Split(':', 2)[0]);
    public string password => uri.UserInfo.Contains(':')
        ? Uri.UnescapeDataString(uri.UserInfo.Split(':', 2)[1])
        : string.Empty;
    public string host => uri.IsDefaultPort ? uri.Host : uri.Authority;
    public string hostname => uri.Host;
    public string port => uri.IsDefaultPort ? string.Empty : uri.Port.ToString();
    public string pathname => string.IsNullOrEmpty(uri.AbsolutePath) ? "/" : uri.AbsolutePath;
    public string search => string.IsNullOrEmpty(uri.Query) ? string.Empty : uri.Query;
    public string hash => string.IsNullOrEmpty(uri.Fragment) ? string.Empty : uri.Fragment;
}
