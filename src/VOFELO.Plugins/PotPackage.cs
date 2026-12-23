using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;

namespace VOFELO;

public sealed record PluginField(string Key,string Display,string? Type,Dictionary<string,JsonElement>? Options,JsonElement? Default);

public sealed class PotPackage
{
    public string Id { get; set; }="";
    public string Display { get; set; }="";
    [JsonPropertyName("plugin_type")] public string Kind { get; set; }="";
    public List<PluginField> Needs { get; set; }=new();
    public Dictionary<string,string> Language { get; set; }=new();
    [JsonIgnore] public string DirectoryPath { get; private set; }="";
    public const string PaddleId="plugin.com.pot-app.paddle";
    public const string EcdictId="plugin.com.pot-app.ecdict";
    public const string AnkiCollectionId="plugin.pot-anki-google";
    public static PotPackage Read(string directory)
    {
        var package=JsonSerializer.Deserialize<PotPackage>(File.ReadAllText(Path.Combine(directory,"info.json")),
            new JsonSerializerOptions { PropertyNameCaseInsensitive=true }) ?? throw new InvalidDataException(UiText.Get("插件清单为空"));
        if(package.Id == null || !Regex.IsMatch(package.Id,@"\Aplugin\.[A-Za-z0-9_-]+(?:\.[A-Za-z0-9_-]+)*\z") ||
            string.IsNullOrWhiteSpace(package.Display) || package.Kind is not ("recognize" or "translate" or "tts" or "collection") ||
            !File.Exists(Path.Combine(directory,"main.js")) || package.Needs==null || package.Language==null ||
            package.Needs.Any(field => field == null || string.IsNullOrWhiteSpace(field.Key)) ||
            package.Language.Any(pair => string.IsNullOrWhiteSpace(pair.Key) || pair.Value == null))
            throw new InvalidDataException(UiText.Get("插件 ID、服务类型或 main.js 无效"));
        package.DirectoryPath=directory;
        return package;
    }

