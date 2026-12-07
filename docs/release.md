# GitHub 首版与后续发布

项目的 Windows x64 便携包由 GitHub Actions 构建，工作流位于 [`.github/workflows/release.yml`](../.github/workflows/release.yml)。发布使用 Windows runner，从各插件的 GitHub Release 下载已固定版本的 `.potext` 和许可文件，校验 SHA-256、插件 ID、类型后构建自包含的 `VOFELO-win-x64.zip`，最后上传到当前 GitHub Release。

## 首次发布 v1.0.0

Google 翻译插件由独立仓库 [`jay986284640-ui/pot-google_translate`](https://github.com/jay986284640-ui/pot-google_translate) 维护。其 `v1.0.0` Release 已提供 `.potext` 制品；VOFELO 只在发布清单中记录版本、下载地址和 SHA-256，不保存插件代码或成品。

1. 将包含此工作流和发布清单的代码推送到 `main`。
2. 在 GitHub 创建 `v1.0.0` 的 Draft Release。
3. 发布该 Release。`release.published` 事件会启动工作流。工作流从 Google、DeepSeek-R1、火山 TTS 和 Paddle OCR 各自的 GitHub Release 获取固定版本制品，并上传 `VOFELO-win-x64.zip`。

工作流不会自行创建 Release。若构建失败，修正原因后可在 Actions 页面使用 `workflow_dispatch`，输入已存在的 Release tag 重新构建。

## 后续版本

创建并发布新 tag 的 Release 会触发同一工作流。插件、许可和应用版本按清单固定。升级任何插件时，先确保插件仓库已发布对应 `.potext` 和许可文件，再更新 VOFELO 清单中的版本、下载地址和 SHA-256。Paddle OCR 当前只随 Windows x64 包发布。
