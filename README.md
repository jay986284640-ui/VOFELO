# VOFELO

**一个解压即用的 Windows 办公助手。** 程序常驻托盘，用快捷键截图、提取图片文字、翻译选中的内容，也可以把生词收进 Anki。

[下载 Windows 版](https://github.com/jay986284640-ui/VOFELO/releases) · [使用指南](docs/user-guide.md) · [Anki 配置](docs/anki-setup.md)

## 功能一览

| 截图、标注与贴图 | 延时截图 |
| --- | --- |
| 自动推荐范围，也可跨屏框选。支持箭头、文字、马赛克和置顶贴图。<br><a href="docs/demos/capture.gif"><img src="docs/demos/capture.gif" width="400" alt="框选区域、画箭头并拖动置顶贴图"></a> | 按 `Ctrl+4` 倒计时后截图，可选 3、5 或 10 秒，适合截取临时弹出的菜单。<br><a href="docs/demos/delay.gif"><img src="docs/demos/delay.gif" width="400" alt="按 Ctrl+4 倒计时，打开菜单并进入截图编辑"></a> |
| **长截图**<br>纵向或横向滚动拼接，可查看预览并继续编辑长图。<br><a href="docs/demos/scroll.gif"><img src="docs/demos/scroll.gif" width="400" alt="滚动表格时预览拼接并打开长图编辑"></a> | **GIF 与区域录制**<br>选定区域后按 `G`，可录制最长 60 秒的 GIF 或最长 5 分钟的静音 MP4。<br><a href="docs/demos/record.gif"><img src="docs/demos/record.gif" width="400" alt="选定区域，开始录制并保存 GIF"></a> |
| **划词翻译与朗读**<br>选中文字后按 `Ctrl+2` 打开翻译。启用语音插件后支持朗读。<br><a href="docs/demos/translate.gif"><img src="docs/demos/translate.gif" width="400" alt="按 Ctrl+2 翻译选中的单词"></a> | **OCR 与 Anki**<br>框选图片文字，识别后可翻译。配置 AnkiConnect 后可添加词条。<br><a href="docs/demos/ocr.gif"><img src="docs/demos/ocr.gif" width="400" alt="框选图片中的单词并识别翻译"></a> |

- **截图历史**最多保留本次运行的 30 张截图，可用逗号和句号翻看并继续编辑。
- 在**外接服务**中导入、启停和排序 Pot 兼容插件，分别管理翻译、OCR、语音合成和单词本。
- 从托盘打开**常规设置**，可修改快捷键、设置开机启动，并为外接服务选择直连、系统代理或手动代理。

## 选择下载版本

| 版本 | 适合的场景 |
| --- | --- |
| 精简版（`VOFELO-win-x64-lite.zip`） | 只用截图、标注、贴图、长截图和录屏。不附带任何插件，默认不占用 `Ctrl+2` 和 `Ctrl+3`。 |
| 标准版（`VOFELO-win-x64.zip`） | 使用 Google 翻译，且网络可以访问该服务。 |
| ECDICT 版（`VOFELO-win-x64-ecdict.zip`） | 离线查英语单词的中文释义。随包提供的 Anki 插件仍需联网。 |

三个版本共用同一主程序。精简版保留 OCR 按钮和插件管理入口。需要翻译或 OCR 时，在「外接服务」导入并启用相应插件，再到「快捷键」勾选对应功能并保存。详见[精简版使用说明](docs/user-guide.md#精简版)。

## 便携免安装

发布包自带 .NET 运行时。把 ZIP 解压到你有写入权限的文件夹，双击 `VOFELO.exe` 即可使用。程序会出现在 Windows 任务栏的通知区域，右键图标即可进入配置。

快捷键、应用设置和插件保存在运行目录。想换位置时，先从托盘退出 VOFELO，再移动整个文件夹。换电脑或 Windows 用户后，已保存的插件密钥、代理密码可能需要重新填写。

## 功能详解

### 区域截图

按 `Ctrl+1` 进入截图模式。鼠标移到窗口上时，推荐框会随鼠标位置变化，单击即可采用。需要截取部分内容或同时截取两个屏幕时，按住鼠标左键拖出选区。选定后可拖动选区或拉动边缘调整大小。方向键可以每次移动选区 1 像素，`W`、`A`、`S`、`D` 可以每次移动指针 1 像素，反引号键用于切换是否显示捕获的指针。

### 裁剪、标注与导出

点击裁剪工具后拖动边框，灰色蒙版表示将裁掉的部分。按 `Enter` 应用裁剪，按 `Esc` 取消。标注栏提供形状、线条、书写、文字、标号和马赛克，可按工具调整颜色、粗细、填充或字体。添加文字时先点击落点，再输入并按 `Enter` 确认。已有标注可以选中移动，按 `Delete` 删除，或用 `Ctrl+Z` 和 `Ctrl+Y` 撤回与重做。

编辑完成后，可复制到剪贴板、保存为 PNG 或 JPEG，也可以直接把编辑后的图片送去识别文字。

### 置顶贴图与截图历史

点击「贴图置顶」可把截图留在桌面前方。在对照表格或文档时，可以拖动整张贴图、用方向键微调位置，或用滚轮缩放。右键菜单可以恢复原始大小、调整透明度、切换边框阴影或重新打开编辑栏。编辑时按 `Esc` 退出当前标注工具，再拖动贴图。

在截图选区或编辑状态下，按逗号或句号可以翻看历史截图，以原来的尺寸继续编辑。历史可在「常规设置」开关，本次运行最多保留 30 张，重启后清空。

### 延时截图

按 `Ctrl+4` 开始倒计时，再打开要截取的右键菜单或悬停提示。默认等待 3 秒，可在快捷键设置中改为 5 秒或 10 秒。到时会截取按下快捷键时鼠标所在的屏幕，并打开编辑界面供裁剪或标注。倒计时期间再按一次快捷键可取消。

### 横向与纵向长截图

在同一屏幕内框选网页、文档或表格的滚动区域，按英文 `L` 或点击「截长图模式」。可以手动滚动，也可以用工具栏自动向下或向右滚动。采集中的拼接结果会显示在预览中，发现错位时可撤销上一段，把页面滚回重叠处再继续。完成后可直接在长图上标注、复制、保存或置顶。

### GIF 与 MP4 区域录制

在同一屏幕内选好区域后，按英文 `G` 或点击录制按钮。录制栏可选择 GIF 或静音 MP4，默认 GIF、30 FPS，最高 60 FPS。点击开始后先选择输出位置，随后开始录制。录制过程中可暂停、继续、切换是否录入鼠标指针，或使用截图工具中的标注功能。

GIF 最长 60 秒，MP4 最长 5 分钟，暂停时间不计入时限。点击「停止并保存」或达到时限后生成文件。

### 划词翻译与语音朗读

在其他应用里选中文字并按 `Ctrl+2`，翻译窗口会在选区附近打开并调用启用的翻译插件。没有选中文字时可直接输入，按 `Enter` 翻译或按 `Shift+Enter` 换行。源语言默认自动检测，也可以手动选择源语言和目标语言。各插件的译文单独显示，可以折叠、选中部分文字或复制整段。

启用语音合成插件后，点击原文或译文旁的扬声器按钮即可朗读。需要一边处理文档一边看译文时，可以将翻译窗口置顶。

### 图片文字识别

按 `Ctrl+3` 框选屏幕上的文字。识别窗口左侧显示截图，右侧显示当前插件的识别结果。可切换已启用的 OCR 插件和它提供的语言或模型，再点击「重新识别」。可以单独复制原图或文字，也可以点击「翻译」把结果送入翻译窗口。使用远程识别时，应用会在发送选区图片前请求确认。

### 添加词条到 Anki

在 Anki 中安装 AnkiConnect 并打开 Anki，然后在 VOFELO 的「外接服务 → 单词本」启用随包提供的 Anki 插件，配置目标牌组、笔记类型和字段。在翻译窗口点击原文下方的「添加到单词本」，即可把单词或选中的短语写入指定牌组。随包插件会写入中文释义，并在查到时附上音标和例句。该插件默认关闭，查询释义仍需联网。[Anki 配置步骤](docs/anki-setup.md)

### 外接服务与网络代理

在「外接服务」中，可以为翻译、OCR、语音合成和单词本分别导入 Pot 兼容插件、启用或停用各项服务、调整插件顺序，并修改插件提供的配置。安装同一插件的新版本会替换旧版本并保留用户配置。也可以为单个插件禁止发起网络请求。[插件开发标准](docs/plugin-development.md)

常规设置提供直连、系统代理和手动代理三种模式。手动代理可填写协议、主机、端口以及需要的用户名和密码。通过本机 AnkiConnect 写入牌组时直接连接本机。

### 快捷键、开机启动与便携配置

右键托盘图标选择「配置」，可修改快捷键、关闭暂时不用的功能。「恢复默认」只重置键位和截图延迟时间，保留各项功能的勾选状态。快捷键冲突会在对应输入框旁显示黄色三角，悬停可查看原因。关闭设置窗口后，程序仍在托盘运行。启用开机启动后，VOFELO 会在登录 Windows 时启动。

快捷键、代理和插件配置随便携目录保存。迁移前先退出应用，再复制整个目录。换 Windows 用户或电脑后，受系统保护的密码和插件密钥可能需要重新填写。

### 版本与第三方许可

「关于应用」显示当前版本，并提供第三方许可入口。新版便携包在 GitHub Releases 下载。[查看发布版本](https://github.com/jay986284640-ui/VOFELO/releases)

## 插件仓库

VOFELO 的插件项目集中在 [vofelo-plugin](https://github.com/vofelo-plugin)。

| 插件 | 用途 | 代码仓库 |
| --- | --- | --- |
| Google 翻译 | 标准版随包提供的在线翻译 | [pot-google_translate](https://github.com/vofelo-plugin/pot-google_translate) |
| DeepSeek 翻译 | 通过自定义接入配置进行翻译 | [pot-app-translate-plugin-deepseek](https://github.com/vofelo-plugin/pot-app-translate-plugin-deepseek) |
| Anki · Google 翻译 | 将生词写入本机 Anki 牌组 | [pot-app-collection-plugin-anki-google](https://github.com/vofelo-plugin/pot-app-collection-plugin-anki-google) |
| ECDICT | ECDICT 版随包提供的离线英汉词典 | [上游仓库](https://github.com/pot-app/pot-app-translate-plugin-ecdict) |
| Paddle OCR | 本地图片文字识别 | [上游仓库](https://github.com/pot-app/pot-app-recognize-plugin-paddle) |
| 火山 TTS | 在线朗读原文或译文 | [上游仓库](https://github.com/TechDecryptor/pot-app-tts-plugin-volcengine) |

## 联系方式

联系邮箱 [jay986284640@gmail.com](mailto:jay986284640@gmail.com)。

[从源码构建](docs/development.md) · [插件开发标准](docs/plugin-development.md) · [第三方许可](THIRD-PARTY-NOTICES.txt)