    public static PotPackage Install(string file)
    {
        string root=Path.Combine(Storage.Root,"plugins","installed");
        Directory.CreateDirectory(root);
        string stage=Path.Combine(root,Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(stage);
        try
        {
            using var input=File.OpenRead(file);
            string digest=Convert.ToHexString(SHA256.HashData(input));
            input.Position=0;
            using var zip=new ZipArchive(input);
            if(zip.Entries.Count>10000 || zip.Entries.Sum(e=>e.Length)>1024L*1024*1024)
                throw new InvalidDataException(UiText.Get("插件包过大"));
            foreach(var entry in zip.Entries)
                if(entry.FullName.Contains(':') || entry.FullName.Replace('\\','/').Split('/').Any(p=>p==".."))
                    throw new InvalidDataException(UiText.Get("插件资源路径无效"));
            zip.ExtractToDirectory(stage);
            var package=Read(stage);
            string final=Path.Combine(root,package.Id,digest);
            Directory.CreateDirectory(Path.GetDirectoryName(final)!);
            if(!Directory.Exists(final))Directory.Move(stage,final);
            return Read(final);
        }
        finally { if(Directory.Exists(stage))Directory.Delete(stage,true); }
    }

    public static void PruneInstalledVersions(string id,string keepDirectory)
    {
        if(!Regex.IsMatch(id,@"\Aplugin\.[A-Za-z0-9_-]+(?:\.[A-Za-z0-9_-]+)*\z"))
            throw new InvalidDataException(UiText.Get("插件 ID 无效"));
        string root=Path.GetFullPath(Path.Combine(Storage.Root,"plugins","installed"));
        string pluginRoot=Path.GetFullPath(Path.Combine(root,id));
        string rootPrefix=root+Path.DirectorySeparatorChar;
        if(!pluginRoot.StartsWith(rootPrefix,StringComparison.OrdinalIgnoreCase))throw new InvalidDataException(UiText.Get("插件目录无效"));
        string keep=Path.GetFullPath(keepDirectory);
        if(!keep.StartsWith(pluginRoot+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException(UiText.Get("目标版本目录无效"));
        if(!Directory.Exists(pluginRoot))return;
        foreach(string directory in Directory.GetDirectories(pluginRoot))
            if(!string.Equals(Path.GetFullPath(directory),keep,StringComparison.OrdinalIgnoreCase))Directory.Delete(directory,true);
    }
}

public sealed class PluginInstance
{
    public string Key { get; set; }=Guid.NewGuid().ToString("N");
    public string Name { get; set; }="";
    public string Directory { get; set; }="";
    public string Kind { get; set; }="";
    public bool Enabled { get; set; }=true;
    public bool LocalOnly { get; set; }
    public string ProtectedConfig { get; set; }="";
    public PotPackage Package()=>PotPackage.Read(Path.Combine(Directory.StartsWith(@"bundled\",StringComparison.OrdinalIgnoreCase) || Directory.StartsWith("bundled/",StringComparison.OrdinalIgnoreCase)
        ? Storage.BundleRoot : Storage.Root,"plugins",Directory));
    public override string ToString()=>Name;
}

public sealed class PluginCatalog
{
    public List<PluginInstance> Services { get; set; }=new();
    public HashSet<string> SeenBundles { get; set; }=new(StringComparer.Ordinal);
    [JsonIgnore] public List<string> LoadErrors { get; }=new();
    private static string CatalogPath=>Path.Combine(Storage.Root,"plugin-services.json");
    public static PluginCatalog Load()
    {
        var legacy = Path.Combine(Storage.BundleRoot, "plugin-services.json");
        if (!File.Exists(CatalogPath) && File.Exists(legacy))
        {
            var json = File.ReadAllText(legacy);
            _ = JsonSerializer.Deserialize<PluginCatalog>(json) ?? throw new InvalidDataException(UiText.Get("服务配置无效"));
            var installed = Path.Combine(Storage.BundleRoot, "plugins", "installed");
            if (Directory.Exists(installed))
            {
                var options = new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = false,
                    AttributesToSkip = FileAttributes.ReparsePoint };
                foreach (var source in Directory.EnumerateFiles(installed, "*", options))
                {
                    var target = Path.Combine(Storage.Root, "plugins", "installed", Path.GetRelativePath(installed, source));
                    Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                    if (!File.Exists(target)) File.Copy(source, target);
                }
            }
            Storage.WriteAtomic(CatalogPath, json);
        }
        var catalog=File.Exists(CatalogPath)
            ? JsonSerializer.Deserialize<PluginCatalog>(File.ReadAllText(CatalogPath)) ?? throw new InvalidDataException(UiText.Get("服务配置无效"))
            : new PluginCatalog();
        var bundle=Path.Combine(Storage.BundleRoot,"plugins","bundled");
        if(Directory.Exists(bundle))
        {
            bool changed=false;
            var bundleDirectories=Directory.GetDirectories(bundle);
            var bundleOrderPath=Path.Combine(Storage.BundleRoot,"plugins","bundled-order.json");
            if(File.Exists(bundleOrderPath))
            {
                try
                {
                    var order=JsonSerializer.Deserialize<string[]>(File.ReadAllText(bundleOrderPath)) ?? Array.Empty<string>();
                    Array.Sort(bundleDirectories,(left,right)=>
                    {
                        int leftOrder=Array.IndexOf(order,Path.GetFileName(left));
                        int rightOrder=Array.IndexOf(order,Path.GetFileName(right));
                        if(leftOrder<0)leftOrder=int.MaxValue;
                        if(rightOrder<0)rightOrder=int.MaxValue;
                        return leftOrder.CompareTo(rightOrder);
                    });
                }
                catch(JsonException) { }
            }
            foreach(string dir in bundleDirectories)
            {
                string id=Path.GetFileName(dir);
                if(catalog.SeenBundles.Contains(id))continue;
                try
                {
                    var package=PotPackage.Read(dir);
                    if(package.Id!=id)throw new InvalidDataException(UiText.Get("目录和插件 ID 不匹配"));
                    catalog.Add(package);
                    catalog.SeenBundles.Add(id);
                    changed=true;
                }
                catch(Exception ex) when(ex is IOException or UnauthorizedAccessException or InvalidDataException or JsonException)
                {catalog.LoadErrors.Add(id+"："+ex.Message);}
            }
            if(changed)catalog.Save();
        }
        return catalog;
    }
    private static string RelativeDirectory(PotPackage package)
    {
        var bundled = Path.Combine(Storage.BundleRoot, "plugins", "bundled", package.Id);
        var root = Path.GetFullPath(package.DirectoryPath).Equals(Path.GetFullPath(bundled), StringComparison.OrdinalIgnoreCase)
            ? Storage.BundleRoot : Storage.Root;
        return Path.GetRelativePath(Path.Combine(root, "plugins"), package.DirectoryPath);
    }

    public PluginInstance Add(PotPackage package)
    {
        var instance=new PluginInstance { Name=package.Display,Kind=package.Kind,Enabled=package.Id!=PotPackage.AnkiCollectionId,LocalOnly=package.Id is PotPackage.PaddleId or PotPackage.EcdictId,
            Directory=RelativeDirectory(package) };
        Services.Add(instance);
        return instance;
    }

    public PotPackage Install(string file)
    {
        var package=PotPackage.Install(file);
        var directory=RelativeDirectory(package);
        var matches=Services.Where(service=>
        {
            try{return service.Package().Id==package.Id;}
            catch(Exception ex) when(ex is IOException or InvalidDataException or JsonException){return false;}
        }).ToList();
        if(matches.Any(service=>service.Kind!=package.Kind))throw new InvalidOperationException(UiText.Get("同一插件 ID 的服务类型不一致"));
        var oldDirectories=matches.ToDictionary(service=>service,service=>service.Directory);
        PluginInstance? added=null;
        if(matches.Count==0)added=Add(package);
        else foreach(var service in matches)service.Directory=directory;
        try{Save();}
        catch
        {
            if(added!=null)Services.Remove(added);
            else foreach(var pair in oldDirectories)pair.Key.Directory=pair.Value;
            throw;
        }
        PotPackage.PruneInstalledVersions(package.Id,package.DirectoryPath);
        return package;
    }

    public void Save()=>Storage.WriteAtomic(CatalogPath,JsonSerializer.Serialize(this));
}
