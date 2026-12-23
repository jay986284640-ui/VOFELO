# VOFELO 插件开发指南

关联 [软件架构文档](architecture.md) 和 [功能需求文档](requirements.md)。本文定义 v1 协议草案，下面的示例用于协议测试，当前原版尚不能加载新格式。旧版 [Pot 开发指南](../../docs/plugin-development.md) 仅作功能对照。新格式不承诺执行 `.potext`。

## 管理边界

| 资源 | 负责方 | 安装与生命周期 |
| --- | --- | --- |
| HTTP 模板、配置表单、网络代理、QuickJS | 主程序 | 随核心发布，所有插件使用相同 API。按需启动脚本进程 |
| 多插件通用组件 | 主程序的共享目录 | 仅管理官方目录中已有的组件 ID、版本和架构。使用时明确告知大小与来源。首期目录可为空 |
| 专用引擎、特定版本 DLL、私有模型 | 插件作者及其安装逻辑 | 自带或在用户同意后由插件获取。版本选择、完整性验证、更新、清理由插件负责。宿主只约束目录、权限和配额 |
| 服务设置、凭据、用户生成的数据 | 用户，通过宿主管理 | 按服务实例隔离，升级保留。卸载单独询问是否清除，不写进插件包 |

共享的前提是多个独立插件实际复用、接口稳定、许可允许分发、节省体积可测，且有明确维护者。仅当满足条件再引入 ONNX Runtime、Python 等。WASM 暂缓。不要把每个插件声明的库都变成主程序的维护责任。

例如，两个 OCR 插件都兼容同一个公共推理接口时可共用引擎，各自维护模型和前后处理。某插件依赖指定版本的 Paddle Inference 和 OpenCV 时，用自己的工作进程和私有目录。宿主不扫描 DLL 猜测依赖，不覆盖私有版本，不修改系统 PATH，不把插件目录加入主进程 DLL 搜索路径。

## 开发路径

| 执行方式 | 适用场景 | 交付物 |
| --- | --- | --- |
| `http` | 单次 API 请求，可由字段映射表达 | 清单、请求模板 |
| `js` | 多请求、签名、条件逻辑、Anki | 清单、独立 ES 模块。TypeScript 在开发端打包为 JS，用户无需 Node.js |
| `native` | 本地 OCR、特定运行库、重计算 | 清单、对应架构 worker.exe 及私有资源。可用 Rust、C++ 等实现 |

插件发布为 ZIP 格式的 `.vofplugin`，根目录有 `plugin.json`。SDK 首批交付 JSON Schema、TypeScript 类型、离线模拟宿主、三类最小示例、清单校验与打包命令。开发模式仅加载用户指定的本地目录，重载前取消旧调用，生产模式不自动运行更改后的代码。

### 清单示例

```json
{
  "schemaVersion": 1,
  "apiVersion": 1,
  "id": "org.example.translate",
  "version": "1.0.0",
  "name": "示例翻译",
  "kind": "translate",
  "runtime": "js",
  "entry": "main.js",
  "settings": [
    { "key": "apiKey", "type": "secret", "label": "API Key", "required": true }
  ],
  "permissions": { "origins": ["https://api.example.org"] },
  "dependencies": { "shared": {}, "private": [] }
}
```

`id` 使用小写反向域名，限制为字母、数字、点和连字符组成的非空段。`schemaVersion` 描述清单，`apiVersion` 描述调用协议，均按支持的整数版本选择。`version` 是插件自身语义版本。入口为包内相对路径。拒绝未知必需能力、重复配置键、非法入口和不支持的架构，显示具体字段。

每个插件可创建多个服务实例。实例 ID 与包 ID 分开，分别存储名称、启用、顺序、模型、语言和密钥引用。配置表单支持文本、密码、布尔、数字和枚举，显示本地化标签，持久化稳定值。`secret` 写入后界面只显示是否已配置。

### 同一服务的两种写法

HTTP 插件将上例改为 `runtime=http`、`entry=request.json`，模板只读输入字段，支持固定 URL、结构化请求和受限的对象路径或数组索引。

```json
{
  "method": "POST",
  "url": "https://api.example.org/translate",
  "headers": { "Authorization": "Bearer {{secret.apiKey}}" },
  "json": { "text": "{{input.text}}", "target": "{{input.to}}" },
  "result": { "text": "$.translation" }
}
```

按字段替换后统一序列化，保留引号、换行和 Unicode。禁止执行表达式，缺少结果字段返回 `invalid_result`。密钥只允许由宿主填入已授权来源的指定请求头。JS 版本使用同一代理接口。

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

SDK 提供 `ctx.http`、`ctx.config`、`ctx.storage`、`ctx.log`、`ctx.signal`。签名操作由受限宿主函数使用密钥引用完成。新方法需声明版本和权限。JS 不开放系统命令、任意文件、直接套接字或加载本机 DLL 的入口。

## 从示例到可分发插件

1. 在独立工作目录建立 `example/plugin.json` 和 `example/main.js`，分别使用上面的清单和 JS 示例。官方示例将置于 `native/sdk/examples/`。示例域名只用于模拟请求，没有真实翻译服务。
2. 在模拟宿主中调用 `translate(ctx, { text: "hello", from: "en", to: "zh-CN" })`。让 `ctx.http.json` 检查请求方法、URL、目标语言和密钥引用，返回 `{ translation: "你好" }`。断言最终结果等于 `{ text: "你好" }`。测试不使用真实密钥。
3. 接入实际服务时同时更换清单来源、请求地址及字段映射。测试空输入、换行、中文引号、无有效密钥、拒绝授权、限流、超时、取消和缺失结果字段。使用 TypeScript 时先构建单个 ES 模块，不能依赖 Node.js 专有 API。
4. 在工作目录运行下列 PowerShell 命令。压缩包根目录直接包含清单与入口。不打包本地密钥、缓存、源映射和开发依赖。

```powershell
Compress-Archive -LiteralPath .\example\plugin.json, .\example\main.js -DestinationPath .\example.zip
Rename-Item -LiteralPath .\example.zip -NewName example.vofplugin
```

5. 新版宿主可用后，在外接服务导入、检查权限、配置测试账号并启用。确认翻译及禁用行为，提升版本号后测试覆盖升级和回退。若选择 HTTP 方式，清单和打包命令中的入口都改为 `request.json`。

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
