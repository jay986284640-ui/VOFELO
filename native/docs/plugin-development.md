# VOFELO 插件开发指南

关联 [软件架构文档](architecture.md) 和 [功能需求文档](requirements.md)。本文记录原生预览版 v1 接口和后续计划。原版无法加载新格式。旧版 [Pot 开发指南](../../docs/plugin-development.md) 仅作功能对照。新格式不承诺执行 `.potext`。

## 先选择插件类型和技术栈

VOFELO 不提供官方插件脚手架。你可以从空目录开始，用文本编辑器编写 HTTP 或 JavaScript 插件，用普通 ZIP 工具打包后将扩展名改为 `.vofplugin`。通过宿主校验、完成授权和配置后即可启用。参考 [标准版插件仓库与版本](../packaging/plugins.json) 和 [宿主契约测试](../tests/extensions/contract.cpp)。

第一次开发翻译接口，可以直接跳到[用两个文件开发 HTTP 翻译插件](#用两个文件开发-http-翻译插件)。本指南的离线检查和打包步骤可以在 Windows PowerShell 中执行。导入与授权可在原生预览版的外接服务页进行。

每个插件用 `kind` 声明一个业务能力，用 `runtime` 选择一种执行方式。翻译、文字识别、语音合成、单词本分别对应 `translate`、`recognize`、`tts`、`collection`。输入输出见[请求与结果](#请求与结果)。

| runtime | 开发技术栈 | 主程序提供 | 作者交付 | 适用场景 |
| --- | --- | --- | --- | --- |
| `http` | UTF-8 JSON，文本编辑器即可 | 模板解析、HTTP 请求、响应提取，无需脚本引擎 | `plugin.json` 和 `request.json` | 单次请求即可得到 JSON 结果，例如翻译 |
| `js` | JavaScript ES 模块，或将 TypeScript 编译打包为 JS | QuickJS 工作进程、受限宿主 API、取消和超时 | `plugin.json` 和单个 `main.js` | 多次请求、字段转换、条件逻辑、Anki |
| `native` | Rust、C++、Go 等能交付 Windows x64 可执行程序的语言 | 启动和回收进程、管道通信、资源传递 | `plugin.json`、`bin/win-x64/worker.exe` 和私有依赖 | 本地 OCR、模型推理、第三方原生 SDK |

首版 HTTP 模板只处理 JSON 请求和响应。需要二进制图片、音频或复杂签名时，先确认脚本 API 是否支持，否则选原生进程。运行时不提供 Node.js、浏览器 DOM、TypeScript 编译器、Python、JVM 或 .NET。使用这些技术时须在开发端完成转换，或通过原生入口自行交付运行所需的环境。安装插件不应要求用户安装编译器。

## 当前可用范围

- HTTP 模板只支持 POST，JSON 对象作为请求和响应。JS 的 ctx.http.json 支持 POST 和无正文 GET。GET 的数组响应封装成 `{data: 数组}`。每次 JS 调用最多 16 次宿主请求。远端来源必须为 HTTPS，回环 HTTP 仅允许 localhost 和 127.0.0.1。自动重定向关闭。本机请求直连，其他请求支持系统代理、直连和手动 HTTP 代理。
- 文本、语音和收藏均可使用脚本。识别要求 native。主程序不提供 JS 读取图片或通用原生密钥解密接口。每个 JS 任务独立启动，堆限制 64 MiB，运行上限 30 秒。异步取消通过结束工作进程实现。工作进程等待网络期间还受网络读写超时影响。
- 包体至多 256 MiB，最多 2048 个 ZIP 项，单文件至多 256 MiB，展开总量至多 512 MiB。使用可打印 ASCII 路径且长度不超过 220，避免保留名和反斜杠。版本使用三段纯数字。清单、脚本、HTTP 模板和单条控制消息各有 1 MiB 上限。最多保存 256 个服务实例。仅原生插件可声明非空的 `dependencies.shared`。当前预览包未分发可选公共组件，缺少匹配版本时导入会中止。私有文件必须存在。
- 新导入的版本默认禁用，需要先设置并手动启用。旧版本单独保留，不向未签名的新包转交凭据。选中当前启用的实例，点击“切换版本”即可选择已配置的其他版本。同一操作可以回退。删除最后一个本地实例时会检查在途请求，再清理对应版本的包文件，随包文件保持不动。符合条件的本地包可保留配置，详见[版本切换和卸载](#版本切换和卸载)。旧版 `.potext` 需改写为上述三种入口之一，标准版可另行导入旧服务顺序与开关。
- 受保护的凭据用当前 Windows 用户的 DPAPI 加密。代理账号仅用于代理，插件 secret 仅经请求头引用传递。不要向不可信来源授权。当前错误提示按服务显示，离线共享组件、版本切换和待办计划见文末。

## 插件包格式

`.vofplugin` 是扩展名改为 `.vofplugin` 的 ZIP 文件。一个包对应一个插件和一个版本。根目录直接放 `plugin.json`，不要再套一层同名目录。所有 JSON 和 JS 使用 UTF-8。路径从包根目录算起，统一用 `/`，大小写与实际文件一致。入口只选一种。

```text
org.example.translate-1.0.0.vofplugin
├── plugin.json                  必需
├── request.json                 HTTP 入口，三选一
├── main.js                      JS 入口，三选一
├── bin/
│   └── win-x64/
│       ├── worker.exe           原生入口，三选一
│       └── engine.dll           可选的私有依赖示例
├── models/
│   └── model.onnx               可选的私有模型示例
└── licenses/
    └── engine.txt               随分发依赖提供的许可示例
```

| 文件 | 读取方 | 内容与约束 |
| --- | --- | --- |
| `plugin.json` | 插件管理器 | 标识、版本、业务类型、运行方式、入口、表单、授权来源及依赖。导入时先校验它 |
| `request.json` | HTTP 模板执行器 | 请求方法、固定 URL、请求头、JSON 正文和结果映射。禁止嵌入可执行代码 |
| `main.js` | QuickJS | 导出与 `kind` 同名的异步函数。构建时合并依赖，不能引用开发机路径 |
| `bin/win-x64/worker.exe` | 进程管理器 | 接收握手及业务请求，按 JSON-RPC 返回结果。stdout 专用于协议 |
| `bin/win-x64/engine.dll` | worker.exe | 仅该插件使用的动态库。实际文件名由插件决定，使用确定的私有加载路径 |
| `models/model.onnx` | 插件自带的推理代码 | 示例模型，格式由插件决定。带模型文件不会自动获得 ONNX Runtime |
| `licenses/*.txt` | 用户和维护者 | 按依赖许可附带授权文本及归属说明 |

上图展示各类文件的位置。最小 HTTP 包只有两个文件。不要打入真实账号、密钥、用户配置、测试数据、缓存、`node_modules` 或已声明由宿主管理的公共组件。

### 清单字段

| 字段 | 必填 | 约定 |
| --- | --- | --- |
| `schemaVersion`、`apiVersion` | 是 | 整数。分别表示清单格式和调用协议，本文均为 1 |
| `id` | 是 | 稳定的小写反向域名，如 `org.example.translate`。每段只用小写字母、数字和连字符。升级保留原 ID |
| `version`、`name` | 是 | 语义版本字符串和用户可见名称 |
| `kind`、`runtime` | 是 | 取值见上表。一个包只注册一种能力 |
| `entry` | 是 | 包内入口文件的相对路径，必须存在并匹配执行方式 |
| `settings` | 否 | 表单字段数组，默认空。每项含唯一 `key`、`label`、`type` 和 `required`。类型可用 `text`、`secret`、`boolean`、`number`、`enum`，枚举另附 `options` 标签和值 |
| `permissions.origins` | 否 | 允许的网络来源数组，含协议、主机和非默认端口，不含路径。默认空，HTTP 和 JS 默认无网络授权 |
| `dependencies.shared` | 否 | 默认空对象。公共组件 ID 到兼容版本范围的映射 |
| `dependencies.private` | 否 | 默认空数组。列出随包私有文件相对路径，例如 `["bin/win-x64/engine.dll","models/model.onnx"]` |

同一插件可创建多个实例，名称、顺序、开关、语言、模型和凭据分别保存。服务设置由宿主生成，用户填写 `secret` 后界面只显示是否已配置。

主程序按 `settings` 的声明顺序同页展示各字段。用简短的 `label` 描述用途，较长的内容自动换行并可滚动。枚举的 `options` 是由 `label` 和 `value` 字符串组成的对象数组，界面显示前者，配置保存后者。`boolean` 和 `number` 保存为 JSON 布尔值和数字。未选择的可选项可能不存在，插件应处理缺省情况。

保存时会检查必填项和数值格式，出错后保留输入并定位到对应字段。已有密钥的输入框始终以空白打开，留空保存会保留原值。取消会放弃本次所有更改。

## 用两个文件开发 HTTP 翻译插件

### 1. 确认接口并建立目录

假设接口接受 `POST https://api.example.org/translate`，使用 Bearer 令牌。输入 `hello`，目标语言 `zh-CN`，服务返回 `{"translation":"你好"}`。宿主需要 `{"text":"你好"}`。示例域名只用于说明协议，不提供真实翻译。下面的测试不联网。

在空工作目录中执行以下命令，后续命令都在同一个 PowerShell 会话和工作目录中运行。

```powershell
New-Item -ItemType Directory -Path .\example
```

### 2. 创建 example/plugin.json

将下列内容保存到清单。`apiKey` 声明一个密码输入框，插件包中没有密钥值。

```json
{
  "schemaVersion": 1,
  "apiVersion": 1,
  "id": "org.example.translate",
  "version": "1.0.0",
  "name": "示例翻译",
  "kind": "translate",
  "runtime": "http",
  "entry": "request.json",
  "settings": [
    { "key": "apiKey", "type": "secret", "label": "API Key", "required": true }
  ],
  "permissions": { "origins": ["https://api.example.org"] },
  "dependencies": { "shared": {}, "private": [] }
}
```

### 3. 创建 example/request.json

```json
{
  "method": "POST",
  "url": "https://api.example.org/translate",
  "headers": {
    "Content-Type": "application/json",
    "Authorization": "Bearer {{secret.apiKey}}"
  },
  "json": { "text": "{{input.text}}", "target": "{{input.to}}" },
  "result": { "text": "$.translation" }
}
```

宿主接收 `{"text":"hello","from":"auto","to":"zh-CN"}` 后依次执行以下操作。

1. 校验配置及目标来源，将 `secret.apiKey` 填入已授权请求头。缺少必填值时提示配置，禁止发送。密钥引用不能出现在 URL、正文或日志中。
2. 将 `input.text` 和 `input.to` 写入对象，再序列化为 `{"text":"hello","target":"zh-CN"}`。本例服务自动检测源语言，因此省略 `input.from`。先替换字段再序列化，保留引号、换行和 Unicode。
3. 成功响应按 `result` 提取。`$` 表示响应根对象，`.translation` 读取属性，数组可用 `$.data[0].text`。不执行表达式。响应缺字段或类型不符时报 `invalid_result`，非成功 HTTP 状态按 `service_error` 处理。

### 4. 离线核对映射

下面的脚本只检查示例约定和模拟响应，不需要安装 SDK。它不执行实际的 HTTP 请求，也不能替代宿主的权限或协议测试。

```powershell
$manifest = Get-Content .\example\plugin.json -Raw -Encoding UTF8 | ConvertFrom-Json
$request = Get-Content .\example\request.json -Raw -Encoding UTF8 | ConvertFrom-Json
if ($manifest.runtime -ne 'http' -or $manifest.entry -ne 'request.json') { throw '入口不匹配' }
$origin = ([uri]$request.url).GetLeftPart([System.UriPartial]::Authority)
if ($origin -notin $manifest.permissions.origins) { throw '来源未声明' }
if ($request.headers.Authorization -ne 'Bearer {{secret.apiKey}}' -or
    'apiKey' -notin $manifest.settings.key) { throw '密钥引用错误' }
$sample = @{ text = 'hello'; from = 'auto'; to = 'zh-CN' }
$body = @{}
foreach ($field in $request.json.PSObject.Properties) {
    if ($field.Value -notmatch '^\{\{input\.(\w+)\}\}$') { throw '无法识别的输入' }
    $body[$field.Name] = $sample[$Matches[1]]
}
if ($body.text -ne 'hello' -or $body.target -ne 'zh-CN') { throw '请求映射错误' }
$reply = '{"translation":"你好"}' | ConvertFrom-Json
if ($request.result.text -notmatch '^\$\.(\w+)$') { throw '本例只检查一层属性' }
$value = $reply.PSObject.Properties[$Matches[1]].Value
if ($value -ne '你好') { throw '响应映射错误' }
@{ text = $value } | ConvertTo-Json -Compress
```

预期输出为 `{"text":"你好"}`。修改 `result.text` 为 `$.missing` 后应报错，恢复后再打包。

### 5. 打包并检查根目录

```powershell
$base = "$($manifest.id)-$($manifest.version)"
Compress-Archive -LiteralPath .\example\plugin.json, .\example\request.json -DestinationPath "$base.zip"
Rename-Item -LiteralPath "$base.zip" -NewName "$base.vofplugin"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$package = [IO.Compression.ZipFile]::OpenRead((Resolve-Path "$base.vofplugin").Path)
try { $package.Entries.FullName } finally { $package.Dispose() }
```

产物为 `org.example.translate-1.0.0.vofplugin`。列表应只有 `plugin.json` 和 `request.json`。如果显示 `example/plugin.json`，请改为压缩目录内的文件。重新打包同一版本时先将已有产物另存。

### 6. 接入实际服务并验收

接入前为自己的插件分配 ID，按真实接口同时更新授权来源、URL、认证方式、语言代码和结果路径，重新核对并打包。在新版宿主中打开「外接服务 → 添加插件」，检查权限、导入、填写测试密钥、启用后发起一次翻译。验证禁用后不再调用，错误密钥或限流时给出服务错误，撤销网络权限后不再发送。升级时保持 ID，递增版本号，确认已保存设置仍在。

## 扩展为 JavaScript 或 TypeScript 插件

如果需要根据返回值分支处理，将清单的 `runtime` 改为 `js`，`entry` 改为 `main.js`。用以下入口替换 `request.json`，打包时只选择 `plugin.json` 和 `main.js`。若两种实现要同时安装，使用不同 ID。

```js
export async function translate(ctx, input) {
  const result = await ctx.http.json({
    method: "POST",
    url: "https://api.example.org/translate",
    secretHeader: { name: "Authorization", prefix: "Bearer ", key: "apiKey" },
    json: { text: input.text, target: input.to }
  })
  return { text: result.translation }
}
```

| 接口 | 可以做什么 | 限制 |
| --- | --- | --- |
| `ctx.http.json` | 经宿主代理请求 JSON，使用密钥引用 | 受授权来源、超时和取消约束。不保证提供全局 fetch |
| `ctx.config` | 读取当前实例的非敏感配置 | 不读取密钥明文、其他实例设置或主程序配置文件 |
| `ctx.storage` | 当前调用的临时 Map | 返回后丢弃，无持久化、文件访问或跨实例通信 |
| `ctx.log`、`ctx.signal` | 预留接口 | 当前 log 不输出内容，signal.aborted 不会动态更新。取消由宿主负责 |

TypeScript 仅作为开发语言。把 `main.ts` 及兼容依赖编译成单个 ES 模块，保留命名导出。检查产物中没有 `require`、`process`、`node:fs`、`window` 或未解析的外部导入。只需一个纯 JS 文件时可直接编写。尚未定义的 SDK 方法和签名算法不能假定存在。

## 开发边界与限制

| 场景 | 宿主承担 | 作者承担或需要改用的方式 |
| --- | --- | --- |
| 界面和交互 | 展示表单、结果卡、错误和授权提示 | 返回结构化数据。v1 没有向主窗口注入控件、添加全局快捷键或替换截图流程的扩展点 |
| HTTP 和 JS 联网 | 按来源授权、代理和重定向检查。每次发送远程 OCR 图片前征得同意 | 仅请求已声明来源，不能拼接任意目标地址。动态签名缺少对应宿主能力时不要导出用户密钥绕过限制 |
| 文件和进程 | HTTP 模板没有文件或进程接口。JS 只开放受限 API | JS 不得调用 shell、读写任意路径、加载 DLL、直接创建套接字或启动外部 EXE。需要这些能力时评估可信原生插件 |
| 原生程序 | 管理启动、通信、取消和回收。宿主接口的权限检查仅覆盖经过该接口的操作 | 自行负责原生联网、文件读写和依赖。清单不构成 OS 沙箱。不能仅凭空来源列表宣称强制离线 |
| 用户数据 | 分开存放配置与凭据，分配请求资源，关闭后收回 | 只处理本次授权的内容。不得在插件包保存账号或私自留存截图、原文和音频。临时资源不得跨请求使用 |
| 运行库和模型 | 只解析官方共享目录内已提供的组件，不保证存在特定组件 | 检查目标机器架构、私有库和许可。私有依赖由插件自行更新，不替换其他插件的 DLL 或修改系统环境 |
| 兼容与失败 | 拒绝不支持的协议、缺入口、架构错误或超时的任务 | 不把原版 Pot、Tauri、浏览器或 Node.js API 当作宿主能力。验收时覆盖离线、取消、异常响应和升级失败 |

### 原生入口的额外要求

将 `runtime` 设为 `native`，`entry` 指向 `bin/win-x64/worker.exe`。主程序不直接加载插件 DLL。使用绝对的包内路径定位依赖，不能假设工作目录正好是插件目录。私有库若与官方共享组件冲突，保持在本工作进程内。用户拒绝运行或依赖未满足时，不能自动改走远程服务。首版不提供通用安装脚本入口。

## 请求与结果

| kind / 方法 | 输入 | 成功结果 |
| --- | --- | --- |
| `translate` | text、from、to | text，可附读音和结构化释义 |
| `recognize` | image、language、model | text，可附文字框及置信度 |
| `tts` | text、language，音色由实例配置提供 | audio 为 Base64 编码的 WAV 或 MP3，解码限 60 秒 |
| `collection` | source、target、from、to | 必填布尔值 saved，可附布尔值 duplicate |

单词本插件在成功新增词条时返回 `{"saved":true}`。如果服务明确确认词条已经存在且未新增，返回 `{"saved":false,"duplicate":true}`。只有一个字段可以为真。HTTP 模板需要为每个已声明的结果字段提供有效路径。如果服务始终返回两个布尔字段，可使用 `"result":{"saved":"$.saved","duplicate":"$.duplicate"}`。

只有 `{"saved":false}`、两个标记都为假、两个都为真、字段类型错误、缺失 saved、超时或进程异常时，主程序均按未确认处理。请勿把超时和未知错误映射为重复。主程序提示核对后手动重试。原有只返回 saved 的插件可继续使用，随包 Anki 适配器仅在 result 为 null 且 error 与 [AnkiConnect 的重复提示](https://github.com/FooSoft/anki-connect/blob/master/plugin/__init__.py)完全一致时报告重复。新增成功要求 error 为 null 并返回正整数笔记 ID。OCR 直接收藏时 source 为识别文本，target 为空字符串。

源语言允许 `auto`。语言标识经适配层映射，缺能力时明确告知。图片映射仅在当前请求有效。语音数据计入消息体积上限。原生进程使用只读映射传图，指定宽高、步幅和像素格式，校验范围后访问。完成、取消或崩溃后回收句柄。避免将截图编码进控制消息和日志。

原生协议用父进程创建的专属管道，标准输入输出每行一条 UTF-8 JSON-RPC 2.0 消息。日志仅进标准错误。首条 `initialize` 交换 API 版本、插件 ID、架构和能力，校验后发送业务调用。请求 ID 在进程生命周期内唯一。

```json
{"jsonrpc":"2.0","id":13,"method":"translate","params":{"text":"hello","from":"en","to":"zh-CN"}}
```

```json
{"jsonrpc":"2.0","id":13,"result":{"text":"你好"}}
```

初始化和图片参数示例如下。实际业务请求的 params 还包含 config 非敏感配置。handle 是目标进程中只读映射的十进制句柄字符串。每行像素从左到右，首行位于顶部。宽高以像素为单位，stride 以字节为单位，图像上限为 32,000,000 像素。

```json
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"apiVersion":1,"id":"org.example.ocr","arch":"win-x64"}}
{"jsonrpc":"2.0","id":1,"result":{"apiVersion":1,"id":"org.example.ocr","arch":"win-x64","capabilities":["recognize"]}}
{"jsonrpc":"2.0","id":2,"method":"recognize","params":{"config":{},"language":"en","model":"","image":{"handle":"84","width":640,"height":130,"stride":2560,"format":"BGRA8"}}}
```

当前每次调用仅发送初始化和一次业务请求。初始化限 5 秒，业务调用限 30 秒。取消直接回收进程树。参考 Paddle 插件仓的 `native/worker.cpp`，其专用引擎接收内存中生成的 BMP，使用 [PaddleOCR-json 标准输入接口](https://github.com/hiroi-sora/PaddleOCR-json/blob/main/docs/详细使用指南.md)。插件接受 auto、zh-CN、zh-TW、en、ja、ko、fr、de、ru。auto 使用中文模型，可在模型框中输入语言代码覆盖。

### 后续协议计划

以下行为尚未提供，不要作为当前插件的运行前提。

- 初始限制建议为握手 5 秒、普通请求 30 秒、单条控制消息 1 MiB。模型冷启动另设有上限的预算。任务终态只有一次，超时先取消，宽限期后终止无响应进程。迟到和未知 ID 不得更新界面。
- 原生错误使用 JSON-RPC 整数错误码和 `error.data.kind`。统一分类为 `invalid_input`、`permission_denied`、`dependency_missing`、`timeout`、`cancelled`、`invalid_result`、`worker_failed`、`service_error`。返回可本地化提示，隐藏密钥和请求正文。收藏、计费请求和其他有副作用的操作不自动重试。
- JS 宿主按插件和实例隔离，复用已初始化工作进程，限制执行时间和内存。模型进程空闲后按策略退出。共享安装文件不代表共享账号、脚本状态或模型会话。故障只影响相应实例，连续失败暂停自动启动并允许手动恢复。

## 共享组件与私有依赖

| 资源 | 负责方 | 安装与生命周期 |
| --- | --- | --- |
| HTTP 模板、配置表单、网络代理、QuickJS | 主程序 | 随核心发布，所有插件使用相同 API。按需启动脚本进程 |
| 多插件通用组件 | 主程序的共享目录 | 仅管理官方目录中已有的组件 ID、版本和架构。使用时明确告知大小与来源。首期目录可为空 |
| 专用引擎、特定版本 DLL、私有模型 | 插件作者及其安装逻辑 | 自带或在用户同意后由插件获取。版本选择、完整性验证、更新、清理由插件负责。宿主只约束目录、权限和配额 |
| 服务设置、凭据、用户生成的数据 | 用户，通过宿主管理 | 按服务实例隔离，升级保留。卸载单独询问是否清除，不写进插件包 |

共享的前提是多个独立插件实际复用、接口稳定、许可允许分发、节省体积可测，且有明确维护者。仅当满足条件再引入 ONNX Runtime、Python 等。WASM 暂缓。不要把每个插件声明的库都变成主程序的维护责任。

例如，两个 OCR 插件都兼容同一个公共推理接口时可共用引擎，各自维护模型和前后处理。某插件依赖指定版本的 Paddle Inference 和 OpenCV 时，用自己的工作进程和私有目录。宿主不扫描 DLL 猜测依赖，不覆盖私有版本，不修改系统 PATH，不把插件目录加入主进程 DLL 搜索路径。

### 离线共享组件契约

只有宿主发行方能提供组件目录。原生插件可在清单中声明需要的版本，例如以下片段。

```json
{
  "dependencies": {
    "shared": { "org.example.engine": "^1.2.0" },
    "private": ["models/local.bin"]
  }
}
```

`org.example.engine` 仅用于说明格式。当前 Lite 和标准版都未提供它，标准版 Paddle 仍独立携带专用引擎。共享依赖最多 32 项，组件 ID 与插件 ID 使用同一套命名规则。仅接受三段数字的精确版本和 `^` 范围，每段最多九位且不允许多余的前导零。`^1.2.0` 匹配从 1.2.0 到 2.0.0 之前的版本，`^0.2.1` 上限为 0.3.0，`^0.0.3` 只匹配 0.0.3。首次安装优先复用已装的最高兼容版本，否则选目录中的最高兼容版本。

发行方可将 `runtime-catalog.json` 放在 VOFELO.exe 旁。缺省视为空目录。下例来自合成测试，示例文件内容为 ASCII 字符串 `abc`，没有换行。

```json
{
  "schemaVersion": 1,
  "components": [{
    "id": "org.test.engine",
    "version": "1.2.0",
    "arch": "win-x64",
    "files": {
      "asset.dat": "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    }
  }]
}
```

- 离线源目录为 `runtime-packages/<id>/<version>/win-x64/`，与目录清单同级。首版只支持平铺的普通文件。每个文件都必须在清单中列出小写十六进制 SHA-256。宿主拒绝额外文件、目录链接和散列不符的内容。插件包不能自行指定共享组件来源，宿主不会下载缺少的组件。
- 用户确认安装后，宿主暂存、复核并发布到用户目录下的 `runtimes/<id>/<version>/win-x64/`。安装确认列出各组件版本和需要新增的字节数。在 `services.json` 的实例中锁定精确版本、架构和文件散列。再次加载时若目录不再提供锁定版本，受影响实例将标为不可用。
- 调用前复核共享文件。原生工作进程从 `initialize.params.shared` 读取以组件 ID 为键的对象，每项含 `version` 和绝对目录 `path`。没有共享依赖时不发送该字段。插件应在握手后按绝对路径加载可选库。启动进程前就必须存在的 DLL 仍由插件解决。
- 目录本身随宿主交付，当前没有独立签名校验。请只使用可信的宿主发行包。散列用于核对文件内容，无法证明发行者身份。

## 随包实现与独立安装

五个插件分别维护在 [vofelo-plugin](https://github.com/vofelo-plugin) 组织下。检出对应仓库的 `refactor/vofelo-native` 分支，在 `native/` 下查看实现、清单和打包脚本。Google、DeepSeek 和 Anki 仓保留原有 Pot 入口。火山语音和 PaddleOCR 使用独立新仓，原 Pot 项目见各仓说明。复现标准版时以[锁定清单](../packaging/plugins.json)记录的提交和 SHA-256 为准。

1. 在对应仓库的 `native/` 下执行 `.\package.ps1`。Paddle 支持 `-Offline -Cache <资源目录>`，资源由该仓的 `paddle.json` 锁定，依赖由插件自行管理。输出在该仓的 `native/out/`。
2. Lite 可以直接导入所需的 `.vofplugin`，核对权限、配置并手动启用。标准版已有相应服务时无需重复安装。
3. 制作标准版时，将五个审核过的包放入应用的 `native/out/plugins/`，在应用的 `native/` 下执行 `.\scripts\package.ps1 -Offline`。也可通过 `-PluginDirectory` 指向其他制品目录。包与锁定清单不一致时打包失败。更新时需复核源码提交和新包摘要。主程序不复制或编译仓库源码。
4. 上述脚本只用于各仓发布。开发第三方插件时仍可按前面的示例手工打包。

| 入口 | 行为及边界 |
| --- | --- |
| Google（[pot-google_translate](https://github.com/vofelo-plugin/pot-google_translate/tree/refactor/vofelo-native/native)） | 对原文和语言参数编码，按顺序拼接片段。片段类型错误或结果全空时整次失败。长文本按编码长度分段，优先在空白或标点处切开。超过 16 段时发送前拒绝 |
| DeepSeek（[pot-app-translate-plugin-deepseek](https://github.com/vofelo-plugin/pot-app-translate-plugin-deepseek/tree/refactor/vofelo-native/native)） | 宿主填入授权头，允许指定模型，留空使用 [deepseek-flash](https://api-docs.deepseek.com/zh-cn/news/news260910/)。自动检测时不指定源语言。支持结构化文本片段，拒绝截断或空白结果 |
| AnkiConnect（[pot-app-collection-plugin-anki-google](https://github.com/vofelo-plugin/pot-app-collection-plugin-anki-google/tree/refactor/vofelo-native/native)） | 只向本机添加一条笔记。默认 Default、Basic、Front、Back。正反面字段须不同，保留换行并转义 HTML。不会再次请求翻译 |
| 火山语音（[pot-app-tts-plugin-volcengine](https://github.com/vofelo-plugin/pot-app-tts-plugin-volcengine/tree/refactor/vofelo-native/native)） | 支持自定义音色。auto 根据假名、韩文、阿拉伯文、西里尔文、汉字选择语种，其余按英语，混合文本可手动指定 |
| PaddleOCR（[pot-app-recognize-plugin-paddle](https://github.com/vofelo-plugin/pot-app-recognize-plugin-paddle/tree/refactor/vofelo-native/native)） | 本地原生进程核对握手、BGRA8 尺寸和行距。分块把 BMP 编码写入专用引擎，最大 3200 万像素。模型和 DLL 由插件自带 |

独立安装测试通过真实的本地导入与启用流程加载这五个包。四个 JS 插件在 QuickJS 中运行，HTTP 层使用模拟响应。Paddle 使用本地引擎识别合成图。该检查不要求账号，不写入个人单词本。

## 版本切换和卸载

新导入的本地包在服务记录中保存 `plugin.json` 的 SHA-256。直接修改已安装的清单，包括修改网络来源，会让该服务在下次加载时不可用。开发时请递增版本号并重新打包导入。旧记录没有摘要时沿用原来的校验逻辑。此检查只覆盖清单，不能替代完整插件包的签名验证。

1. 导入同一 ID 的其他版本，检查该版本的权限并单独填写配置，保持其禁用。选中已启用的同类服务，使用“切换版本”。只有一个候选时直接确认，多个候选时先选择目标。
2. 宿主检查必填设置，重新检查清单和共享文件。HTTP 检查模板结构，JS 在独立进程检查导出函数，原生插件执行初始化握手。检查期间宿主不传递业务输入和凭据，也不代理 HTTP 请求。原生进程仍有当前用户的系统权限。通过后一次保存实例顺序和启停状态，原版本保留为禁用实例。检查或保存失败时继续使用原版本。切换后遇到接口错误时，可按同样操作手动切回，不自动重发请求。
3. 删除最后一个可用的本地实例时，若安装时已记录原始 ZIP 摘要，可选择是否保留设置和凭据。默认取消。其他实例仍在使用同一份包、随包实例、缺少包摘要或包已损坏时只提供删除该实例及配置的确认。在途请求结束前不能删除最后一个本地实例。
4. 保留后可在列表中看到“已卸载，配置已保留”。此时不能编辑、启用或复制，也不占用共享组件。可以再次删除来清除配置。重新导入原始 `.vofplugin` 并确认安装后，恢复原有名称、配置和顺序，仍需手动启用。即使清单完全相同，压缩包任意字节变化都会生成空配置的新实例。
5. 禁用实例和保留的回退版本均占用组件引用。使用“清理未使用的共享组件”检查可回收空间并确认。宿主重新核对引用，仅清理目录中已知且文件校验通过的无引用组件。有损坏实例时暂缓清理。

## 后续安装和更新计划

以下目标包括尚未交付的签名校验、联网分发及插件私有下载的清理选项。当前可用的离线流程见上文。

以新版用户目录为根。`plugins/<id>/<version>/` 保存安装内容，`data/<id>/<instance>/` 保存私有可写数据，`runtimes/<component>/<version>/<arch>/` 只由主程序写入。包文件与可写资源分开，私有下载使用插件自己的数据子目录。

1. 在暂存区校验清单、文件数、解压后总量、路径和来源。拒绝绝对路径、越界、链接、同名大小写冲突和异常压缩包。官方组件比对受信清单、签名与散列。未验证本地包明确标注来源风险。
2. `dependencies.shared` 由组件 ID 映射到兼容范围，例如 `^1.2.0` 允许 1.2.0 至低于 2.0.0 的稳定版本。优先沿用兼容锁定版本，其次选已安装的最高兼容版本。缺失时展示新增体积，允许取消或离线导入。网络失败不改变原安装。不同主版本允许并存，禁止静默切换 ABI。
3. `dependencies.private` 仅列出包内私有资源路径，供展示和边界验证。插件自管的后续下载由插件检查。宿主不为它解析第三方版本。私有依赖加载失败只标记该插件，给出插件自己的修复入口。
4. 锁定插件 ID 和组件版本后暂存新版本。保存精确版本、架构和散列，完成受限自检后原子切换激活记录。新增权限需重新同意。运行中请求使用原快照，失败恢复先前快照。未授权前不执行安装脚本。
5. 卸载先停用和排空请求，再移除该插件包及随包资源。单独处理其用户数据和私有下载，保留或删除由用户选择。共享库按已安装插件、回退版本和活跃进程重新计算引用。零引用后展示可回收空间，用户确认后清理。

## 权限与信任

HTTP 和 JS 的网络请求统一经过代理，校验协议、来源和每次重定向，跨来源不携带授权头。回环 AnkiConnect 单独声明并直连。远程 OCR 发送图片前逐次确认。日志默认不含选区、原文、代理密码和服务密钥。

原生 EXE 具有本机代码能力。**进程隔离只能限制故障传播，清单本身不能阻止原生进程联网或读文件。** 默认拒绝未经信任的原生插件自动执行。首期仅对明确授权的可信原生包提供执行入口，说明其实际系统访问能力。对要求强制离线或禁止文件访问的场景，需先验证系统沙箱策略，否则拒绝运行并提示原因。独立测试绕过宿主发起网络请求是否被系统阻止。
