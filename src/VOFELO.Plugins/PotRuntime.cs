using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Text;
using System.Text.Json;
using Jint;
using Jint.Runtime.Interop;

namespace VOFELO;

public sealed record PluginCall(string Directory,string Cache,string Kind,string Input,string From,string To,
    Dictionary<string,string> Config,string ProxyMode,string ProxyUrl,bool LocalOnly=false,
    string ProxyUsername="",string ProtectedProxyPassword="");

public static class PotRuntime
{
    public static async Task<string> InvokeAsync(PluginInstance instance,string input,string from,string to,Settings settings,CancellationToken token)
    {
        var package=instance.Package();
        string Map(string lang)=>package.Language.GetValueOrDefault(lang,lang);
        var config=string.IsNullOrEmpty(instance.ProtectedConfig)?new():JsonSerializer.Deserialize<Dictionary<string,string>>(WindowsSecrets.Unprotect(instance.ProtectedConfig))!;
        string cache=System.IO.Directory.CreateTempSubdirectory("vofelo-plugin-").FullName;
        try
        {
            var call=new PluginCall(package.DirectoryPath,cache,package.Kind,input,Map(from),Map(to),config,settings.ProxyMode,settings.ProxyUrl,instance.LocalOnly,
                settings.ProxyUsername,settings.ProtectedProxyPassword);
            var start=new ProcessStartInfo(Path.Combine(AppContext.BaseDirectory,"VOFELO.exe"),"--plugin-worker") {
                UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,
                StandardInputEncoding=new UTF8Encoding(false),StandardOutputEncoding=Encoding.UTF8 };
            using var process=Process.Start(start) ?? throw new IOException("插件进程启动失败");
            using var timeout=CancellationTokenSource.CreateLinkedTokenSource(token);
            timeout.CancelAfter(TimeSpan.FromSeconds(90));
            using var stop=timeout.Token.Register(()=> { try {process.Kill(true);} catch(InvalidOperationException){} });
            try
            {
                var output=process.StandardOutput.ReadToEndAsync();
                await process.StandardInput.WriteAsync(JsonSerializer.Serialize(call));
                process.StandardInput.Close();
                await process.WaitForExitAsync();
                string response=await output;
                timeout.Token.ThrowIfCancellationRequested();
                if(process.ExitCode!=0)throw new InvalidOperationException(string.IsNullOrWhiteSpace(response)?"插件执行失败":response);
                return response;
            }
            finally { if(!process.HasExited){process.Kill(true);await process.WaitForExitAsync();} }
        }
        finally { System.IO.Directory.Delete(cache,true); }
    }

    public static string Execute(PluginCall call)
    {
        var package=PotPackage.Read(call.Directory);
        if(package.Kind!=call.Kind)throw new InvalidDataException("插件服务类型不匹配");
        if(call.Kind=="recognize")File.WriteAllBytes(Path.Combine(call.Cache,"pot_screenshot_cut.png"),Convert.FromBase64String(call.Input));
        using var client=call.LocalOnly?null:Services.CreateClient(new Settings {ProxyMode=call.ProxyMode, ProxyUrl=call.ProxyUrl,
            ProxyUsername=call.ProxyUsername, ProtectedProxyPassword=call.ProtectedProxyPassword});
        using var engine=new Engine(o=>o.LimitMemory(192L*1024*1024).TimeoutInterval(TimeSpan.FromSeconds(85)));
        engine.SetValue("URL", TypeReference.CreateTypeReference<PluginUrl>(engine));
        engine.SetValue("nativeRun",(string path,string args)=>Run(package.DirectoryPath,path,args));
        engine.SetValue("nativeFetch",(string url,string init)=>Fetch(client??throw new InvalidOperationException("此实例已禁用脚本网络请求"),url,init));
        engine.SetValue("encodeAudio",(string json)=>Convert.ToBase64String(JsonSerializer.Deserialize<int[]>(json)!.Select(Convert.ToByte).ToArray()));
        engine.SetValue("requestJson",JsonSerializer.Serialize(new {config=call.Config,pluginDir=call.Directory,cacheDir=call.Cache}));
        engine.Execute("""
            const request=JSON.parse(requestJson);
            const fetchPot=async (url,init={})=>JSON.parse(nativeFetch(url,JSON.stringify(init)));
            const parseBase64=value=>{
                const alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
                const bytes=[];let buffer=0,bits=0;
                for(const ch of value){if(ch==="=")break;const digit=alphabet.indexOf(ch);if(digit<0)continue;
                    buffer=(buffer<<6)|digit;bits+=6;if(bits>=8){bits-=8;bytes.push((buffer>>bits)&255);}}
                const words=[];for(let i=0;i<bytes.length;i++)words[i>>>2]=(words[i>>>2]||0)|(bytes[i]<<(24-(i%4)*8));
                return {words,sigBytes:bytes.length};
            };
            const options={config:request.config,utils:{osType:"Windows_NT",pluginDir:request.pluginDir,cacheDir:request.cacheDir,
                run:async (program,args)=>JSON.parse(nativeRun(program,JSON.stringify(args))),
                CryptoJS:{enc:{Base64:{parse:parseBase64}}},tauriFetch:fetchPot,http:{fetch:fetchPot,Body:{json:payload=>({type:"Json",payload}),
                    form:payload=>({type:"Form",payload}),text:payload=>({type:"Text",payload})}}}};
            """);
        engine.Execute(File.ReadAllText(Path.Combine(call.Directory,"main.js")));
        engine.SetValue("inputValue",call.Input).SetValue("sourceLang",call.From).SetValue("targetLang",call.To);
        var result=engine.Evaluate(call.Kind switch {
            "recognize"=>"recognize(inputValue,sourceLang,options)",
            "translate"=>"translate(inputValue,sourceLang,targetLang,options)",
            "tts"=>"Promise.resolve(tts(inputValue,sourceLang,options)).then(a=>encodeAudio(JSON.stringify(Array.from(a))))",
            _=>throw new InvalidOperationException("不支持的插件类型")
        }).UnwrapIfPromise();
        if(!result.IsString())throw new InvalidDataException("当前版本支持文本译文、识别文本和音频字节");
        return result.AsString();
    }

