using System;
using System.Net.Http;

namespace VOFELO;

public static class Services
{
    public static HttpClient CreateLoopbackClient(TimeSpan timeout) =>
        new(new TlsRetryHandler(new HttpClientHandler { UseProxy=false, AllowAutoRedirect=false })) { Timeout=timeout };

    public static void ValidateProxy(Settings config)
    {
        if(config.ProxyMode=="System" || config.ProxyMode=="Direct")return;
        if(config.ProxyMode!="Custom" || !Uri.TryCreate(config.ProxyUrl,UriKind.Absolute,out var uri) ||
           (uri.Scheme!="http" && uri.Scheme!="https" && uri.Scheme!="socks5") || string.IsNullOrEmpty(uri.Host) ||
           !string.IsNullOrEmpty(uri.UserInfo) || uri.AbsolutePath is not ("" or "/") || uri.Port==0 || !string.IsNullOrEmpty(uri.Query) || !string.IsNullOrEmpty(uri.Fragment))
            throw new InvalidOperationException(UiText.Get("代理地址需为 http://主机:端口、https://主机:端口 或 socks5://主机:端口，不含账号、路径及查询参数。"));
    }

    public static HttpClient CreateClient(Settings config)
    {
        ValidateProxy(config);
        var handler=new HttpClientHandler { UseProxy=config.ProxyMode!="Direct" };
        if(config.ProxyMode=="Custom")
        {
            var proxy = new System.Net.WebProxy(config.ProxyUrl);
            if (!string.IsNullOrEmpty(config.ProxyUsername))
                proxy.Credentials = new System.Net.NetworkCredential(config.ProxyUsername, WindowsSecrets.Unprotect(config.ProtectedProxyPassword));
            handler.Proxy = proxy;
        }
        return new HttpClient(new TlsRetryHandler(handler)) { Timeout=TimeSpan.FromSeconds(60) };
    }
}
