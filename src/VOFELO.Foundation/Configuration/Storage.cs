using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;

namespace VOFELO;
public sealed class Settings
{
    // Preserve pre-plugin settings on save without exposing credentials to imported plugins.
    [System.Text.Json.Serialization.JsonPropertyName("Anki")]
    [System.Text.Json.Serialization.JsonIgnore(Condition=System.Text.Json.Serialization.JsonIgnoreCondition.WhenWritingNull)]
    public JsonElement? LegacyAnki { get; set; }
    public string ProxyMode { get; set; } = "System";
    public string ProxyUrl { get; set; } = "";
    public string ProxyUsername { get; set; } = "";
    public string ProtectedProxyPassword { get; set; } = "";
    public bool HistoryEnabled { get; set; } = true;
    public string TranslationTarget { get; set; } = "zh_cn";
    public string? OcrServiceKey { get; set; }
    public Dictionary<string, string> OcrModels { get; set; } = new();
    private string uiLanguage = "zh-CN";
    public string UiLanguage
    {
        get => uiLanguage;
        set => uiLanguage = UiText.Normalize(value);
    }
    private string themeMode = "System";
    public string ThemeMode
    {
        get => themeMode;
        set => themeMode = value is "Light" or "Dark" ? value : "System";
    }
    private int delaySeconds=3;
    public int DelayedCaptureSeconds { get=>delaySeconds; set=>delaySeconds=value is 3 or 5 or 10 ? value : 3; }
    public Dictionary<string,bool> ShortcutEnabled { get; set; } = new() { ["区域截图"]=true,["选中文字翻译"]=true,["截图 OCR"]=true,["延时截图"]=true };
    public Dictionary<string,string> ExtraHotkeys { get; set; } = new() { ["延时截图"]="Ctrl+D4" };
    public string CaptureHotkey { get; set; } = "Ctrl+D1";
    public string TranslateHotkey { get; set; } = "Ctrl+D2";
    public string OcrHotkey { get; set; } = "Ctrl+D3";
}
public static class Storage
{
    public static string Root { get; set; } = Path.Combine(
        Environment.GetEnvironmentVariable("LOCALAPPDATA") ??
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "VOFELO");
    public static string BundleRoot { get; set; } = AppContext.BaseDirectory;
    private static string SettingsPath => Path.Combine(Root, "settings.json");

    public static Settings Load()
    {
        if (File.Exists(SettingsPath))
            return ReadSettings(File.ReadAllText(SettingsPath));

        // Old portable releases wrote beside the executable. Leave the original intact.
        var legacy = Path.Combine(BundleRoot, "settings.json");
        if (File.Exists(legacy))
        {
            var json = File.ReadAllText(legacy);
            var settings = ReadSettings(json);
            WriteAtomic(SettingsPath, json);
            return settings;
        }

        var defaults = Path.Combine(BundleRoot, "settings.defaults.json");
        return File.Exists(defaults) ? ReadSettings(File.ReadAllText(defaults)) : new Settings();
    }

    private static Settings ReadSettings(string json)
    {
        var settings=JsonSerializer.Deserialize<Settings>(json) ?? throw new InvalidDataException(UiText.Get("配置文件内容为空。"));
        foreach(var removed in new[]{"GIF 录制","剪贴板翻译"})
        {
            settings.ShortcutEnabled?.Remove(removed);
            settings.ExtraHotkeys?.Remove(removed);
        }
        return settings;
    }

    public static void Save(Settings value) =>
        WriteAtomic(SettingsPath, JsonSerializer.Serialize(value, new JsonSerializerOptions { WriteIndented = true }));

    public static void WriteAtomic(string path, string contents)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path))!);
        var temp = path + ".tmp";
        try
        {
            using (var stream = new FileStream(temp, FileMode.Create, FileAccess.Write, FileShare.None))
            {
                var bytes = new UTF8Encoding(false).GetBytes(contents); stream.Write(bytes); stream.Flush(true);
            }
            if (File.Exists(path)) File.Replace(temp, path, path + ".bak"); else File.Move(temp, path);
        }
        finally { if (File.Exists(temp)) File.Delete(temp); }
    }
}
