# Aidiediepaste

[English](README.md) | **简体中文**

一款极速、轻量、开源且可商用的 **Windows 10 (1903+) / Windows 11 (x64)** 截图与贴图工具。

基于现代 **C++20** 与 **Qt 6 Widgets** 构建 —— 零 Electron、免安装、零 Windows 注册表写入，空闲驻留系统托盘仅占约 5 MB 私有内存。

---

## 核心特性

- **多显示器混合 DPI 截图与窗口自动识别**：
  - 支持每显示器独立 `PerMonitorV2` 混合 DPI 截图遮罩、冻结屏幕实时预览、8 方向选区手柄调节、物理像素尺寸显示（`W × H`）、双格式剪贴板输出（保留透明通道的 `"PNG"` + `CF_DIBV5`），以及非 GUI 线程异步保存 PNG / JPEG。
  - **顶层窗口自动识别**：进入截图时通过 DWM（`DWMWA_EXTENDED_FRAME_BOUNDS`）自动快照可见顶层窗口，鼠标悬停即高亮目标窗口（空白桌面自动回退为当前显示器区域）—— 单击锁定当前悬停窗口，按下拖动即可自由框选区域。
  - **跨主题一致的浅色纯图标工具栏**：固定浅色高对比度悬浮截图工具栏与样式子栏，采用自定义矢量图标与延迟悬停提示（功能名称 + 快捷键），在 Windows 浅色与深色模式下均保持清晰一致。
- **非破坏性矢量标注、二次编辑与撤销/重做**：
  - 支持 **矩形框**（空心矩形）、**箭头**（抗锯齿等比箭头）、**文字**（多行行内编辑，原生支持中日韩输入法 IME）和 **马赛克**（惰性离屏像素化缓存，支持画笔与矩形框选两种模式）。
  - **已提交标注的交互式二次编辑**：对 **矩形框**、**箭头** 和 **文字** 标注均支持单击选中、拖动移位、8 个矩形控制点或 2 个箭头端点缩放、双击文字行内重新编辑、通过样式栏实时修改颜色/粗细/字号，以及按 `Delete` / `Backspace` 删除。
  - 基于命令模式的 **撤销 / 重做**（`Ctrl+Z` / `Ctrl+Y`），完整覆盖绘制、移动、缩放、重编辑、改样式与删除操作，确保预览、剪贴板、保存文件与贴图窗口 100% 所见即所得。
- **屏幕贴图（Pin to Screen）**：
  - 支持截图时直接贴图（`Ctrl+T`）或从 Windows 剪贴板贴图（`F3`，完整保留 PNG 透明通道）。
  - 始终置顶（`WS_EX_TOPMOST`）且不占用任务栏与 `Alt+Tab` 列表（`WS_EX_TOOLWINDOW`），支持跨混合 DPI 显示器流畅拖动、滚轮缩放（`< 100%` 平滑抗锯齿、`100%` 1:1 物理像素点对点、`> 100%` 像素锐利最近邻插值）、`Ctrl + 滚轮` 调节透明度，以及 `Shift+F3` 一键显示/隐藏全部贴图。
- **自定义全局快捷键**：在 `设置...`（`Settings...`）中无需重启即可实时修改快捷键，自动检测冲突并安全回滚，支持 `F1`–`F24`、`PrintScreen`、`Delete` 及修饰键组合。
- **零安装绿色便携版**：解压即用 —— 内置经过许可证审计的 Qt 6.12.1 DLL 与应用本地（App-Local）MSVC 运行库 DLL，无需额外安装 VC++ Redistributable，也无需管理员权限。配置文件默认保存于 `<程序目录>/config/settings.ini`（若所在目录只读，将自动回退至 `%LOCALAPPDATA%\Aidiediepaste\config\settings.ini` 并明确提示用户）。

---

## 下载与绿色便携使用

