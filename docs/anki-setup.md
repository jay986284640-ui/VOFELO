# VOFELO 的 Anki 配置指南

## 安装 AnkiConnect

1. 在同一台电脑上安装并打开 [Anki 桌面版](https://apps.ankiweb.net/)。
2. 在 Anki 中选择「工具 → 插件 → 获取插件」，输入 `2055492159` 安装 [AnkiConnect](https://ankiweb.net/shared/info/2055492159)，然后重启 Anki。
3. 保持 Anki 打开。可在浏览器访问 `http://127.0.0.1:8765`，确认 AnkiConnect 正在运行。如果修改过端口，把下面 VOFELO 中的端口改成相同值。
4. 在 Anki 中准备要写入的牌组。需要单独存放生词时，可先创建一个牌组，例如 `friends`。在 Anki 的「添加」窗口选择目标笔记类型，并通过「字段」查看实际字段名称。插件使用已有的牌组、笔记类型和字段。

## 在 VOFELO 中设置单词本

在 VOFELO 的「外接服务 → 单词本」启用「Anki · Google 翻译」，打开该插件行的设置。标准版和 ECDICT 版均随包提供此插件，首次使用时默认关闭。列表里找不到时，可以从 [Anki · Google 翻译的发布页](https://github.com/vofelo-plugin/pot-app-collection-plugin-anki-google/releases) 下载 `plugin.pot-anki-google.potext`，再通过「添加插件」导入。

| 配置项 | 填写方式 |
| --- | --- |
| Anki 牌组 | 填写已有牌组的完整名称，例如 `friends` 或 `英语::生词`。留空使用 `Default`。 |
| AnkiConnect 端口 | 默认 `8765`，与 AnkiConnect 中的设置一致。 |
| AnkiConnect API Key | AnkiConnect 配置了 `apiKey` 时填写相同的值，否则留空。 |
| 笔记类型 | 默认 `Basic`，按 Anki 中显示的实际名称填写。 |
| 正面、背面字段名 | 默认 `Front`、`Back`。如果 Anki 显示为「正面」「背面」或使用了自定义字段，按实际名称填写。 |
| 原文语言、译文语言 | 默认 `en` 和 `zh-CN`。需要自动检测原文时，原文语言可填 `auto`。 |
| 英文词典补齐例句 | 开启后，Google 缺少例句时，插件会尝试用在线英文词典补充。 |

插件连接本机 AnkiConnect，也会向 Google 请求译文，因此请保持「禁止此插件发起网络请求」未勾选。若启用了多个单词本插件，把该插件移动到第一个启用的位置，然后保存配置。

## 添加并确认首张卡片

1. 用 VOFELO 打开翻译窗口，输入一个词，例如 `apple`。也可以在原文中选中要收藏的词或短语。
2. 点击原文下方的「添加到单词本」。插件会重新查询 Google，把词条写入正面，并把释义以及查到的音标、例句写入背面。两个字段即可使用。
3. 等待窗口底部出现添加成功的提示，然后到 Anki 的「浏览」中打开目标牌组，确认卡片内容。

| 遇到的问题 | 检查方法 |
| --- | --- |
| 无法连接 AnkiConnect | 确认 Anki 正在运行，AnkiConnect 已启用，端口与 API Key 一致。VOFELO 访问本机 AnkiConnect 时绕过代理。 |
| 找不到牌组、笔记类型或字段 | 对照 Anki 界面检查填写的完整名称，子牌组名称包含 `::`。 |
| Google 翻译请求失败 | 检查 VOFELO 的网络代理和 Google 连通性。ECDICT 版的英汉查词可以离线运行，但随包提供的 Anki 插件仍需要访问 Google。 |
| 提示重复或提交结果未经确认 | 先在 Anki 的目标牌组中查找该词条，再决定是否重试。 |

