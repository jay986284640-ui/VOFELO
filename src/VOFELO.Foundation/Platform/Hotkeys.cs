using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Windows.Input;
using System.Windows.Interop;

namespace VOFELO;
public sealed class Hotkeys : IDisposable
{
    [DllImport("user32.dll", SetLastError = true)] private static extern bool RegisterHotKey(IntPtr window, int id, uint modifiers, uint key);
    [DllImport("user32.dll")] private static extern bool UnregisterHotKey(IntPtr window, int id);
    private readonly HwndSource source;
    private readonly Dictionary<int, Action> actions = new();
    public Hotkeys(IntPtr handle) { source = HwndSource.FromHwnd(handle); source.AddHook(Hook); }
    public void Register(int id, string shortcut, Action action)
    {
        if (string.IsNullOrWhiteSpace(shortcut)) return;
        var parts = shortcut.Split('+', StringSplitOptions.TrimEntries); uint modifiers = 0x4000;
        for (var i = 0; i < parts.Length - 1; i++) modifiers |= parts[i].ToLowerInvariant() switch { "ctrl" => 2u, "alt" => 1u, "shift" => 4u, "win" => 8u, _ => throw new FormatException(UiText.Get("无效快捷键修饰键。")) };
        if (!Enum.TryParse<Key>(parts[^1], true, out var key) || key == Key.None) throw new FormatException(UiText.Get("无效快捷键按键。"));
        if (!RegisterHotKey(source.Handle, id, modifiers, (uint)KeyInterop.VirtualKeyFromKey(key))) throw new InvalidOperationException(UiText.Format("快捷键 {0} 注册失败，请修改设置以避免冲突。", shortcut));
        actions.Add(id, action);
    }
    public void Clear() { foreach (var id in actions.Keys) UnregisterHotKey(source.Handle, id); actions.Clear(); }
    private IntPtr Hook(IntPtr hwnd, int msg, IntPtr w, IntPtr l, ref bool handled) { if (msg == 0x0312 && actions.TryGetValue(w.ToInt32(), out var action)) { handled = true; action(); } return IntPtr.Zero; }
    public void Dispose() { Clear(); source.RemoveHook(Hook); }
}
