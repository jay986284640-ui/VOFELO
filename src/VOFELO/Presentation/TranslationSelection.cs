using System;
using System.Diagnostics;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows.Input;
using System.Windows.Interop;
using Clipboard = System.Windows.Clipboard;

namespace VOFELO;

internal static class TranslationSelection
{
    private const int ClipboardUpdate = 0x031D;
    private const int CopyTimeoutMilliseconds = 1800;
    private const int CopyRetryMilliseconds = 400;
    private const int CopyIdleMilliseconds = 600;
    private const ushort AltMenuMaskKey = 0xE8;

    internal static async Task<(string Text, Rectangle Bounds)> ReadAsync(nint listenerWindow, Rectangle fallback, string shortcut)
    {
        nint origin = GetForegroundWindow();
        if (origin == 0)
            return ("", fallback);

        // RegisterHotKey consumes the letter. Without another key event, the
        // source window can interpret the Alt release as a standalone menu key.
        if (KeyDown(0x12) && !KeyDown(0x11) && !KeyDown(0x10))
            SendKeys(Key(AltMenuMaskKey), Key(AltMenuMaskKey, up: true));

        int shortcutKey = Enum.TryParse<System.Windows.Input.Key>(shortcut[(shortcut.LastIndexOf('+') + 1)..].Trim(), true, out var key)
            ? KeyInterop.VirtualKeyFromKey(key) : 0;
        var selection = Task.Run(() => TranslationPlacement.ReadSelection(origin, fallback));
        await Task.WhenAny(selection, Task.Delay(120));
        if (GetForegroundWindow() == origin && selection.IsCompletedSuccessfully && selection.Result.Text.Length > 0)
            return selection.Result;

        await WaitForShortcutRelease(() => ShortcutPressed(shortcutKey), () => GetForegroundWindow() == origin);
        if (GetForegroundWindow() != origin)
            return ("", fallback);
        if (selection.IsCompletedSuccessfully && selection.Result.Text.Length > 0)
            return selection.Result;
        if (ShortcutPressed(shortcutKey))
            return ("", fallback);

        // The source application can still be processing the shortcut's key-up events.
        await Task.Delay(70);
        if (GetForegroundWindow() != origin || ShortcutPressed(shortcutKey))
            return ("", fallback);
        if (selection.IsCompletedSuccessfully && selection.Result.Text.Length > 0)
            return selection.Result;

        var listener = HwndSource.FromHwnd(listenerWindow);
        bool clipboardUpdated = false;
        nint OnMessage(nint hwnd, int message, nint wParam, nint lParam, ref bool handled)
        {
            if (message == ClipboardUpdate)
                clipboardUpdated = true;
            return 0;
        }

        bool listening = listener != null && AddClipboardFormatListener(listenerWindow);
        if (listening)
            listener!.AddHook(OnMessage);
        try
        {
            uint beforeCopy = GetClipboardSequenceNumber();
            nint previousOwner = GetClipboardOwner();
            if (!SendCopy(0x43))
                return ("", fallback);

            return await ReadCopyResultAsync(
                () => selection.IsCompletedSuccessfully ? selection.Result : ("", fallback),
                () => GetForegroundWindow() == origin,
                () => !ShortcutPressed(shortcutKey),
                () => clipboardUpdated || GetClipboardSequenceNumber() != beforeCopy || GetClipboardOwner() != previousOwner,
                Clipboard.GetText,
                () => SendCopy(0x2D, extended: true),
                fallback);
        }
        finally
        {
            if (listening)
            {
                RemoveClipboardFormatListener(listenerWindow);
                if (!listener!.IsDisposed)
                    listener.RemoveHook(OnMessage);
            }
        }
    }

