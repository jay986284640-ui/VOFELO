using System.IO;

namespace VOFELO;

public static class UiText
{
    private static readonly Dictionary<string, string[]> Rows = new(StringComparer.Ordinal);
    private static readonly string[] Codes;
    private static volatile int column;

    static UiText()
    {
        using var reader = new StreamReader(typeof(UiText).Assembly.GetManifestResourceStream("VOFELO.Strings.tsv")!);
        Codes = reader.ReadLine()!.Split('\t');
        while (reader.ReadLine() is string line)
        {
            var cells = line.Replace(@"\s", " ").Split('\t');
            if (cells.Length != Codes.Length || cells.Any(string.IsNullOrWhiteSpace))
                throw new InvalidDataException($"Invalid translation row: {cells[0]}");
            Rows.Add(cells[0], cells);
        }
    }

    public static string Normalize(string? code) => code != null && Codes.Contains(code) ? code : Codes[0];
    public static string Language
    {
        get => Codes[column];
        set => column = Array.IndexOf(Codes, Normalize(value));
    }

    public static string Get(string key) => Rows.TryGetValue(key, out var row) ? row[column] : key;
    public static string Format(string key, params object?[] args) =>
        string.Format(System.Globalization.CultureInfo.CurrentCulture, Get(key), args);
}
