using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Windows;
using System.Windows.Data;
using System.Windows.Media;

namespace VOFELO;

// A bound brush stays live even when used in a sealed WPF template or a C# initializer.
public sealed class Palette : ResourceDictionary
{
    private sealed class Swatch(Color light, Color dark, Func<Color> contrast) : INotifyPropertyChanged
    {
        public Color Color => HighContrast ? contrast() : Dark ? dark : light;
        public event PropertyChangedEventHandler? PropertyChanged;
        public void Refresh() => PropertyChanged?.Invoke(this, new(nameof(Color)));
    }

    private static readonly Dictionary<string, (Swatch Source, SolidColorBrush Brush)> colors = new();
    internal static bool Dark { get; private set; } = true;
    internal static bool HighContrast { get; private set; }

    private static SolidColorBrush Define(string name, uint light, uint dark, Func<Color> contrast)
    {
        static Color Rgb(uint value) => Color.FromRgb((byte)(value >> 16), (byte)(value >> 8), (byte)value);
        var source = new Swatch(Rgb(light), Rgb(dark), contrast);
        var brush = new SolidColorBrush();
        BindingOperations.SetBinding(brush, SolidColorBrush.ColorProperty, new Binding(nameof(Swatch.Color)) { Source = source });
        colors.Add(name, (source, brush));
        return brush;
    }

    private static Color Surface() => SystemColors.WindowColor;
    private static Color Ink() => SystemColors.WindowTextColor;
    internal static readonly SolidColorBrush Canvas = Define(nameof(Canvas), 0xF3F4F6, 0x1C1C1E, Surface);
    internal static readonly SolidColorBrush Card = Define(nameof(Card), 0xFFFFFF, 0x27272A, Surface);
    internal static readonly SolidColorBrush Field = Define(nameof(Field), 0xFAFAFA, 0x323236, Surface);
    internal static readonly SolidColorBrush Text = Define(nameof(Text), 0x18181B, 0xF4F4F5, Ink);
    internal static readonly SolidColorBrush Muted = Define(nameof(Muted), 0x606068, 0xB1B1BA, Ink);
    internal static readonly SolidColorBrush Line = Define(nameof(Line), 0xDFE1E6, 0x46464B, Ink);
    internal static readonly SolidColorBrush Grip = Define(nameof(Grip), 0x85858F, 0x82828D, Ink);
    internal static readonly SolidColorBrush Hover = Define(nameof(Hover), 0xE9EDF2, 0x414147, () => SystemColors.ControlColor);
    internal static readonly SolidColorBrush Selected = Define(nameof(Selected), 0xDDF4F7, 0x193E46, Surface);
    internal static readonly SolidColorBrush Accent = Define(nameof(Accent), 0x007588, 0x43C8DF, () => SystemColors.HighlightColor);
    internal static readonly SolidColorBrush AccentText = Define(nameof(AccentText), 0x006878, 0x62D9EC, Ink);
    internal static readonly SolidColorBrush OnAccent = Define(nameof(OnAccent), 0xFFFFFF, 0x102226, () => SystemColors.HighlightTextColor);
    internal static readonly SolidColorBrush Danger = Define(nameof(Danger), 0xBA2532, 0xFF9298, Ink);
    internal static readonly SolidColorBrush Warning = Define(nameof(Warning), 0x925500, 0xFFD24A, Ink);
    internal static readonly SolidColorBrush Success = Define(nameof(Success), 0x187444, 0x86E4AB, Ink);

    public Palette()
    {
        foreach (var pair in colors) Add(pair.Key, pair.Value.Brush);
        Add(SystemColors.WindowBrushKey, Field);
        Add(SystemColors.ControlBrushKey, Card);
        Add(SystemColors.WindowTextBrushKey, Text);
        Add(SystemColors.ControlTextBrushKey, Text);
    }

    internal static void Update(bool dark, bool highContrast)
    {
        Dark = dark;
        HighContrast = highContrast;
        foreach (var color in colors.Values) color.Source.Refresh();
    }
}
