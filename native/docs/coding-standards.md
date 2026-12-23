# 原生代码开发规范

适用于自研 C++ 和原生工程脚本。库清单与边界见[软件架构](architecture.md#按功能分库与分包)，进度见[路线图](roadmap.md)。

## 工具与验证

开发机使用 Windows x64、Visual Studio 2022 Build Tools 的 MSVC v143、Windows SDK 和 CMake 3.25 以上。安装 C++ 桌面开发工作负载及 CMake 工具即可。构建脚本优先用 vswhere 找到 VS 自带的 CMake，找不到再使用 PATH。不要求完整 IDE、Ninja 或 .NET SDK。

从 `native/` 运行。系统限制本地脚本时可在 VS 开发者终端执行下方等价的 CMake 命令。

```powershell
.\scripts\check.ps1 -Configuration Release
.\scripts\check.ps1 -Configuration Debug
```

```powershell
cmake --preset win-x64
cmake --build --preset release
ctest --preset release
cmake --build --preset debug
ctest --preset debug
```

使用 C++23、UTF-8、Unicode Windows API、`/W4 /WX /permissive-`，Release 静态运行库 `/MT`，Debug 为 `/MTd`。检查具体依赖的导入表，避免引入需要另外安装的运行库。第三方代码独立目标配置，保留上游告警策略。格式按 [clang-format 配置](../.clang-format) 执行。

## 目录和接口

- 库与目录用小写下划线。功能库目标 `vofelo_capture`、别名 `vofelo::capture`、命名空间 `vofelo::capture`。按任务分包，如 `capture/countdown`。对外只公开 `include/vofelo/capture/`，内部文件用相对本库的私有路径。
- 文件名如 `selection_rect.cpp`。类型、函数使用 `SelectionRect`、`ClipToScreen`，参数与局部变量用 `screenBounds`，私有字段用 `screenBounds_`，常量用 `kHistoryLimit`。布尔名称说明条件。数值注明单位，区分桌面像素、图像像素、DIP 和时间。
- 公开头自足、使用 `#pragma once`，不在头文件引入整个命名空间。接口注明所有权、回调线程、可否取消及失败语义。禁止跨库包含私有头文件。实现所需链接依赖标记为 PRIVATE。共享接口确有外部类型时才传播依赖。
- 图像只读共享。编辑时显式创建新缓冲。跨度、长度与面积做溢出检查。用户可见文案使用稳定资源键，持久化使用稳定 ID。内部边界约定 UTF-8，Win32 边界显式转换 UTF-16。

## 资源、线程和错误

- 局部值优先，独占资源用 RAII。COM 使用 ComPtr，句柄按来源成对释放，如 GetDC 与 ReleaseDC、CreateCompatibleDC 与 DeleteDC。还原选中的 GDI 对象后再销毁。不可拥有的引用用视图或借用指针并声明生命周期。
- 窗口归 UI 线程。耗时任务传值或持有只读快照，带会话 ID 和取消信号，不跨线程捕获裸窗口对象。失焦、取消、关闭与晚到结果都要测试。禁止持锁回调、在窗口过程等待网络、跨线程同步互等。
- 检查 HRESULT 和 Win32 错误约定，失败后及时读取 GetLastError。可恢复错误返回结构化结果，区分取消、资源耗尽和系统故障。异常在窗口过程、工作线程入口与进程协议边界转换。退出路径也要验证编码封尾和句柄回收。
- 日志只保留组件、事件、关联编号、耗时、脱敏错误码。禁止记录图像、输入文本、凭据、带参数的请求 URL 和完整响应。写配置采用同目录临时文件与原子替换。

## 测试与提交

测试名说明动作和预期。例如 `capture_selection_clips_negative_origin`。算法使用合成帧和可控时钟，验证边界、取消、失败和重入。注册到 CTest，Release 中也要执行断言。会操作桌面、网络或真实凭据的用例单独分组，默认检查不可依赖这些条件。

按单个功能或修复组织提交，提交说明关联 F 编号和可观察结果。记录 Debug、Release、桌面或手工验证范围，不能把未跑的项记为通过。涉及依赖和包体时按[架构中的依赖策略](architecture.md#第三方依赖与体积管理)记录变化。