    private static string Run(string directory,string executable,string args)
    {
        string root=Path.GetFullPath(directory)+Path.DirectorySeparatorChar;
        string path=Path.GetFullPath(executable,directory);
        if(!path.StartsWith(root,StringComparison.OrdinalIgnoreCase) || !path.EndsWith(".exe",StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("插件仅可启动包内程序");
        var start=new ProcessStartInfo(path) {WorkingDirectory=directory,UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardOutput=true,RedirectStandardError=true,StandardOutputEncoding=Encoding.UTF8};
        foreach(var arg in JsonSerializer.Deserialize<string[]>(args)!)start.ArgumentList.Add(arg);
        using var process=Process.Start(start) ?? throw new IOException("无法运行插件程序");
        var output=process.StandardOutput.ReadToEndAsync();
        var error=process.StandardError.ReadToEndAsync();
        process.WaitForExit();
        return JsonSerializer.Serialize(new {status=process.ExitCode,stdout=output.GetAwaiter().GetResult(),stderr=error.GetAwaiter().GetResult()});
    }

    private static string Fetch(HttpClient client,string url,string init)
    {
        using var doc=JsonDocument.Parse(init);
        var opt=doc.RootElement;
        var documentUrl = new UriBuilder(url);
        if (opt.TryGetProperty("query", out var query) && query.ValueKind == JsonValueKind.Object)
        {
            var parameters = new List<string>();
            if (!string.IsNullOrEmpty(documentUrl.Query))
                parameters.Add(documentUrl.Query.TrimStart('?'));
            parameters.AddRange(query.EnumerateObject().Select(parameter =>
                $"{Uri.EscapeDataString(parameter.Name)}={Uri.EscapeDataString(parameter.Value.ToString())}"));
            documentUrl.Query = string.Join("&", parameters);
        }
        using var req=new HttpRequestMessage(new HttpMethod(opt.TryGetProperty("method",out var m)?m.GetString()!:"GET"),documentUrl.Uri);
        if(req.RequestUri is not {IsAbsoluteUri:true} uri || (uri.Scheme!="https" && !(uri.IsLoopback && uri.Scheme=="http")))
            throw new InvalidOperationException("需要 HTTPS 或本机 HTTP 地址");
        if(opt.TryGetProperty("body",out var body))
        {
            var payload=body.GetProperty("payload");
            req.Content=body.GetProperty("type").GetString() switch {
                "Json"=>new StringContent(payload.GetRawText(),Encoding.UTF8,"application/json"),
                "Text"=>new StringContent(payload.GetString()??""),
                "Form"=>new FormUrlEncodedContent(payload.EnumerateObject().Select(p=>KeyValuePair.Create(p.Name,p.Value.ToString()))),
                _=>throw new NotSupportedException("不支持的 HTTP 请求体")
            };
        }
        if(opt.TryGetProperty("headers",out var headers)||opt.TryGetProperty("header",out headers))
            foreach(var h in headers.EnumerateObject())req.Headers.TryAddWithoutValidation(h.Name,h.Value.ToString());
        using var response=client.Send(req);
        var bytes=response.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult();
        object? data;
        if(opt.TryGetProperty("responseType",out var type) && type.ToString()=="3")data=bytes.Select(b=>(int)b).ToArray();
        else {string text=Encoding.UTF8.GetString(bytes);try {data=JsonSerializer.Deserialize<JsonElement>(text);} catch(JsonException){data=text;} }
        return JsonSerializer.Serialize(new {ok=response.IsSuccessStatusCode,status=(int)response.StatusCode,data});
    }
}
