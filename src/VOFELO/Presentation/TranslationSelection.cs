using System;
using System.Diagnostics;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows.Interop;
using Clipboard = System.Windows.Clipboard;

namespace VOFELO;

internal static class TranslationSelection
{
    private const int ClipboardUpdate = 0x031D;
    private const int CopyTimeoutMilliseconds = 1500;

    internal static async Task<(string Text, Rectangle Bounds)> ReadAsync(nint listenerWindow, Rectangle fallback)
    {
        nint origin = GetForegroundWindow();
        if (origin == 0)
            return ("", fallback);
        var selection = Task.Run(() => TranslationPlacement.ReadSelection(origin, fallback));
        await Task.WhenAny(selection, Task.Delay(120));
        if (GetForegroundWindow() == origin && selection.IsCompletedSuccessfully && selection.Result.Text.Length > 0)
            return selection.Result;

        var timer = Stopwatch.StartNew();
        while (ModifiersPressed() && timer.ElapsedMilliseconds < 2500 && GetForegroundWindow() == origin)
            await Task.Delay(25);
        if (GetForegroundWindow() != origin)
            return ("", fallback);
        if (selection.IsCompletedSuccessfully && selection.Result.Text.Length > 0)
            return selection.Result;
        if (ModifiersPressed())
            return ("", fallback);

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
            var copy = new[] { Key(0x11), Key(0x43), Key(0x43, up: true), Key(0x11, up: true) };
            if (SendInput((uint)copy.Length, copy, Marshal.SizeOf<Input>()) != (uint)copy.Length)
                return ("", fallback);

            timer.Restart();
            while (timer.ElapsedMilliseconds < CopyTimeoutMilliseconds && GetForegroundWindow() == origin)
            {
                if (selection.IsCompletedSuccessfully && selection.Result.Text.Length > 0)
                    return selection.Result;
                // Delayed rendering can leave the sequence number unchanged until the data is requested.
                if (clipboardUpdated || GetClipboardSequenceNumber() != beforeCopy || GetClipboardOwner() != previousOwner)
                {
                    try
                    {
                        string text = Clipboard.GetText();
                        if (GetForegroundWindow() == origin && !string.IsNullOrWhiteSpace(text))
                            return (text, selection.IsCompletedSuccessfully ? selection.Result.Bounds : fallback);
                    }
                    catch (COMException)
                    {
                        // The application handling Copy may still have the clipboard open.
                    }
                }
                await Task.Delay(25);
            }
            return ("", fallback);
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

    private static bool ModifiersPressed() =>
        GetAsyncKeyState(0x10) < 0 || GetAsyncKeyState(0x11) < 0 ||
        GetAsyncKeyState(0x12) < 0 || GetAsyncKeyState(0x5B) < 0 || GetAsyncKeyState(0x5C) < 0;

    private static Input Key(ushort key, bool up = false) => new()
    {
        Type = 1,
        Data = new InputData { Keyboard = new KeyboardInput { Key = key, Flags = up ? 2u : 0u } }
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
