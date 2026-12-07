using System;
using System.IO;
using System.Linq;
using VOFELO;
var directory=Path.Combine(Path.GetTempPath(),"vofelo-storage-check-"+Guid.NewGuid());
Directory.CreateDirectory(directory); Storage.Root=directory;
try
{
    void Check(bool condition,string label) { if(!condition)throw new Exception(label); Console.WriteLine("PASS "+label); }
    var legacyJson="""{"BaseUrl":"https://legacy.invalid","OcrUrl":"https://legacy.invalid/ocr","ProxyMode":"Direct","HistoryEnabled":false}""";
    File.WriteAllText(Path.Combine(directory,"settings.json"),legacyJson);
    Check(Storage.Load().ProxyMode=="Direct","read settings from the executable directory and ignore retired service settings");
    var otherBuild=Path.Combine(directory,"next-build");
    Directory.CreateDirectory(otherBuild);
    Storage.Root=otherBuild;
    Check(Storage.Load().ProxyMode==new Settings().ProxyMode,"separate executable directories have independent settings");
    File.Copy(Path.Combine(directory,"settings.json"),Path.Combine(otherBuild,"settings.json"));
    var restored=Storage.Load();
    Check(restored.ProxyMode=="Direct" && !restored.HistoryEnabled,"moving settings with the app preserves saved values");
    Storage.Save(new Settings { ProxyMode="Direct" });
    Storage.Root=directory;
    Check(Storage.Load().ProxyMode=="Direct","saving a portable copy preserves the original configuration");
    var defaults=new Settings();
    Check(defaults.DelayedCaptureSeconds==3 && new Settings {DelayedCaptureSeconds=37}.DelayedCaptureSeconds==3,"delay defaults to three seconds");
    Storage.Save(new Settings {DelayedCaptureSeconds=10});
    Check(Storage.Load().DelayedCaptureSeconds==10,"capture delay persists");
    var defaultKeys=new[] {defaults.CaptureHotkey,defaults.TranslateHotkey,defaults.OcrHotkey}.Concat(defaults.ExtraHotkeys.Values).ToList();
    Check(defaultKeys.All(key=>key.StartsWith("Ctrl+Alt+") && key.Split('+').Length==3) && defaultKeys.Distinct(StringComparer.OrdinalIgnoreCase).Count()==defaultKeys.Count,"default shortcut prefix and uniqueness");
    Check(defaults.ShortcutEnabled.Count==4 && defaults.ShortcutEnabled.Count(pair=>pair.Value)==3 && !defaults.ShortcutEnabled["延时截图"],"three enabled shortcuts and optional delayed capture");
    Check(!defaults.ExtraHotkeys.ContainsKey("长截图") && !defaults.ShortcutEnabled.ContainsKey("长截图"),"long capture is a local capture action");
    Check(!defaults.ExtraHotkeys.ContainsKey("窗口截图") && !defaults.ShortcutEnabled.ContainsKey("窗口截图"),"window selection has no dedicated global shortcut");
    Storage.Save(new Settings {CaptureHotkey="Ctrl+Alt+K",ExtraHotkeys=new() { ["剪贴板翻译"]="Ctrl+Alt+B", ["GIF 录制"]="Ctrl+Alt+G" },ShortcutEnabled=new() { ["区域截图"]=false, ["剪贴板翻译"]=true, ["GIF 录制"]=true }});
    var customKeys=Storage.Load();Check(customKeys.CaptureHotkey=="Ctrl+Alt+K" && customKeys.ExtraHotkeys.Count==0 && customKeys.ShortcutEnabled.Count==1 && !customKeys.ShortcutEnabled["区域截图"],"retired shortcuts removed while custom keys and disabled state are preserved");
    Storage.Save(new Settings { ProxyMode="Direct" }); Check(Storage.Load().ProxyMode=="Direct","settings roundtrip");
    Storage.Save(new Settings { ProxyMode="Custom",ProxyUrl="socks5://127.0.0.1:1080" });
    var proxySettings=Storage.Load(); Check(proxySettings.ProxyMode=="Custom" && proxySettings.ProxyUrl=="socks5://127.0.0.1:1080","proxy settings roundtrip");
    var shortcutSettings=new Settings(); shortcutSettings.ExtraHotkeys["延时截图"]="Ctrl+Shift+G"; Storage.Save(shortcutSettings); Check(Storage.Load().ExtraHotkeys["延时截图"]=="Ctrl+Shift+G","additional shortcuts roundtrip");

}
finally { Directory.Delete(directory,true); }
