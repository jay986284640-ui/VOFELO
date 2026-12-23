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
.\scripts\publish.ps1 -Runtime win-x64 -Lite
```

第一条命令生成标准版，第二条生成精简版。标准版和离线版使用 [settings-standard.json](../scripts/settings-standard.json)，精简版跳过插件下载并使用 [settings-lite.json](../scripts/settings-lite.json)，默认关闭翻译和 OCR 快捷键。模板以 `settings.defaults.json` 打包。用户保存的配置写入 `%LOCALAPPDATA%\VOFELO`。`-Lite` 与 `-Offline` 不能同时使用。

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

## 界面回归测试

在仓库根目录运行以下命令。桌面用例会切换窗口焦点，运行前请退出 VOFELO 并保持桌面解锁。要覆盖跨屏行为，连接两台缩放比例不同的显示器。单屏环境只能验证当前屏幕上的行为。

```powershell
.\scripts\test.ps1 -Suite Regression
.\scripts\test.ps1 -Suite Desktop -Case translation-monitors -NoBuild
.\scripts\test.ps1 -Suite Desktop -Case ocr-monitors -NoBuild
.\scripts\test.ps1 -Suite Desktop -Case popup-focus -NoBuild
```

| 用例 | 防止回归的问题 |
| --- | --- |
| `storage`、`theme` | 旧配置缺少主题、未知主题值、切换后未保存、插件表单裁字、下拉框显示内部键。离屏检查还覆盖 300% 缩放和负坐标屏幕。 |
| `translation-monitors` | 在屏幕边缘唤出或跨屏移动时，窗口停在原屏、超出工作区或内容缩短后未收起。 |
| `ocr-monitors` | OCR 未跟随鼠标所在屏幕、重复开窗、旧任务覆盖新图、置顶和重新框选时误关、失焦后残留。使用临时本地插件和合成图片。 |
| `popup-focus` | 绘制时属性面板误关，切换窗口、隐藏或最小化工具栏、关闭画布后面板残留，关闭透明度菜单时误关贴图。 |

设置环境变量 `VOFELO_THEME_PREVIEWS` 为输出目录后运行 `theme`，可生成设置、外观、插件配置、翻译和 OCR 的深浅色预览。
