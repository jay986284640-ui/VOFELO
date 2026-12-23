# VOFELO 插件开发指南

关联 [软件架构文档](architecture.md) 和 [功能需求文档](requirements.md)。本文定义 v1 协议草案，下面的示例用于协议测试，当前原版尚不能加载新格式。旧版 [Pot 开发指南](../../docs/plugin-development.md) 仅作功能对照。新格式不承诺执行 `.potext`。

## 先选择插件类型和技术栈

VOFELO 不提供官方插件脚手架。你可以从空目录开始，用文本编辑器编写 HTTP 或 JavaScript 插件，用普通 ZIP 工具打包后将扩展名改为 `.vofplugin`。通过宿主校验、完成授权和配置后即可启用。JSON Schema、TypeScript 类型声明和示例可按需参考，无需随包分发。

第一次开发翻译接口，可以直接跳到[用两个文件开发 HTTP 翻译插件](#用两个文件开发-http-翻译插件)。本指南的离线检查和打包步骤可以在 Windows PowerShell 中执行。导入、授权和真实请求需要后续的原生宿主。

每个插件用 `kind` 声明一个业务能力，用 `runtime` 选择一种执行方式。翻译、文字识别、语音合成、单词本分别对应 `translate`、`recognize`、`tts`、`collection`。输入输出见[请求与结果](#请求与结果)。

| runtime | 开发技术栈 | 主程序提供 | 作者交付 | 适用场景 |
| --- | --- | --- | --- | --- |
| `http` | UTF-8 JSON，文本编辑器即可 | 模板解析、HTTP 请求、响应提取，无需脚本引擎 | `plugin.json` 和 `request.json` | 单次请求即可得到 JSON 结果，例如翻译 |
| `js` | JavaScript ES 模块，或将 TypeScript 编译打包为 JS | QuickJS 工作进程、受限宿主 API、取消和超时 | `plugin.json` 和单个 `main.js` | 多次请求、字段转换、条件逻辑、Anki |
| `native` | Rust、C++、Go 等能交付 Windows x64 可执行程序的语言 | 启动和回收进程、管道通信、资源传递 | `plugin.json`、`bin/win-x64/worker.exe` 和私有依赖 | 本地 OCR、模型推理、第三方原生 SDK |

首版 HTTP 模板只处理 JSON 请求和响应。需要二进制图片、音频或复杂签名时，先确认脚本 API 是否支持，否则选原生进程。运行时不提供 Node.js、浏览器 DOM、TypeScript 编译器、Python、JVM 或 .NET。使用这些技术时须在开发端完成转换，或通过原生入口自行交付运行所需的环境。安装插件不应要求用户安装编译器。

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
| `ctx.storage` | 存放实例私有状态 | 无任意文件访问，不承担跨实例通信 |
| `ctx.log`、`ctx.signal` | 记录诊断和观察取消 | 不记录令牌、截图、原文或完整响应。取消后终止后续请求 |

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
| `tts` | text、language、voice | audio 资源引用及 MIME 类型 |
| `collection` | source、target、语言对及可选释义 | saved、可选条目 ID 或重复提示 |

源语言允许 `auto`。语言标识经适配层映射，缺能力时明确告知。图片和音频使用限时资源引用，作用域限于实例和当前请求。原生进程使用只读映射传图，指定宽高、步幅和像素格式，校验范围后访问。完成、取消或崩溃后回收句柄。避免将截图编码进控制消息和日志。

原生协议用父进程创建的专属管道，标准输入输出每行一条 UTF-8 JSON-RPC 2.0 消息。日志仅进标准错误。首条 `initialize` 交换 API 版本、插件 ID、架构和能力，校验后发送业务调用。请求 ID 在进程生命周期内唯一。

```json
{"jsonrpc":"2.0","id":13,"method":"translate","params":{"text":"hello","from":"en","to":"zh-CN"}}
```

```json
{"jsonrpc":"2.0","id":13,"result":{"text":"你好"}}
```

```json
{"jsonrpc":"2.0","method":"cancel","params":{"id":13}}
```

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

## 安装、更新与卸载

以新版用户目录为根。`plugins/<id>/<version>/` 保存安装内容，`data/<id>/<instance>/` 保存私有可写数据，`runtimes/<component>/<version>/<arch>/` 只由主程序写入。包文件与可写资源分开，私有下载使用插件自己的数据子目录。

1. 在暂存区校验清单、文件数、解压后总量、路径和来源。拒绝绝对路径、越界、链接、同名大小写冲突和异常压缩包。官方组件比对受信清单、签名与散列。未验证本地包明确标注来源风险。
2. `dependencies.shared` 由组件 ID 映射到兼容范围，例如 `^1.2.0` 允许 1.2.0 至低于 2.0.0 的稳定版本。优先沿用兼容锁定版本，其次选已安装的最高兼容版本。缺失时展示新增体积，允许取消或离线导入。网络失败不改变原安装。不同主版本允许并存，禁止静默切换 ABI。
3. `dependencies.private` 仅列出包内私有资源路径，供展示和边界验证。插件自管的后续下载由插件检查。宿主不为它解析第三方版本。私有依赖加载失败只标记该插件，给出插件自己的修复入口。
4. 锁定插件 ID 和组件版本后暂存新版本。保存精确版本、架构和散列，完成受限自检后原子切换激活记录。新增权限需重新同意。运行中请求使用原快照，失败恢复先前快照。未授权前不执行安装脚本。
5. 卸载先停用和排空请求，再移除该插件包及随包资源。单独处理其用户数据和私有下载，保留或删除由用户选择。共享库按已安装插件、回退版本和活跃进程重新计算引用。零引用后展示可回收空间，用户确认后清理。

## 权限与信任

HTTP 和 JS 的网络请求统一经过代理，校验协议、来源和每次重定向，跨来源不携带授权头。回环 AnkiConnect 单独声明并直连。远程 OCR 发送图片前逐次确认。日志默认不含选区、原文、代理密码和服务密钥。

原生 EXE 具有本机代码能力。**进程隔离只能限制故障传播，清单本身不能阻止原生进程联网或读文件。** 默认拒绝未经信任的原生插件自动执行。首期仅对明确授权的可信原生包提供执行入口，说明其实际系统访问能力。对要求强制离线或禁止文件访问的场景，需先验证系统沙箱策略，否则拒绝运行并提示原因。独立测试绕过宿主发起网络请求是否被系统阻止。
