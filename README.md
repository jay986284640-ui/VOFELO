# VOFELO

**一个解压即用的 Windows 办公助手。** 程序常驻托盘，用快捷键截图、提取图片文字、翻译选中的内容，也可以把生词收进 Anki。

[下载 Windows 版](https://github.com/jay986284640-ui/VOFELO/releases) · [使用指南](docs/user-guide.md) · [Anki 配置](docs/anki-setup.md)

## 功能一览

| 截图、标注与贴图 | 延时截图 |
| --- | --- |
| 自动推荐范围，也可跨屏框选。支持箭头、文字、马赛克和置顶贴图。<br><a href="docs/demos/capture.gif"><img src="docs/demos/capture.gif" width="400" alt="框选区域、画箭头并拖动置顶贴图"></a> | 按 `Ctrl+4` 倒计时后截图，可选 3、5 或 10 秒，适合截取临时弹出的菜单。<br><a href="docs/demos/delay.gif"><img src="docs/demos/delay.gif" width="400" alt="按 Ctrl+4 倒计时，打开菜单并进入截图编辑"></a> |
| **长截图**<br>纵向或横向滚动拼接，可查看预览并继续编辑长图。<br><a href="docs/demos/scroll.gif"><img src="docs/demos/scroll.gif" width="400" alt="滚动表格时预览拼接并打开长图编辑"></a> | **GIF 与区域录制**<br>选定区域后按 `G`，可录制最长 60 秒的 GIF 或最长 5 分钟的静音 MP4。<br><a href="docs/demos/record.gif"><img src="docs/demos/record.gif" width="400" alt="选定区域，开始录制并保存 GIF"></a> |
| **划词翻译与朗读**<br>选中文字后按 `Ctrl+2` 打开翻译。启用语音插件后支持朗读。<br><a href="docs/demos/translate.gif"><img src="docs/demos/translate.gif" width="400" alt="按 Ctrl+2 翻译选中的单词"></a> | **OCR 与 Anki**<br>框选图片文字，识别后可翻译。配置 AnkiConnect 后可添加词条。<br><a href="docs/demos/ocr.gif"><img src="docs/demos/ocr.gif" width="400" alt="框选图片中的单词并识别翻译"></a> |

## 选择下载版本

| 版本 | 适合的场景 |
| --- | --- |
| 标准版（`VOFELO-win-x64.zip`） | 使用 Google 翻译，且网络可以访问该服务。 |
| ECDICT 版（`VOFELO-win-x64-ecdict.zip`） | 离线查英语单词的中文释义。随包提供的 Anki 插件仍需联网。 |

## 便携免安装

发布包自带 .NET 运行时。把 ZIP 解压到你有写入权限的文件夹，双击 `VOFELO.exe` 即可使用。程序会出现在 Windows 任务栏的通知区域，右键图标即可进入配置。

快捷键、应用设置和插件保存在运行目录。想换位置时，先从托盘退出 VOFELO，再移动整个文件夹。换电脑或 Windows 用户后，已保存的插件密钥、代理密码可能需要重新填写。

[从源码构建](docs/development.md) · [插件开发标准](docs/plugin-development.md) · [第三方许可](THIRD-PARTY-NOTICES.txt)
