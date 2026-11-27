using System;
using System.IO;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Media.Imaging;

namespace VOFELO;
public static class Services
{
    public static void ValidateProxy(Settings config)
    {
        if(config.ProxyMode=="System" || config.ProxyMode=="Direct")return;
        if(config.ProxyMode!="Custom" || !Uri.TryCreate(config.ProxyUrl,UriKind.Absolute,out var uri) ||
           (uri.Scheme!="http" && uri.Scheme!="https" && uri.Scheme!="socks5") || string.IsNullOrEmpty(uri.Host) ||
           !string.IsNullOrEmpty(uri.UserInfo) || uri.AbsolutePath!="/" || !string.IsNullOrEmpty(uri.Query) || !string.IsNullOrEmpty(uri.Fragment))
            throw new InvalidOperationException("代理地址需为 http://主机:端口、https://主机:端口 或 socks5://主机:端口，不含账号、路径及查询参数。");
    }
    private static HttpClient CreateClient(Settings config)
    {
        ValidateProxy(config);
        var handler=new HttpClientHandler { UseProxy=config.ProxyMode!="Direct" };
        if(config.ProxyMode=="Custom")handler.Proxy=new System.Net.WebProxy(config.ProxyUrl);
        return new HttpClient(handler) { Timeout=TimeSpan.FromSeconds(60) };
    }
    public static async Task<string> Translate(Settings config, string text, string key, CancellationToken token)
    {
        if (string.IsNullOrWhiteSpace(config.Model)) throw new InvalidOperationException("请先在设置中填写模型名称。");
        var url = config.BaseUrl.TrimEnd('/') + "/chat/completions";
        using var request = new HttpRequestMessage(HttpMethod.Post, ValidateUrl(url));
        if (!string.IsNullOrEmpty(key)) request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", key);
        var prompt = config.Prompt.Replace("{text}", text).Replace("{sourceLanguage}", "英语").Replace("{targetLanguage}", "中文");
        if (!config.Prompt.Contains("{text}", StringComparison.Ordinal)) prompt += "\n" + text;
        request.Content = new StringContent(JsonSerializer.Serialize(new { model = config.Model, messages = new[] { new { role = "user", content = prompt } }, stream = false }), Encoding.UTF8, "application/json");
        using var client=CreateClient(config);
        using var response = await client.SendAsync(request, token); response.EnsureSuccessStatusCode();
        using var json = JsonDocument.Parse(await response.Content.ReadAsStringAsync(token));
        return json.RootElement.GetProperty("choices")[0].GetProperty("message").GetProperty("content").GetString() ?? "";
    }
    // Generic adapter: POST multipart field "image", response {"text":"..."}.
    public static async Task<string> Ocr(Settings config, BitmapSource image, string key, CancellationToken token)
    {
        if (string.IsNullOrWhiteSpace(config.OcrUrl)) throw new InvalidOperationException("请先配置外部 OCR 接口。");
        using var request = new HttpRequestMessage(HttpMethod.Post, ValidateUrl(config.OcrUrl));
        if (!string.IsNullOrEmpty(key)) request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", key);
        using var stream = new MemoryStream(); var encoder = new PngBitmapEncoder(); encoder.Frames.Add(BitmapFrame.Create(image)); encoder.Save(stream);
        var form = new MultipartFormDataContent(); var file = new ByteArrayContent(stream.ToArray()); file.Headers.ContentType = new MediaTypeHeaderValue("image/png"); form.Add(file, "image", "capture.png"); request.Content = form;
        using var client=CreateClient(config);
        using var response = await client.SendAsync(request, token); response.EnsureSuccessStatusCode();
        using var json = JsonDocument.Parse(await response.Content.ReadAsStringAsync(token));
        return json.RootElement.GetProperty("text").GetString() ?? "";
    }
    private static Uri ValidateUrl(string value)
    {
        if (!Uri.TryCreate(value, UriKind.Absolute, out var uri) || (uri.Scheme != "https" && !(uri.Scheme == "http" && uri.IsLoopback)))
            throw new InvalidOperationException("接口需使用 HTTPS；本机服务允许 HTTP。");
        return uri;
    }
}
