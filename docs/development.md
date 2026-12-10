# VOFELO 开发指南

## 从源码运行或打包

在 Windows 安装 .NET 10 SDK，从仓库根目录执行：

```powershell
dotnet build VOFELO.slnx -c Release
dotnet run --project src/VOFELO/VOFELO.csproj -c Release
```

生成自带运行时的便携包：

```powershell
.\scripts\publish.ps1 -Runtime win-x64
```

脚本也接受 `win-x86`。输出位于 `dist/`，如同名输出目录已存在，先移走旧目录。各架构随附的插件和校验值见 [发布清单](../scripts/plugin-release.json)。

GitHub 首次发布和 Actions 自动构建步骤见[发布指南](release.md)。

| 目录 | 内容 |
| --- | --- |
| `src/VOFELO/Presentation/` | 设置、翻译和 OCR 窗口 |
| `src/VOFELO/Capture/` | 截图、批注、贴图、滚动拼接和区域录制 |
| `src/VOFELO.Foundation/` | 配置存储、快捷键、网络代理等基础服务 |
| `src/VOFELO.Plugins/` | Pot 插件导入、配置和运行 |
| `tests/`、`scripts/` | 检查项目、资源生成和发布脚本 |

界面图标使用 Microsoft Fluent UI System Icons（MIT）。许可说明随应用发布，见 [第三方许可声明](../THIRD-PARTY-NOTICES.txt)。
