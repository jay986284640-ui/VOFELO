using System.Text.Json;
using Acornima;
using Acornima.Ast;

namespace VOFELO;

public static class PluginValidation
{
    // Preserve catalog order and saved instances. A repaired package can be used on the next request.
    public static IEnumerable<(PluginInstance Service, PotPackage Package)> Available(this PluginCatalog catalog, string kind)
    {
        foreach (var service in catalog.Services)
            if (service.Enabled && service.Kind == kind && service.CheckPackage(out _) is { } package)
                yield return (service, package);
    }

    public static PotPackage? CheckPackage(this PluginInstance service, out string? error)
    {
        error = null;
        try
        {
            var package = service.Package();
            if (package.Kind != service.Kind)
                throw new InvalidDataException(UiText.Get("插件服务类型不匹配"));

            var directory = new DirectoryInfo(package.DirectoryPath);
            if ((directory.Parent?.Name == "bundled" && directory.Name != package.Id) ||
                (directory.Parent?.Parent?.Name == "installed" && directory.Parent.Name != package.Id))
                throw new InvalidDataException(UiText.Get("目录和插件 ID 不匹配"));

            // Parse without running third-party JavaScript in the UI process.
            var code = File.ReadAllText(Path.Combine(package.DirectoryPath, "main.js"));
            var script = new Parser().ParseScript(code);
            if (!script.Body.Any(node => DefinesEntry(node, service.Kind)))
                throw new InvalidDataException(UiText.Get("插件 ID、服务类型或 main.js 无效"));

            if (package.Id == PotPackage.EcdictId && !HasData(package.DirectoryPath, "stardict.db"))
                throw new InvalidDataException(UiText.Get("未找到 ECDICT 词典数据库。"));
            if (package.Id == PotPackage.PaddleId)
            {
                foreach (var model in package.Language.ToArray())
                    if (!HasData(package.DirectoryPath, $"models/config_{model.Value}.txt"))
                        package.Language.Remove(model.Key);
                if (package.Language.Count == 0 || !HasData(package.DirectoryPath, "PaddleOCR-json.exe"))
                    throw new InvalidDataException(UiText.Get("插件资源缺失或损坏"));
            }
            return package;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException
            or JsonException or ParseErrorException or ArgumentException or NotSupportedException)
        {
            error = ex.Message;
            return null;
        }
    }

    private static bool HasData(string directory, string file) =>
        new FileInfo(Path.Combine(directory, file)) is { Exists: true, Length: > 0 };

    private static bool DefinesEntry(Node statement, string name) => statement switch
    {
        FunctionDeclaration fn => fn.Id?.Name == name,
        VariableDeclaration vars => vars.Declarations.Any(v => v.Id is Identifier id && id.Name == name),
        ExpressionStatement { Expression: AssignmentExpression assignment } => assignment.Left switch
        {
            Identifier id => id.Name == name,
            MemberExpression { Property: Identifier property } => property.Name == name,
            _ => false
        },
        _ => false
    };
}
