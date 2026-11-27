using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
namespace VOFELO;
public static class WordExchange
{
    public static List<Word> Normalize(IEnumerable<Word> words)
    {
        var result=new List<Word>(); var seen=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach(var word in words)
        {
            if(word is null || string.IsNullOrWhiteSpace(word.Text))throw new InvalidDataException("单词记录必须包含非空 Text 字段。");
            var normalized=new Word(word.Text.Trim(),word.Meaning ?? "",word.Example ?? "");
            if(seen.Add(normalized.Text))result.Add(normalized);
        }
        return result;
    }
    public static string Export(IEnumerable<Word> words,bool csv)
    {
        if(!csv)return string.Join(Environment.NewLine,words.Select(x=>JsonSerializer.Serialize(x)));
        string Quote(string s)=>"\""+s.Replace("\"","\"\"")+"\"";
        return "Text,Meaning,Example\r\n"+string.Join("\r\n",words.Select(w=>string.Join(',',Quote(w.Text),Quote(w.Meaning),Quote(w.Example))));
    }
    public static List<Word> Import(string contents,bool csv)
    {
        if(!csv) return Normalize(contents.Split('\n').Where(x=>!string.IsNullOrWhiteSpace(x)).Select(x=>JsonSerializer.Deserialize<Word>(x) ?? throw new InvalidDataException("TXT 记录为空")).ToList());
        var rows=new List<List<string>>(); var row=new List<string>(); var field=new StringBuilder(); bool quoted=false;
        for(int i=0;i<contents.Length;i++)
        {
            char c=contents[i];
            if(c=='"') { if(quoted && i+1<contents.Length && contents[i+1]=='"') {field.Append('"');i++;} else quoted=!quoted; }
            else if(!quoted && c==',') {row.Add(field.ToString());field.Clear();}
            else if(!quoted && (c=='\r'||c=='\n')) { if(c=='\r' && i+1<contents.Length && contents[i+1]=='\n')i++; row.Add(field.ToString());field.Clear();if(row.Any(x=>x.Length>0))rows.Add(row);row=new(); }
            else field.Append(c);
        }
        if(quoted)throw new InvalidDataException("CSV 引号未闭合。");
        if(field.Length>0||row.Count>0) {row.Add(field.ToString());rows.Add(row);}
        if(rows.Count>0 && rows[0].SequenceEqual(new[] {"Text","Meaning","Example"}))rows.RemoveAt(0);
        return Normalize(rows.Select(r=>r.Count==3?new Word(r[0],r[1],r[2]):throw new InvalidDataException("CSV 必须包含 Text,Meaning,Example 三列。")).ToList());
    }
}
