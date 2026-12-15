# Windows 发布流程

`main` 的 PR 必须通过 `vofelo-quality` 和 `vofelo-regression`。在 GitHub 的 **Settings → Rules → Rulesets** 为 `main` 要求 PR、这两个检查以及分支与目标分支同步，绕过名单留空。先让两项检查在 GitHub 上运行一次，再从 GitHub Actions 的检查结果中选取它们。

## 回归测试分层

每一级包含前一级的全部用例。以下数量按脚本中的用例组统计，每组包含多条断言。

| 层级 | 运行时机 | 覆盖范围 |
| --- | --- | --- |
| L1（5 组） | 合入 main 前必跑，对应 `vofelo-regression` | 配置存储、主题和翻译窗定位、截图像素及跨屏选区、长截图拼接、开发者回归（含历史预览、OCR、翻译、Anki 和录制限制） |
| L2（14 组） | 修改桌面交互后 | L1 加截图编辑、取消选区、裁剪、自动滚动、翻译和 OCR 多屏、OCR 插件、服务设置、录屏 |
| L3（30 组） | 发布前全量验证 | 全部 Regression 和 Desktop，含五分钟录制与三个候选包 |

```powershell
./scripts/test.ps1 -Level L1
./scripts/test.ps1 -Level L2
./scripts/test.ps1 -Level L3 -CandidateDirectory dist
./scripts/test.ps1 -Level L3 -ListCases
```

`-ListCases` 只列出所选层级的用例。L2 和 L3 需要解锁的 Windows 桌面并退出 VOFELO。L3 需要事先准备三个候选 ZIP。下方的手动工作流会自动构建候选包，分任务执行 L3。

## 合并前手动验证

在 **Actions → Validate and publish Windows release → Run workflow** 选择要验证的分支（例如 `dev`）。保留 **Test only** 和 **hosted**，版本号留空。运行会检查代码、执行回归测试、构建三个版本并运行桌面测试。可从 **Artifacts** 下载候选包和诊断文件。即使填写了版本号，测试模式也会跳过发布，不创建标签。

## 发布候选包

从 GitHub Releases 页面直接发布正式版或预发布版时，工作流会自动对该标签的提交执行检查、打包和桌面测试。标签须指向 `main` 历史中的提交。测试通过后会补充缺少的 Windows ZIP，保留已有同名附件和发布说明。页面会先显示源码包，Windows 附件在工作流成功后出现。上传中断可在 Actions 中重跑失败任务。仅创建标签或保存草稿不会触发此流程。

如需在全部测试通过后才公开版本，请使用以下手动流程。

1. 在 **Actions → Validate and publish Windows release → Run workflow** 选择 `main`，将 **Run mode** 改为 **Test and publish**，填写新版本号，例如 `v1.2.3`。桌面环境先选 `hosted`。
2. 工作流重新跑代码质量和开发者测试，生成 `VOFELO-win-x64-lite.zip`、`VOFELO-win-x64.zip` 和 `VOFELO-win-x64-ecdict.zip`。精简版跳过插件下载与打包。其他两版的插件与许可来自 `scripts/plugin-release.json` 固定的上游制品，经 SHA-256 校验。
3. 桌面任务验证同一批压缩包并运行交互测试。`isolated` 需要组织级 runner 组 `vofelo-release-desktop`，并在组策略中只允许本仓库的 `.github/workflows/release.yml@refs/heads/main`。测试机以独立用户在解锁桌面中运行。个人公开仓库可用 `hosted`。托管环境无法交互且缺少受限 runner 组时，发布会停在桌面测试。
4. 全量通过后，工作流创建或校验指向候选提交的版本标签，将三个候选 ZIP 上传到 Draft Release，然后公开发布。遇到失败在 Actions 运行详情查看 **Artifacts**。如果上传中断留下了同一版本的草稿，检查草稿状态后删除草稿并重跑。已发布版本请使用新版本号。

标准包包含 Google 翻译，离线词典包在同样的首位使用 ECDICT，两包其他插件一致。Anki 默认禁用。真实不同 DPI 的双屏、Anki 复习卡片和第三方服务连接在发布前做专项验证。

通用桌面测试（`desktop-scenarios`）与打包并行，打包完成后由 `desktop` 逐个验证三个 ZIP。两组都通过才会发布。每个交互任务需要独占一个 Windows 桌面，同一桌面只配置一个 runner。

两个桌面任务各限时 60 分钟。通用场景每个测试进程默认限时 120 秒，录屏时长测试需要实际录制 5 分钟，单独限时 360 秒，发行包每个测试进程限时 300 秒。超时会尝试保存截图、终止该次测试进程树并继续下一项。失败仍会阻止发布。GitHub 托管机没有音频输出设备时，语音测试会检查语音状态和 WAV 加载并发出警告，实际播放需在有音频设备的桌面验证。在 Actions 运行页面的 Artifacts 中下载 `desktop-scenario-diagnostics`（通用场景）或 `desktop-diagnostics`（发行包），先查看 `Desktop/summary.json`，再按用例名称查找日志和截图。

## 本地重跑

```powershell
./scripts/test.ps1 -Suite Regression
./scripts/publish.ps1 -Runtime win-x64
./scripts/publish.ps1 -Runtime win-x64 -Offline
./scripts/publish.ps1 -Runtime win-x64 -Lite
./scripts/test.ps1 -Suite Desktop -CandidateDirectory dist
# 也可以单独重跑其中一组
./scripts/test.ps1 -Suite Desktop -DesktopGroup Scenarios
./scripts/test.ps1 -Suite Desktop -DesktopGroup Packages -CandidateDirectory dist
./scripts/test.ps1 -Suite Desktop -Case candidate-standard -CandidateDirectory dist
./scripts/test.ps1 -Suite Desktop -Case candidate-lite -CandidateDirectory dist
```

桌面测试使用临时解包目录，需要退出当前 VOFELO，并在解锁的测试用户桌面串行运行。测试报告位于 `artifacts/test-results`。单个用例失败时，报告给出用例 ID、重跑命令、日志，以及桌面用例能够取得的截图和操作时间线。
