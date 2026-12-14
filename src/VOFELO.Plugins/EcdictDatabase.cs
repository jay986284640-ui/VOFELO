using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;

namespace VOFELO;

internal static class EcdictDatabase
{
    internal const string PluginPath = "sqlite:plugins/translate/" + PotPackage.EcdictId + "/stardict.db";
    internal const string PluginQuery = "SELECT * FROM stardict WHERE word = $1";
    private const string Lookup = "SELECT phonetic, translation, tag, exchange FROM stardict WHERE word = ? COLLATE NOCASE LIMIT 1";
    private const int ReadOnly = 1;
    private const int Row = 100;
    private const int Done = 101;

    internal static string Select(string directory, string path, string query, string word)
    {
        if (path != PluginPath || query != PluginQuery)
            throw new NotSupportedException(UiText.Get("ECDICT 仅支持包内词典的单词查询。"));

        string databasePath = Path.Combine(directory, "stardict.db");
        if (!File.Exists(databasePath))
            throw new FileNotFoundException(UiText.Get("未找到 ECDICT 词典数据库。"), databasePath);

        int openResult = sqlite3_open_v2(databasePath, out var database, ReadOnly, 0);
        try
        {
            Check(openResult, database);
            Check(sqlite3_prepare_v2(database, Lookup, -1, out var statement, 0), database);
            try
            {
                Check(sqlite3_bind_text(statement, 1, word.Trim(), -1, new IntPtr(-1)), database);
                int result = sqlite3_step(statement);
                if (result == Done)
                    throw new InvalidDataException(UiText.Get("ECDICT 词典中没有找到该词条。"));
                if (result != Row)
                    Check(result, database);

                string Column(int index) => Marshal.PtrToStringUTF8(sqlite3_column_text(statement, index)) ?? "";
                return JsonSerializer.Serialize(new[] { new {
                    phonetic = Column(0), translation = Column(1), tag = Column(2), exchange = Column(3)
                } });
            }
            finally { sqlite3_finalize(statement); }
        }
        finally { if (database != 0) sqlite3_close(database); }
    }

    private static void Check(int result, nint database)
    {
        if (result == 0) return;
        string? error = database == 0 ? null : Marshal.PtrToStringUTF8(sqlite3_errmsg(database));
        throw new InvalidDataException(UiText.Format("无法读取 ECDICT 词典（SQLite {0}）：{1}", result, error));
    }

    private const string Library = "winsqlite3.dll";

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern int sqlite3_open_v2([MarshalAs(UnmanagedType.LPUTF8Str)] string filename, out nint database, int flags, nint vfs);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern int sqlite3_prepare_v2(nint database, [MarshalAs(UnmanagedType.LPUTF8Str)] string sql, int length, out nint statement, nint tail);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern int sqlite3_bind_text(nint statement, int index, [MarshalAs(UnmanagedType.LPUTF8Str)] string text, int length, nint destructor);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern int sqlite3_step(nint statement);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern nint sqlite3_column_text(nint statement, int index);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern nint sqlite3_errmsg(nint database);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern int sqlite3_finalize(nint statement);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    private static extern int sqlite3_close(nint database);
}
