# VOFELO 单词本插件

插件在独立仓库维护，以 Pot 的 [collection 模板](https://github.com/pot-app/pot-app-collection-plugin-template) 为起点。把 `info.json`、`main.js` 和图标放在 ZIP 根目录，将扩展名改为 `.potext`。用户通过「外接服务 → 单词本 → 添加插件」安装。

## 插件清单

```json
{
  "id": "plugin.example.wordbook",
  "plugin_type": "collection",
  "display": "我的单词本",
  "homepage": "https://example.org/wordbook",
  "icon": "icon.svg",
  "needs": [
    { "key": "endpoint", "display": "连接地址", "type": "input" },
    { "key": "key", "display": "API 密钥", "type": "password" },
    { "key": "model", "display": "笔记类型", "type": "dynamic-select" }
  ]
}
```

`needs` 可为空。普通输入使用 `input`，固定列表用 `select` 并通过 `options` 提供「值 → 显示名称」的映射。VOFELO 扩展类型 `dynamic-select` 会在用户展开列表时调用 `async function listOptions(field, options)`，参数 `field` 是字段 key，返回字符串数组。此调用只读取候选项。插件可用 `options.config.model` 中尚未保存的选择查询对应字段；添加笔记前应再次核对牌组、类型和字段映射。

## 提交入口

在 `main.js` 中定义全局函数 `async function collection(source, target, options)`。用户点击添加按钮时，宿主直接调用列表中第一个已启用的单词本插件一次。

| 参数 | 内容 |
| --- | --- |
| `source` | 选中的词条或整个原文 |
| `target` | 普通译文为字符串。词典结果为 Pot 对象，可包含 `explanations[].trait`、`explanations[].explains`、`pronunciations[].symbol`、`sentence[].source`。 |
| `options.entry` | VOFELO 扩展，包含当前词条的 `word`、`phonetic`、`meaning`、`example` 四个字符串。Anki 插件建议用它们映射笔记字段，缺失值为空字符串。 |
| `options.config` | 该插件实例的配置，值为字符串 |
| `options.utils.http` | 提供 `fetch` 和 `Body.json` 等现有 Pot HTTP 接口；本机 AnkiConnect 可使用回环 HTTP，外部服务使用 HTTPS。勾选「禁止此插件发起网络请求」会禁用此接口。 |

插件必须自行检查目标服务的响应。确认已写入后返回布尔值 `true`；失败时抛出可读错误或返回 `false`。旧插件未返回值时，宿主提示写入未经确认。对 AnkiConnect，HTTP 成功不等于写入成功，应检查响应中的 `error` 和 `addNote` 返回的笔记 ID。重复、超时和结果不明时不要自动重发。

## 随应用发布

Anki 插件的外部仓库发布固定版本的 `.potext` 后，将制品添加到 [发布清单](../scripts/plugin-release.json) 的 `common` 数组。每项包含 `id`、`kind`（`collection`）、`version`、`file`、固定版本的下载 `url`、`sha256` 及许可文件列表 `licenses`，格式参照同一清单的 Paddle 条目。制品和许可证分别校验哈希。这样 x64、x86 发布都会将它放入 `plugins/bundled/<id>`，应用首次发现时自动启用。仅配置完成并验证的外部版本进入清单。
