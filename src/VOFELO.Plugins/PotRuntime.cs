using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Text;
using System.Text.Json;
using Jint;
using Jint.Runtime.Interop;

namespace VOFELO;

public sealed record PluginCall(string Directory,string Cache,string Kind,string Input,string From,string To,
    Dictionary<string,string> Config,string ProxyMode,string ProxyUrl,bool LocalOnly=false,
    string ProxyUsername="",string ProtectedProxyPassword="", CollectionEntry? Entry=null,
    JsonElement? CollectionTarget=null, bool JsonTranslation=false, string? ConfigField=null);

public static class PotRuntime
{
    public static async Task<string> InvokeAsync(PluginInstance instance,string input,string from,string to,Settings settings,CancellationToken token,
        CollectionEntry? entry=null, JsonElement? target=null, bool jsonTranslation=false, string? configField=null)
    {
        var package=instance.Package();
        string Map(string lang)=>package.Language.GetValueOrDefault(lang,lang);
        var config=string.IsNullOrEmpty(instance.ProtectedConfig)?new():JsonSerializer.Deserialize<Dictionary<string,string>>(WindowsSecrets.Unprotect(instance.ProtectedConfig))!;
        foreach(var field in package.Needs)
            if(!config.ContainsKey(field.Key) && field.Default is { } defaultValue)
                config[field.Key]=defaultValue.ValueKind==JsonValueKind.String?defaultValue.GetString()??"":defaultValue.ToString();
        string cache=System.IO.Directory.CreateTempSubdirectory("vofelo-plugin-").FullName;
        try
        {
            var call=new PluginCall(package.DirectoryPath,cache,package.Kind,input,Map(from),Map(to),config,settings.ProxyMode,settings.ProxyUrl,instance.LocalOnly,
                settings.ProxyUsername,settings.ProtectedProxyPassword,entry,target,jsonTranslation,configField);
            var start=new ProcessStartInfo(Path.Combine(AppContext.BaseDirectory,"VOFELO.exe"),"--plugin-worker") {
                UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,
                StandardInputEncoding=new UTF8Encoding(false),StandardOutputEncoding=Encoding.UTF8 };
            start.Environment["VOFELO_UI_LANGUAGE"] = UiText.Language;
            using var process=Process.Start(start) ?? throw new IOException(UiText.Get("插件进程启动失败"));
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
                if(process.ExitCode!=0)throw new InvalidOperationException(string.IsNullOrWhiteSpace(response)?UiText.Get("插件执行失败"):response);
                return response;
            }
            finally { if(!process.HasExited){process.Kill(true);await process.WaitForExitAsync();} }
        }
        finally { System.IO.Directory.Delete(cache,true); }
    }

    public static string Execute(PluginCall call)
    {
        var package=PotPackage.Read(call.Directory);
        if(package.Kind!=call.Kind)throw new InvalidDataException(UiText.Get("插件服务类型不匹配"));
        if(call.Kind=="recognize")File.WriteAllBytes(Path.Combine(call.Cache,"pot_screenshot_cut.png"),Convert.FromBase64String(call.Input));
        using var client=call.LocalOnly?null:Services.CreateClient(new Settings {ProxyMode=call.ProxyMode, ProxyUrl=call.ProxyUrl,
            ProxyUsername=call.ProxyUsername, ProtectedProxyPassword=call.ProtectedProxyPassword});
        using var engine=new Engine(o=>o.LimitMemory(192L*1024*1024).TimeoutInterval(TimeSpan.FromSeconds(85)));
        engine.SetValue("URL", TypeReference.CreateTypeReference<PluginUrl>(engine));
        engine.SetValue("nativeRun",(string path,string args)=>Run(package.DirectoryPath,path,args));
        engine.SetValue("nativeFetch",(string url,string init)=>Fetch(client??throw new InvalidOperationException(UiText.Get("此实例已禁用脚本网络请求")),url,init));
        engine.SetValue("encodeAudio",(string json)=>Convert.ToBase64String(JsonSerializer.Deserialize<int[]>(json)!.Select(Convert.ToByte).ToArray()));
        engine.SetValue("requestJson",JsonSerializer.Serialize(new {config=call.Config,pluginDir=call.Directory,cacheDir=call.Cache,
            entry=call.Entry,target=call.CollectionTarget,detect=call.From,field=call.ConfigField},new JsonSerializerOptions {PropertyNamingPolicy=JsonNamingPolicy.CamelCase}));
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
            const options={config:request.config,entry:request.entry,detect:request.detect,utils:{osType:"Windows_NT",pluginDir:request.pluginDir,cacheDir:request.cacheDir,
                run:async (program,args)=>JSON.parse(nativeRun(program,JSON.stringify(args))),
                CryptoJS:{enc:{Base64:{parse:parseBase64}}},tauriFetch:fetchPot,http:{fetch:fetchPot,ResponseType:Object.freeze({JSON:1,Text:2,Binary:3}),Body:{json:payload=>({type:"Json",payload}),
                    form:payload=>({type:"Form",payload}),text:payload=>({type:"Text",payload})}}}};
            globalThis.Body = options.utils.http.Body;
            """);
        if(package.Id==PotPackage.EcdictId && package.Kind=="translate")
        {
            engine.SetValue("lookupEcdict",(string path,string query,string word)=>EcdictDatabase.Select(package.DirectoryPath,path,query,word));
            engine.Execute("""
                options.utils.Database = {
                    load: async path => ({
                        select: async (query, [word]) => JSON.parse(lookupEcdict(path, query, word)),
                        close: async () => {}
                    })
                };
                """);
        }
        engine.Execute(File.ReadAllText(Path.Combine(call.Directory,"main.js")));
        engine.SetValue("inputValue",call.Input).SetValue("sourceLang",call.From).SetValue("targetLang",call.To);
        var result=engine.Evaluate(call.Kind switch {
            "recognize"=>"recognize(inputValue,sourceLang,options)",
            "translate" when call.JsonTranslation=>"Promise.resolve(translate(inputValue,sourceLang,targetLang,options)).then(v=>JSON.stringify(v))",
            "translate"=>"translate(inputValue,sourceLang,targetLang,options)",
            "tts"=>"Promise.resolve(tts(inputValue,sourceLang,options)).then(a=>encodeAudio(JSON.stringify(Array.from(a))))",
            "collection" when call.ConfigField!=null=>"Promise.resolve(listOptions(request.field,options)).then(v=>JSON.stringify(v))",
            "collection" when package.Id=="plugin.com.pot-app.anki"=>LegacyAnkiCollection,
            "collection"=>"collection(inputValue,request.target,options)",
            _=>throw new InvalidOperationException(UiText.Get("不支持的插件类型"))
        }).UnwrapIfPromise();
        if(call.Kind=="collection" && call.ConfigField==null)
        {
            if(result.IsUndefined())return "unconfirmed";
            if(result.IsBoolean() && result.AsBoolean())return "confirmed";
            throw new InvalidDataException(UiText.Get("单词本插件未确认添加成功"));
        }
        if(!result.IsString())throw new InvalidDataException(UiText.Get("当前版本支持文本译文、识别文本和音频字节"));
        return result.AsString();
    }

    // The original Pot plugin discards addNote's reply. Setup calls (including
    // createModel for an existing model) cannot establish whether a note was saved.
    private const string LegacyAnkiCollection = """
        (async () => {
            let receipt;
            options.utils.http.fetch = async (url, init) => {
                const body = init?.body?.payload;
                if (body?.action !== 'addNote') return fetchPot(url, init);
                const note = body.params?.note;
                // A pronunciation without a recording would serialize as audio: [null].
                if (Array.isArray(note?.audio)) note.audio = note.audio.filter(Boolean);
                receipt = await fetchPot(url, init);
                return receipt;
            };
            const result = await collection(inputValue, request.target, options);
            if (!receipt) return result;
            const { error, result: id } = receipt.data ?? {};
            if (error) throw new Error('AnkiConnect: ' + error);
            if (receipt.ok && error === null && Number.isSafeInteger(id) && id > 0) return true;
        })()
        """;

    private static string Run(string directory,string executable,string args)
    {
        string root=Path.GetFullPath(directory)+Path.DirectorySeparatorChar;
        string path=Path.GetFullPath(executable,directory);
        if(!path.StartsWith(root,StringComparison.OrdinalIgnoreCase) || !path.EndsWith(".exe",StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException(UiText.Get("插件仅可启动包内程序"));
        var start=new ProcessStartInfo(path) {WorkingDirectory=directory,UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardOutput=true,RedirectStandardError=true,StandardOutputEncoding=Encoding.UTF8};
        foreach(var arg in JsonSerializer.Deserialize<string[]>(args)!)start.ArgumentList.Add(arg);
        using var process=Process.Start(start) ?? throw new IOException(UiText.Get("无法运行插件程序"));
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
        using var req=new HttpRequestMessage(new HttpMethod(opt.TryGetProperty("method",out var m)?m.GetString()!:"GET"),documentUrl.Uri)
        {
            Version=HttpVersion.Version20,
            VersionPolicy=HttpVersionPolicy.RequestVersionOrLower
        };
        if(req.RequestUri is not {IsAbsoluteUri:true} uri || (uri.Scheme!="https" && !(uri.IsLoopback && uri.Scheme=="http")))
            throw new InvalidOperationException(UiText.Get("需要 HTTPS 或本机 HTTP 地址"));
        if(opt.TryGetProperty("body",out var body))
        {
            var payload=body.GetProperty("payload");
            req.Content=body.GetProperty("type").GetString() switch {
                "Json"=>new StringContent(payload.GetRawText(),Encoding.UTF8,"application/json"),
                "Text"=>new StringContent(payload.GetString()??""),
                "Form"=>new FormUrlEncodedContent(payload.EnumerateObject().Select(p=>KeyValuePair.Create(p.Name,p.Value.ToString()))),
                _=>throw new NotSupportedException(UiText.Get("不支持的 HTTP 请求体"))
            };
        }
        if(opt.TryGetProperty("headers",out var headers)||opt.TryGetProperty("header",out headers))
            foreach(var h in headers.EnumerateObject())req.Headers.TryAddWithoutValidation(h.Name,h.Value.ToString());
        if(!req.Headers.UserAgent.Any())req.Headers.UserAgent.ParseAdd("Tauri Client Fetch");
        using var local = uri.IsLoopback ? new HttpClient(new HttpClientHandler {UseProxy=false,AllowAutoRedirect=false}) {Timeout=client.Timeout} : null;
        HttpResponseMessage response;
        try { response=(local ?? client).SendAsync(req,HttpCompletionOption.ResponseContentRead).GetAwaiter().GetResult(); }
        catch(HttpRequestException ex)
        {
            var detail=ex.GetBaseException().Message;
            throw new HttpRequestException(UiText.Format("请求 {0} 失败：{1}", uri.Host, detail),ex);
        }
        using(response)
        {
        var bytes=response.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult();
        object? data;
        var responseType = opt.TryGetProperty("responseType", out var type) ? type.ToString() : null;
        if (responseType == "3") data = bytes.Select(b => (int)b).ToArray();
        else if (responseType == "2") data = Encoding.UTF8.GetString(bytes);
        else
        {
            string text = Encoding.UTF8.GetString(bytes);
            try { data = JsonSerializer.Deserialize<JsonElement>(text); }
            catch (JsonException) when (responseType != "1") { data = text; }
        }
        return JsonSerializer.Serialize(new {ok=response.IsSuccessStatusCode,status=(int)response.StatusCode,data});
        }
    }
}
