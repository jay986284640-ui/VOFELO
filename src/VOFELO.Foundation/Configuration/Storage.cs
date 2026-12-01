using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;

namespace VOFELO;
public sealed class Settings
{
    public string BaseUrl { get; set; } = "https://api.deepseek.com/v1";
    public string Model { get; set; } = "";
    public string Prompt { get; set; } = "请将以下英文翻译成中文，保持原意。仅输出译文：\n{text}";
    public string ProtectedKey { get; set; } = "";
    public string OcrUrl { get; set; } = "";
    public string ProtectedOcrKey { get; set; } = "";
    public string ProxyMode { get; set; } = "System";
    public string ProxyUrl { get; set; } = "";
    public bool HistoryEnabled { get; set; } = true;
    private int delaySeconds=3;
    public int DelayedCaptureSeconds { get=>delaySeconds; set=>delaySeconds=value is 3 or 5 or 10 ? value : 3; }
    public Dictionary<string,bool> ShortcutEnabled { get; set; } = new() { ["区域截图"]=true,["选中文字翻译"]=true,["截图 OCR"]=true,["延时截图"]=false };
    public Dictionary<string,string> ExtraHotkeys { get; set; } = new() { ["延时截图"]="Ctrl+Alt+J" };
    public string CaptureHotkey { get; set; } = "Ctrl+Alt+A";
    public string TranslateHotkey { get; set; } = "Ctrl+Alt+Q";
    public string OcrHotkey { get; set; } = "Ctrl+Alt+X";
}
public static class Storage
{
    public static string Root { get; set; } = AppContext.BaseDirectory;
    private static string SettingsPath => Path.Combine(Root, "settings.json");

    public static Settings Load()
    {
        var path = SettingsPath;
        return File.Exists(path) ? ReadSettings(File.ReadAllText(path)) : new Settings();
    }

    private static Settings ReadSettings(string json)
    {
        var settings=JsonSerializer.Deserialize<Settings>(json) ?? throw new InvalidDataException("配置文件内容为空。");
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
    // Each TXT line is one escaped JSON record, preserving tabs/newlines in fields.
    public static List<Word> LoadWords()
    {
        var path = Path.Combine(Root, "words.txt");
        if (!File.Exists(path)) return new();
        try { return WordExchange.Normalize(File.ReadLines(path).Where(x => !string.IsNullOrWhiteSpace(x)).Select(x => JsonSerializer.Deserialize<Word>(x) ?? throw new InvalidDataException("单词记录不能为空。")).ToList()); }
        catch (JsonException ex) { throw new InvalidDataException("单词本格式损坏，已保留原文件。可从 words.txt.bak 恢复。", ex); }
    }
    public static void SaveWords(IEnumerable<Word> words) => WriteAtomic(Path.Combine(Root, "words.txt"), string.Join(Environment.NewLine, WordExchange.Normalize(words).Select(x => JsonSerializer.Serialize(x))));
}
public sealed record Word(string Text, string Meaning, string Example)
{
    public override string ToString() => Text + " — " + Meaning;
}
