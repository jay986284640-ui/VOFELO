using System.IO;
using System.Text.Json;

namespace VOFELO;

public sealed record CollectionEntry(string Word, string Phonetic, string Meaning, string Example);

public sealed record VocabularyTranslation(string Meaning, string Phonetic = "", string Example = "", JsonElement? Dictionary = null)
{
    public static VocabularyTranslation Read(string json)
    {
        var value = JsonSerializer.Deserialize<JsonElement>(json);
        if (value.ValueKind == JsonValueKind.String) return new(value.GetString()!);
        if (value.ValueKind != JsonValueKind.Object) throw new InvalidDataException(UiText.Get("翻译插件返回了无效的词典结果"));
        static IEnumerable<JsonElement> Items(JsonElement obj, string name) =>
            obj.ValueKind == JsonValueKind.Object && obj.TryGetProperty(name, out var list) && list.ValueKind == JsonValueKind.Array
                ? list.EnumerateArray() : Enumerable.Empty<JsonElement>();
        static string Text(JsonElement obj, string name) =>
            obj.ValueKind == JsonValueKind.Object && obj.TryGetProperty(name, out var field) && field.ValueKind == JsonValueKind.String
                ? field.GetString()! : "";
        var lines = Items(value, "explanations").Select(e => (Text(e, "trait") + " " +
            string.Join("；", Items(e, "explains").Where(x => x.ValueKind == JsonValueKind.String).Select(x => x.GetString()))).Trim());
        return new(string.Join("\n", lines), string.Join(" / ", Items(value, "pronunciations").Select(x => Text(x,"symbol")).Where(x => x.Length > 0)),
            Items(value, "sentence").Select(x => Text(x,"source")).FirstOrDefault(x => x.Length > 0) ?? "", value);
    }

    public JsonElement Target(CollectionEntry entry)
    {
        if (Dictionary is null) return JsonSerializer.SerializeToElement(entry.Meaning);
        if (entry.Meaning == Meaning && entry.Phonetic == Phonetic && entry.Example == Example) return Dictionary.Value;
        return JsonSerializer.SerializeToElement(new {
            explanations = new[] { new { trait = "", explains = new[] { entry.Meaning } } },
            pronunciations = entry.Phonetic.Length == 0 ? [] : new[] { new { symbol = entry.Phonetic } },
            sentence = entry.Example.Length == 0 ? [] : new[] { new { source = entry.Example } }
        });
    }
}
