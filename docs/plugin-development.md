# VOFELO 插件开发指南

本文说明如何为 VOFELO 开发 Pot 格式插件，以及当前宿主实现支持的接口范围。插件使用 JavaScript，包格式为 `.potext`。插件源码建议放在独立仓库维护；VOFELO 仓库只维护宿主和兼容性说明。

## 1. 选择插件类型和模板

Pot 插件使用 `info.json` 声明类型。建议从对应官方模板创建仓库，再按本文列出的 VOFELO 支持范围调整实现：

| 功能 | `plugin_type` | 入口函数 | Pot 模板 |
| --- | --- | --- | --- |
| 文字识别 | `recognize` | `recognize(image, lang, options)` | [OCR 插件模板](https://github.com/pot-app/pot-app-recognize-plugin-template) |
| 翻译 | `translate` | `translate(text, from, to, options)` | [翻译插件模板](https://github.com/pot-app/pot-app-translate-plugin-template) |
| 语音合成 | `tts` | `tts(text, lang, options)` | [TTS 插件模板](https://github.com/pot-app/pot-app-tts-plugin-template) |
| 单词本 | `collection` | `collection(source, target, options)` | [单词本插件模板](https://github.com/pot-app/pot-app-collection-plugin-template) |

Pot 的模板文档会列出比 VOFELO 当前宿主更多的工具。开发前请先看本文的[宿主接口和兼容限制](#6-当前宿主接口和兼容限制)，不要假定 Pot 中可用的每个 Tauri API 在 VOFELO 中都存在。

## 2. 插件包结构

最小插件包至少包含根目录下的 `info.json` 和 `main.js`：

```text
my-plugin/
├── info.json
├── main.js
└── icon.svg          # 可选
```

`info.json` 示例：

```json
{
  "id": "plugin.example.simple-translate",
  "plugin_type": "translate",
  "display": "示例翻译",
  "homepage": "https://example.org/my-plugin",
  "icon": "icon.svg",
  "needs": [
    { "key": "apiKey", "display": "API 密钥", "type": "input" },
    {
      "key": "model",
      "display": "模型",
      "type": "select",
      "options": { "basic": "基础", "advanced": "高级" }
    }
  ],
  "language": {
    "auto": "auto",
    "zh_cn": "zh-CN",
    "en": "en"
  }
}
```

- `id` 必须以 `plugin.` 开头，只能包含字母、数字、点、下划线和连字符。
- `plugin_type` 必须为 `recognize`、`translate`、`tts` 或 `collection`。
- `display` 是服务列表中的默认名称；用户可以在设置里更改实例名称。
- `needs` 可以为空。`input` 和 `select` 是通用配置类型；`select.options` 是“内部值 → 显示名称”的对象。
- 配置值以字符串传入 `options.config`。需要数字或布尔值时，插件应自行转换并校验。
- `language` 把 VOFELO 的语言代码映射为服务接口所需的代码。未声明的代码会原样传入。
- `homepage`、`icon` 等额外元数据可放入清单，但当前 VOFELO 设置界面不保证展示它们。

## 3. 实现服务入口

入口函数应定义在 `main.js` 顶层，并返回宿主要求的值。以下示例只演示接口结构；将配置项和服务地址替换为你所使用服务的正式 API。

### 文字识别

```js
async function recognize(image, lang, options = {}) {
  const { config, utils } = options;
  const response = await utils.http.fetch("https://api.example.org/ocr", {
    method: "POST",
    headers: { Authorization: `Bearer ${config.apiKey}` },
    body: utils.http.Body.json({ image, language: lang })
  });

  if (!response.ok) throw new Error(`OCR 请求失败：HTTP ${response.status}`);
  if (typeof response.data?.text !== "string") throw new Error("OCR 响应中没有识别文本");
  return response.data.text;
}
```

`image` 是截图选区 PNG 图片的 Base64 字符串；`lang` 是经 `language` 映射后的语言代码。成功时返回识别文本字符串。当前 OCR 页面会把这个字符串显示为识别结果。

### 翻译

```js
async function translate(text, from, to, options = {}) {
  const { config, utils } = options;
  const response = await utils.http.fetch("https://api.example.org/translate", {
    method: "POST",
    headers: { Authorization: `Bearer ${config.apiKey}` },
    body: utils.http.Body.json({ text, source: from, target: to })
  });

  if (!response.ok) throw new Error(`翻译请求失败：HTTP ${response.status}`);
  if (typeof response.data?.translation !== "string") throw new Error("翻译响应中没有译文");
  return response.data.translation;
}
```

`text` 是待翻译文本，`from` 和 `to` 是映射后的语言代码。普通翻译请返回译文字符串。若插件返回词典对象，VOFELO 当前可识别 `explanations`、`pronunciations` 和 `sentence` 等 Pot 词典字段；不同入口是否保留结构取决于调用场景，建议单词本插件同时使用下文的 `options.entry`。

### 语音合成

```js
async function tts(text, lang, options = {}) {
  const { config, utils } = options;
  const response = await utils.http.fetch("https://api.example.org/tts", {
    method: "POST",
    headers: { Authorization: `Bearer ${config.apiKey}` },
    body: utils.http.Body.json({ text, language: lang }),
    responseType: utils.http.ResponseType.Binary
  });

  if (!response.ok) throw new Error(`语音请求失败：HTTP ${response.status}`);
  // Binary 数据在当前宿主中是 0–255 整数数组。
  if (!Array.isArray(response.data)) throw new Error("没有取得音频数据");
  return response.data;
}
```

`tts` 必须返回音频字节数组（每项为 `0` 至 `255`）。如果服务返回 JSON 包装的 Base64 音频，应先在插件代码中解码为字节数组。当前宿主把字节数组转换为 Base64 交给播放器。

### 单词本

在 `main.js` 中定义全局函数 `async function collection(source, target, options)`。用户点击「添加到单词本」时，宿主调用列表中第一个已启用的单词本插件一次。最小入口形状如下：

```js
async function collection(source, target, options = {}) {
  const { config, entry, utils } = options;
  // 使用 source / target 或 entry.word、entry.phonetic、entry.meaning、entry.example
  // 调用目标单词本服务，并检查它的响应确实表示写入成功。
  const response = await utils.http.fetch(`http://127.0.0.1:${config.port}`, {
    method: "POST",
    body: utils.http.Body.json({ word: entry?.word ?? source, meaning: entry?.meaning ?? target })
  });

  if (!response.ok || response.data?.error) throw new Error("单词本写入失败");
  return true;
}
```

| 参数 | 内容 |
| --- | --- |
| `source` | 选中的词条或整个原文。 |
| `target` | 普通译文为字符串。词典结果为 Pot 对象，可包含 `explanations[].trait`、`explanations[].explains`、`pronunciations[].symbol`、`sentence[].source`。 |
| `options.entry` | VOFELO 扩展，包含 `word`、`phonetic`、`meaning`、`example` 四个字符串，缺失值为空字符串。 |
| `options.config` | 插件实例的配置值，类型均为字符串。 |

清单中的 `needs` 可为空。普通输入用 `input`，固定列表用 `select`。单词本插件还可以声明 `dynamic-select`。用户展开列表时，宿主调用 `async function listOptions(field, options)`，传入配置项的 key，插件返回字符串数组。该调用只用于读取候选项。插件可根据 `options.config.model` 中尚未保存的选择查询字段，写入前应再次核对牌组、笔记类型和字段映射。

确认写入后返回布尔值 `true`。失败时抛出可读错误或返回 `false`。旧插件未返回值时，宿主提示写入未经确认。调用 AnkiConnect 时，应检查响应中的 `error` 和 `addNote` 返回的笔记 ID。遇到重复、超时或无法确认写入结果时，不应自动重发。

随应用发布的 Anki 插件在[发布清单](../scripts/plugin-release.json)的 `common` 数组中固定版本。构建时校验插件包和许可证的哈希，再将插件放入 `plugins/bundled/<id>`。首次发现时默认关闭。用户侧操作见 [Anki 配置指南](anki-setup.md)。

## 4. HTTP 请求、代理和本地服务

插件通过 `options.utils.http.fetch(url, init)` 发请求。支持的请求体构造器为 `Body.json(payload)`、`Body.text(payload)` 和 `Body.form(payload)`；响应对象形状为 `{ ok, status, data }`。`ResponseType` 当前提供 `JSON`、`Text`、`Binary`，分别为 `1`、`2`、`3`。未指定类型时，宿主尝试解析 JSON，无法解析时返回文本。

- 远程请求必须使用 HTTPS，并遵循 VOFELO 的网络代理设置。
- HTTP 仅允许访问本机回环地址（例如 AnkiConnect 的 `127.0.0.1`）。本机请求绕过代理。
- 用户启用“禁止此插件发起网络请求”后，HTTP 接口不可用。
- 每次插件调用最多运行 90 秒；JavaScript 执行限时约 85 秒。插件应设置合理错误信息，不要依赖无限等待。
- 建议检查 `response.ok`、响应字段和服务商返回的错误内容，并避免把 API 密钥写入日志或错误文本。

## 5. 打包、安装和调试

1. 把 `info.json`、`main.js` 和所需静态资源放在 ZIP 根目录。
2. 将 ZIP 扩展名改为 `.potext`，例如 `plugin.example.simple-translate.potext`。
3. 在 VOFELO 的「设置 → 外接服务」进入对应功能分类，选择「添加插件」并导入文件。
4. 启用插件，打开插件设置填写配置；在有多个服务时调整顺序，再从对应功能界面触发调用。
5. 根据界面错误检查清单字段、语言映射、配置值、网络代理和服务端响应。先用最小输入确认返回格式，再测试完整请求。

安装器要求 ZIP 根目录直接包含 `info.json` 和 `main.js`；压缩整个父目录会导致清单无法识别。安装同一 ID 的新包会替换程序文件并保留插件实例配置。VOFELO 不会自动安装 Node.js、Python 或插件依赖；需要额外文件时应随包提供，并确认运行时限制允许调用。

开发者可以用 Pot 本身验证原版兼容性，但在 Pot 可运行不代表 VOFELO 已实现了相同 API。提交发布前应在 VOFELO 中实际导入并调用；涉及服务密钥的测试请使用自己的测试凭据。

## 6. 当前宿主接口和兼容限制

当前 JavaScript 运行时以 Pot 插件入口和部分 HTTP 工具为兼容目标，不是完整 Tauri 或 Pot API 实现。通过 `options.utils` 提供的项目包括：

- `http.fetch`、`http.Body` 和 `http.ResponseType`；兼容别名 `tauriFetch`。
- `pluginDir`、临时 `cacheDir`、`osType`（当前固定为 `Windows_NT`）。
- `run(program, args)`，仅允许执行插件包目录内的 `.exe`，返回包含 `status`、`stdout`、`stderr` 的对象。
- `CryptoJS.enc.Base64.parse` 的有限实现。
- 全局 `URL` 类，以及 collection 插件所需的 `options.entry` 扩展。

VOFELO 为官方 ECDICT 插件提供 `Database` 兼容接口，只支持在插件自带的 `stardict.db` 中按单词做只读查询。通用 `Database`、`readTextFile`、`readBinaryFile` 和 `setResult` 尚未实现，`CryptoJS` 也仅实现了部分功能。调用非包内 `.exe`、脚本解释器或非 Windows 原生程序的插件可能失败。

如果插件必须使用这些缺失能力，请先确认 VOFELO 对应版本已补齐并验证接口，或调整插件实现避免依赖它们。不要在 `main.js` 中直接使用 Node.js、浏览器 DOM、`window.__TAURI__` 等全局对象；当前执行环境是受限的 Jint JavaScript 引擎。

## 7. 发布建议

- 在独立代码仓维护源码、许可证、配置说明和发行记录。
- 标明收费服务、所需账号、会发送给服务商的数据以及支持的语言。
- 不在插件包或仓库中提交真实密钥。使用插件配置界面接收用户凭据。
- 发布前在 VOFELO 中验证安装、配置、启用/禁用、代理、成功结果和错误结果。
- 如需随 VOFELO 发布，应提供固定版本 `.potext`、SHA-256 和许可文件，并按项目发布流程登记；不要把未经验证的上游最新版自动打进发行包。

## 参考资料

- [Pot 插件系统文档](https://pot-app.com/en/docs/plugin.html)
- [Pot 翻译插件模板](https://github.com/pot-app/pot-app-translate-plugin-template)
- [Pot OCR 插件模板](https://github.com/pot-app/pot-app-recognize-plugin-template)
- [Pot TTS 插件模板](https://github.com/pot-app/pot-app-tts-plugin-template)
- [Pot 单词本插件模板](https://github.com/pot-app/pot-app-collection-plugin-template)