1. 前往 [GitHub Releases](https://github.com/happyJonychen/Aidiediepaste-win/releases/latest) 下载最新的 `Aidiediepaste-<version>-win64-portable.zip` 与 `SHA256SUMS.txt`。
2. *（可选）* 在 PowerShell 中校验压缩包 SHA-256 哈希值：
   ```powershell
   Get-FileHash .\Aidiediepaste-*-win64-portable.zip -Algorithm SHA256
   Get-Content .\SHA256SUMS.txt
   ```
3. 将压缩包解压到任意文件夹（或 U 盘），双击运行 `Aidiediepaste.exe`。
4. 程序启动后将静默驻留至 **Windows 系统托盘**。右键点击托盘图标可进行截图、剪贴板贴图、显示/隐藏/关闭全部贴图、打开设置及查看关于信息。

> **关于 Windows SmartScreen 与 Windows 11 智能应用控制的说明**：开源发行版二进制文件通过 GitHub Actions 公开透明构建，但目前**暂未进行代码签名**（尚未配备商业代码签名证书）。
> - **Windows Defender SmartScreen**（弹出 *“Windows 已保护你的电脑”*）：可先对照 `SHA256SUMS.txt` 校验文件（或按下方步骤从源码自行构建），随后点击 **更多信息 → 仍要运行**。
> - **Windows 11 智能应用控制（Smart App Control）**（弹出 *“智能应用控制已阻止可能不安全的应用”*）：在开启了智能应用控制的 Windows 11 设备上，尚未积累足够云端信誉的未签名可执行文件会被直接阻止，且系统不提供 *“仍要运行”* 按钮。在提供签名版本之前，如需运行未签名版本，请先校验 `SHA256SUMS.txt` 或审阅源码，然后在 **Windows 安全中心 → 应用和浏览器控制 → 智能应用控制设置** 中将其关闭后再运行。

---

## 默认快捷键

### 全局快捷键（可在托盘右键 → `Settings...` 中自定义）

| 功能 | 默认快捷键 | 说明 |
| :--- | :--- | :--- |
| **屏幕截图** | `F1` | 若 `F1` 已被其他程序占用，运行时将无损回退至 `Ctrl+Shift+A` |
| **剪贴板贴图** | `F3` | 将剪贴板中的图像（保留 PNG 透明通道）居中贴图至光标所在显示器 |
| **显示 / 隐藏全部贴图** | `Shift+F3` | 切换所有悬浮贴图的可见性，不会关闭贴图 |

### 截图与贴图窗口内快捷键

| 场景 | 快捷键 / 操作 | 功能 |
| :--- | :--- | :--- |
| 截图（选区阶段） | 悬停 + 单击 / 按下拖动 | 自动识别并锁定悬停窗口 / 拖动覆写为自由选区 |
| 截图 | `Enter` / `Ctrl+C` / 双击空白区域 | 复制选区到剪贴板并结束截图 |
| 截图 | `Ctrl+S` | 将选区保存为 PNG 或 JPEG |
| 截图 | `Ctrl+T` | 将选区直接贴图到屏幕 |
| 截图 | `Ctrl+Z` / `Ctrl+Y`（`Ctrl+Shift+Z`） | 撤销 / 重做标注 |
| 截图（标注编辑） | 单击 / 拖动手柄 / `Delete` 或 `Backspace` | 选中并移动 / 调整矩形框或箭头端点 / 删除选中标注 |
| 截图（文字编辑） | 双击文字 / `Enter` / `Ctrl+Enter` / `Esc` | 行内重新编辑 / 换行 / 提交文字 / 仅取消当前文字编辑 |
| 截图 | 鼠标右键 / `Esc` | 逐级回退（文字编辑 → 取消选中 → 退出工具 → 清除选区 → 取消截图） |
| 贴图窗口 | 鼠标滚轮 / `Ctrl + 滚轮` | 缩放（`10%–800%`） / 调节透明度（`15%–100%`） |
| 贴图窗口 | `Ctrl+C` / `Ctrl+S` | 复制贴图图像 / 另存为 PNG 或 JPEG |
| 贴图窗口 | 双击 / `Esc` | 关闭当前贴图窗口 |

---

## 从源码构建（Windows x64）

### 环境要求
- Windows 10 (1903+) 或 Windows 11 (x64)
- Visual Studio 2022 或 2026（使用 C++ 的桌面开发 x64 工具集）
- **Qt 6.12.1** 动态链接 MSVC 套件（`win64_msvc2022_64`，需包含 `Qt6Core`、`Qt6Gui`、`Qt6Widgets`）
- CMake 3.24+ 与 Ninja

### 配置、构建、测试与打包

请在 **x64 Native Tools Command Prompt for VS** 中（或先执行 `vcvarsall.bat x64` 后）运行：

```powershell
# 1. 配置并构建 Release 版本（开启 /W4 并将警告视为错误）
cmake --preset windows-x64-release `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.12.1\msvc2022_64" `
  -DAIDIEDIEPASTE_WARNINGS_AS_ERRORS=ON
cmake --build --preset windows-x64-release

# 2. 运行全部单元测试
ctest --preset windows-x64-release --output-on-failure

# 3. 打包绿色便携 ZIP 与 SHA256SUMS.txt（自动打包审计过的 Qt DLL 与 App-Local MSVC CRT）
powershell -ExecutionPolicy Bypass -File .\scripts\package-portable.ps1 `
  -BuildDir build\windows-x64-release `
  -QtDir "C:\Qt\6.12.1\msvc2022_64"
```

打包完成后，暂存目录、便携压缩包 `Aidiediepaste-<version>-win64-portable.zip` 与校验文件 `SHA256SUMS.txt` 将生成于 `dist/` 目录下。

---

## 开源许可与合规声明

- **Aidiediepaste** 项目源代码采用 **Apache License, Version 2.0** 协议开源 —— 详见 [LICENSE](LICENSE)。
- **Qt 6.12.1**（`Qt6Core.dll`、`Qt6Gui.dll`、`Qt6Widgets.dll`、`platforms/qwindows.dll`、`styles/qmodernwindowsstyle.dll`、`imageformats/qjpeg.dll`）严格以 **LGPL-3.0-only** 协议动态链接，无任何防重新链接或 DRM 限制，用户可自由替换为接口兼容的修改版 Qt DLL。对应的未修改 Qt 6.12.1 源码可从 [download.qt.io/official_releases/qt/6.12/6.12.1/](https://download.qt.io/official_releases/qt/6.12/6.12.1/) 公开获取。
- **Microsoft Visual C++ Redistributable Runtime**（`msvcp140.dll`、`msvcp140_1.dll`、`msvcp140_2.dll`、`vcruntime140.dll`、`vcruntime140_1.dll`）依据 Microsoft Visual Studio 许可条款（`REDIST.TXT`）以未修改形式随应用本地分发。
- 完整的第三方声明与许可证文本位于 [third_party_licenses/](third_party_licenses/)，Qt 6.12.1 许可审计记录详见 [docs/licensing-audit-qt-6.12.1.md](docs/licensing-audit-qt-6.12.1.md)。