    internal static async Task<(string Text, Rectangle Bounds)> ReadCopyResultAsync(
        Func<(string Text, Rectangle Bounds)> readSelection, Func<bool> sameWindow, Func<bool> keysReleased,
        Func<bool> clipboardChanged, Func<string> readClipboard, Action retryCopy, Rectangle fallback,
        Func<int, Task>? delay = null, Func<long>? elapsedMilliseconds = null)
    {
        var timer = Stopwatch.StartNew();
        delay ??= milliseconds => Task.Delay(milliseconds);
        elapsedMilliseconds ??= () => timer.ElapsedMilliseconds;
        bool fallbackSent = false;
        bool updateSeen = false;
        while (elapsedMilliseconds() < CopyTimeoutMilliseconds && sameWindow())
        {
            var selection = readSelection();
            if (selection.Text.Length > 0)
                return selection;
            // Delayed rendering may only signal through the listener or a new clipboard owner.
            if (clipboardChanged())
            {
                updateSeen = true;
                try
                {
                    string text = readClipboard();
                    if (sameWindow() && !string.IsNullOrWhiteSpace(text))
                        return (text, readSelection().Bounds);
                }
                catch (COMException)
                {
                    // The application handling Copy may still have the clipboard open.
                }
            }
            // With no selection neither copy shortcut normally produces an update.
            // Keep the full timeout for providers still rendering clipboard data.
            if (!updateSeen && elapsedMilliseconds() >= CopyIdleMilliseconds)
                break;
            if (!fallbackSent && keysReleased() && elapsedMilliseconds() >= CopyRetryMilliseconds)
            {
                fallbackSent = true;
                if (sameWindow())
                    retryCopy();
            }
            await delay(25);
        }
        return ("", fallback);
    }

    internal static async Task WaitForShortcutRelease(Func<bool> shortcutPressed, Func<bool> sameWindow,
        Func<int, Task>? delay = null, Func<long>? elapsedMilliseconds = null)
    {
        var timer = Stopwatch.StartNew();
        delay ??= milliseconds => Task.Delay(milliseconds);
        elapsedMilliseconds ??= () => timer.ElapsedMilliseconds;
        while (shortcutPressed() && elapsedMilliseconds() < 2500 && sameWindow())
            await delay(25);
    }

    private static bool KeyDown(int key) => key != 0 && GetAsyncKeyState(key) < 0;

    private static bool ShortcutPressed(int key) =>
        KeyDown(key) || KeyDown(0x10) || KeyDown(0x11) || KeyDown(0x12) || KeyDown(0x5B) || KeyDown(0x5C);

    private static bool SendCopy(ushort key, bool extended = false) =>
        SendKeys(Key(0x11), Key(key, extended: extended), Key(key, up: true, extended: extended), Key(0x11, up: true));

    private static bool SendKeys(params Input[] keys) =>
        SendInput((uint)keys.Length, keys, Marshal.SizeOf<Input>()) == (uint)keys.Length;

    private static Input Key(ushort key, bool up = false, bool extended = false) => new()
    {
        Type = 1,
        Data = new InputData { Keyboard = new KeyboardInput { Key = key, Flags = (up ? 2u : 0u) | (extended ? 1u : 0u) } }
    };

    [StructLayout(LayoutKind.Sequential)]
    private struct Input { public uint Type; public InputData Data; }

    [StructLayout(LayoutKind.Explicit)]
    private struct InputData
    {
        [FieldOffset(0)] public KeyboardInput Keyboard;
        [FieldOffset(0)] public MouseInput Mouse;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct KeyboardInput
    {
        public ushort Key, Scan;
        public uint Flags, Time;
        public nuint ExtraInfo;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct MouseInput
    {
        public int X, Y;
        public uint Data, Flags, Time;
        public nuint ExtraInfo;
    }

    [DllImport("user32.dll")] private static extern nint GetForegroundWindow();
    [DllImport("user32.dll")] private static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] private static extern uint GetClipboardSequenceNumber();
    [DllImport("user32.dll")] private static extern nint GetClipboardOwner();
    [DllImport("user32.dll")] private static extern bool AddClipboardFormatListener(nint hwnd);
    [DllImport("user32.dll")] private static extern bool RemoveClipboardFormatListener(nint hwnd);
    [DllImport("user32.dll")] private static extern uint SendInput(uint count, [In] Input[] input, int size);
}
