<p align="center">
  <img src="docs/assets/aidiediepaste-icon.png" alt="Aidiediepaste Logo" width="96" height="96">
</p>

<h1 align="center">Aidiediepaste</h1>

<p align="center">
  <a href="README.md">English</a> | <strong>简体中文</strong>
</p>

一款极速、轻量、开源且可商用的 **Windows 10 (1903+) / Windows 11 (x64)** 截图与贴图工具。

基于现代 **C++20** 与 **Qt 6 Widgets** 构建 —— 零 Electron、免安装、默认零 Windows 注册表写入，空闲驻留系统托盘保持低私有内存占用。

---

## 核心特性

- **多显示器混合 DPI 截图、两级智能识别与截图历史**：
  - 支持每显示器独立 `PerMonitorV2` 混合 DPI 截图遮罩、冻结屏幕实时预览、8 方向选区手柄调节、物理像素尺寸显示（`W × H`）、双格式剪贴板输出（保留透明通道的 `"PNG"` + `CF_DIBV5`），以及非 GUI 线程异步保存 PNG / JPEG。
  - **两级窗口与界面元素自动识别**：进入截图时通过 DWM（`DWMWA_EXTENDED_FRAME_BOUNDS`）瞬时快照顶层窗口，并配合受控后台 UI Automation（`IUIAutomation`）识别子元素（Chrome/Edge、VS Code、Windows 文件资源管理器 —— 包含冷启动时对窗格、工具栏、地址栏与条目的精细识别 —— Windows 设置、任务栏），按 `Tab` 逐级向上切换父容器/窗口（空白桌面自动回退为当前显示器区域，非管理员下对提权窗口优雅降级）—— 单击锁定，按下拖动即可覆写为自由选区。
  - **截图历史（默认 `,` / `.`，可在设置中自定义）**：截图过程中可前后回溯近期已完成的截图，继续调整选区与矢量标注（基于 `%TEMP%` 磁盘缓存并随退出自动清理，空闲内存保持 `≤ 35 MB`）；在设置中的 **截图内快捷键（仅截图时生效）** 可自由修改或清空，不占用全局快捷键。
  - **复制图像为文件（`Ctrl+Shift+C`）**：在后台线程将截图暂存为 PNG 并通过 `CF_HDROP` 写入剪贴板，可直接粘贴到文件资源管理器文件夹或支持文件粘贴的应用。
  - **跨主题一致的浅色纯图标工具栏**：固定浅色高对比度悬浮胶囊工具栏与样式子栏，采用统一细线矢量图标、品牌靛紫/珊瑚橙视觉高亮与双语悬停提示（功能名称 + 快捷键），在 Windows 浅色与深色模式下均保持清晰一致。
- **延迟截图**：
  - 通过系统托盘 **延迟截图** 子菜单（`3 秒` / `5 秒` / `10 秒` 及在 `设置...` 中自定义的 `1–30 秒` 默认延迟）或可选全局快捷键（默认未绑定），轻松截取右键菜单、下拉列表与悬停提示。
  - 倒计时期间在屏幕上方显示紧凑、不抢占焦点且防截入的悬浮倒计时胶囊（`WS_EX_NOACTIVATE` + `WDA_EXCLUDEFROMCAPTURE`），确保已打开的菜单与提示不会消失；随时可通过胶囊 `×` 按钮、`Esc` 或托盘取消。
- **高精度内置离线文字识别 / OCR（`Ctrl+O`）、侧边栏翻译（Form A）与原图覆盖式翻译（Form B）**：
  - 内置 **100% 离线 RapidOCR**，基于 **PP-OCRv4 Mobile** ONNX 模型（`Apache-2.0`）与动态按需加载的 **ONNX Runtime**（`MIT`，零 OpenCV DLL、冷启动零开销），在中英文混排、代码片段、深色终端及小字号界面文字上具备高准确率；RapidOCR 与回退引擎 `Windows.Media.Ocr` 均输出原始未缩放图像坐标下的文本行边界框。
  - **截图内非关闭式外部侧栏**：在截图时按 `Ctrl+O` 或点击工具栏 OCR 图标，原冻结截图、选区、标注与工具栏保持完全打开，并在选区外侧弹出跨主题一致的浅色 `文字识别结果` 面板 —— 支持划选部分文字 `Ctrl+C`、一键 `复制全部`、调整选区后点击 `重新识别`，以及按 `Esc` 优先仅关闭识别面板；面板关闭或空闲后自动释放 ONNX 会话，托盘空闲内存回落 `≤ 35 MB`。
  - **侧边栏即时翻译（Form A）**：同时集成于截图内 OCR 面板与贴图 / 滚动截屏 OCR 结果窗口。支持选择目标语言（`自动（中 ↔ 英）`、`简体中文`、`英文`、`日文`、`韩文`、`法文`、`德文`），点击 **翻译** 即可上下对照查看原文与译文，并支持自由划选或一键 **复制译文**。
  - **原图覆盖式翻译（Form B）**：直接通过截图内 OCR 面板与 OCR 结果窗口中的 **覆盖原图** 切换按钮触发（主工具栏保持清爽零新增按钮）。自动将定位到的 OCR 文本行按段落智能分组（保留双栏与独立按钮边界）、通过单次批量请求调用已配置翻译引擎、使用抗噪边缘中位数算法采样浅色 / 深色（`#1E1E1E`）/ 彩色界面背景与高对比度 WCAG 前景色，并自动二分拟合字号与防碰撞扩展排版。截图内开启时以非破坏性图层实时渲染于用户标注下方，支持随时开关对比，并在 **复制**、**复制为文件**、**另存为**、**贴图** 时自动烘焙输出；在 OCR 结果窗口内提供译图预览与 **复制译图**、**保存译图...**、**贴出译图**（关闭即刻释放缓存）。
  - **多服务商 BYOK 与本地翻译引擎**：支持 **OpenAI 兼容接口**（内置 **DeepSeek**、**通义千问 (DashScope)**、**智谱 GLM**、**OpenAI**、本地 **Ollama** `127.0.0.1:11434`、本地 **LM Studio** `127.0.0.1:1234` 一键 `/models` 发现，以及 **自定义** 预设）、**有道智云翻译 v3**、**百度翻译开放平台** 与 **DeepL API**（自动识别 `:fx` 免费与专业版接口），全面支持单段文本翻译与单次批量覆盖翻译。基于 Windows 原生 **`WinHTTP`** + **`BCrypt`** 实现（远程服务强制 HTTPS，仅本机回环地址允许 HTTP 且自动绕过系统代理；零 `Qt6Network.dll`、零新增打包 DLL）。
  - **Windows DPAPI 密钥加密存储**：在设置中保存的所有 API 密钥与秘钥均通过 Windows 原生 **DPAPI**（`CRYPT32.dll`，仅限当前用户）加密为 `"dpapi:v1:<base64>"` 后再写入便携配置 `<程序目录>/config/settings.ini`，明文密钥永不落盘或写入日志。
- **滚动截屏（`Ctrl+L`，Beta）**：
  - *Beta 功能*：通过 **`Ctrl+L`** 或截图工具栏滚动截屏图标，对长网页、长文档、聊天记录与代码视图进行垂直长图拼接 —— 采用纯 C++20 吸顶导航栏/吸底栏与滚动条抗干扰拼接算法（零 OpenCV，最高支持 `20,000 px` 高度上限）。
  - 支持按区域高度自适应的自动滚动、位于选区外侧的鼠标穿透边框与防截入外部悬浮 HUD（含实时缩略预览）、非管理员下遇到提权窗口时自动切换 **手动滚轮拼接模式**，以及轻量级预览导出窗口（一键 `复制`、`复制为文件`、`另存为`、`贴图`、`OCR`）。
- **非破坏性矢量标注、自由画笔、智能混合矢量橡皮擦、滚轮实时调节粗细、二次编辑与撤销/重做**：
  - 支持 **矩形框**（空心矩形）、**箭头 / 直线**（紧凑浅色下拉菜单切换 `实线箭头`、`虚线箭头`、`实线`、`虚线`）、**自由画笔**（带点抽稀与单点圆点绘制的顺滑抗锯齿二次贝塞尔曲线）、**文字**（可拖拽 8 手柄调节宽度的自动增高行内文本框，彻底杜绝打字静默滚出视野、原生支持中日韩输入法 IME，提供固定浅色 **粗体 / 斜体 / 下划线 / 删除线** 格式下拉菜单及 **字号预设下拉 + `8–144 px` 自定义数字输入**）、**马赛克**（惰性离屏像素化缓存，支持画笔与矩形框选两种模式），以及 **智能混合矢量橡皮擦**（胶囊扫描局部矢量裁切画笔与马赛克画笔且保持原 Z 序与零像素蒙版开销、矩形框仅擦除边框不误删框内涂鸦、箭头 / 直线 / 文字 / 矩形马赛克整对象擦除并带悬停高亮预览、实时双对比度圆形光标圈，以及单次拖拽合并为单步撤销/重做）。
  - **鼠标滚轮实时调节粗细与字号**：截图期间滚动鼠标滚轮即可实时调节矩形框 / 箭头 / 直线 / 画笔的 **线条粗细（`1–24 px`）**、**马赛克画笔宽度（`8–64 px`）** / **块大小（`4–36 px`）**、**橡皮擦大小（`8–64 px`）** 以及 **文字字号（`8–144 px`）**，同步刷新样式栏 `N px` 实时读数并在光标附近显示轻盈的尺寸指示圈（或实时橡皮擦圆环），连续滚轮微调选中标注自动合并为单条撤销记录，并持久化到 `settings.ini`。
  - **已提交标注的交互式二次编辑**：对 **矩形框**、**箭头 / 直线**、**画笔** 和 **文字** 标注均支持单击选中、拖动移位、8 个矩形控制点 / 2 个端点 / 左右文本换行宽度手柄缩放（实时自动折行重排）、双击文字零跳动行内重新编辑、通过样式栏或滚轮实时修改颜色/粗细/线型/格式/自定义字号，以及按 `Delete` / `Backspace` 删除。
  - 基于命令模式的 **撤销 / 重做**（`Ctrl+Z` / `Ctrl+Y`），完整覆盖绘制、移动、缩放、重编辑、改样式与删除操作，确保预览、剪贴板、复制文件、保存文件与贴图窗口 100% 所见即所得。
- **屏幕贴图（Pin to Screen）**：
  - 支持截图时直接贴图（`Ctrl+T`）、从滚动截屏预览贴图或从 Windows 剪贴板贴图（`F3`，完整保留 PNG 透明通道）。
  - 始终置顶（`WS_EX_TOPMOST`）且不占用任务栏与 `Alt+Tab` 列表（`WS_EX_TOOLWINDOW`），支持跨不同 DPI 显示器稳定单调拖动（无疯狂放大抖动）、滚轮缩放（`< 100%` 平滑抗锯齿、`100%` 1:1 物理像素点对点、`> 100%` 像素锐利最近邻插值）、`Ctrl + 滚轮` 调节透明度、`Ctrl+O` 贴图旁离线文字识别、`Ctrl+Shift+C` 复制为文件，以及 `Shift+F3` 一键显示/隐藏全部贴图。
- **中英文双语界面与首次启动使用指南**：
  - 默认 **自动（跟随系统）**，依据 Windows 显示语言自动匹配，并可在 `设置...`（或使用指南第 1 页内嵌语言选择器）中随时实时切换 **English** / **简体中文**，无需重启。
  - **首次启动使用指南**：首次启动自动展示紧凑的 5 页纯 `QPainter` 交互式双语使用指南，内置自定义矢量示意图、实时语言切换与当前用户快捷键动态展示；可随时跳过、从系统托盘或“关于”窗口重新打开，关闭后闲置内存为 `0 KB`。
- **检查更新与非管理员便携自更新**：
  - 支持从系统托盘（`检查更新...`）、`设置...`（`立即检查`）与“关于”窗口手动检查，并提供默认开启的 **启动时自动检查更新** 开关（启动约 5 秒后在后台非阻塞静默检查，离线/已是最新/已跳过版本时全程静默不打扰）。
  - 基于 Windows 原生 **`WinHTTP`**（强制 HTTPS + 官方 GitHub 域名白名单 + 自动遵循系统/企业代理）、**`BCrypt`** `SHA256SUMS.txt` 完整性校验与进程内 **`miniz`**（`MIT`）安全解压 —— 零 `Qt6Network.dll`、零 OpenSSL、零外部脚本、零 UAC 提权弹窗。采用原地备份与原子回滚机制替换程序文件，严格保护 `<程序目录>/config/` 与同目录其他个人文件；当程序目录只读时自动提示并引导 **打开下载页** 手动更新。
- **全新几何折纸“A”品牌图标**：
  - 在文件资源管理器、任务栏、系统托盘（浅色与深色模式）、关于窗口及全部对话框中统一呈现高清多分辨率矢量品牌图标。
- **双标签页设置（`常规与快捷键` / `翻译`）、自定义快捷键与可选非管理员开机自启**：
  - 紧凑双标签页 `设置...` 对话框将 **常规与快捷键**（全局/截图内快捷键、语言、截屏延迟、自启、更新、便携路径）与 **翻译**（服务商与预设选择、带显示/隐藏切换的 DPAPI 加密凭证、`/models` 刷新模型与异步 **测试连接**）清晰分离，切换服务商不会覆盖其他服务商已保存的密钥。
  - 无需重启即可实时修改 **全局快捷键**（`F1`–`F24`、`PrintScreen`、`Delete` 及修饰键组合）与 **截图内历史快捷键**（不注册全局热键），采用显式点击录制交互（打开设置或切换标签页均不会禁用全局热键），支持自动冲突检测与安全回滚。
  - **可选非管理员开机自启**：在设置中提供默认关闭的当前用户 `HKCU\...\Run` 开关（无需管理员/UAC，未启用时零注册表写入）。
- **零安装绿色便携版**：解压即用（压缩包约 30–35 MB，100% 离线，无需管理员权限）—— 本地内置经过许可证审计的 Qt 6.12.1 DLL、应用本地（App-Local）MSVC 运行库 DLL、动态加载的 `onnxruntime.dll`（`MIT`）以及离线 PP-OCRv4 识别模型（`Apache-2.0`），无需安装 VC++ Redistributable 或联网下载。配置文件默认保存于 `<程序目录>/config/settings.ini`（若所在目录只读，将自动回退至 `%LOCALAPPDATA%\Aidiediepaste\config\settings.ini` 并明确提示用户）。

---

## 下载与绿色便携使用

1. 前往 [GitHub Releases](https://github.com/happyJonychen/Aidiediepaste-win/releases/latest) 下载最新的 `Aidiediepaste-<version>-win64-portable.zip` 与 `SHA256SUMS.txt`。
2. *（可选）* 在 PowerShell 中校验压缩包 SHA-256 哈希值：
   ```powershell
   Get-FileHash .\Aidiediepaste-*-win64-portable.zip -Algorithm SHA256
   Get-Content .\SHA256SUMS.txt
   ```
3. 将压缩包解压到任意文件夹（或 U 盘），双击运行 `Aidiediepaste.exe`。
4. 程序启动后驻留至 **Windows 系统托盘**（首次运行会弹出 5 页 **使用指南**）。右键点击托盘图标可进行截图、延迟截图、剪贴板贴图、显示/隐藏/关闭全部贴图、打开设置、使用指南、检查更新及查看关于信息。

> **关于 Windows SmartScreen 与 Windows 11 智能应用控制的说明**：开源发行版二进制文件通过 GitHub Actions 公开透明构建，但目前**暂未进行代码签名**（尚未配备商业代码签名证书）。
> - **Windows Defender SmartScreen**（弹出 *“Windows 已保护你的电脑”*）：可先对照 `SHA256SUMS.txt` 校验文件（或按下方步骤从源码自行构建），随后点击 **更多信息 → 仍要运行**。
> - **Windows 11 智能应用控制（Smart App Control）**（弹出 *“智能应用控制已阻止可能不安全的应用”*）：在开启了智能应用控制的 Windows 11 设备上，尚未积累足够云端信誉的未签名可执行文件会被直接阻止，且系统不提供 *“仍要运行”* 按钮。在提供签名版本之前，如需运行未签名版本，请先校验 `SHA256SUMS.txt` 或审阅源码，然后在 **Windows 安全中心 → 应用和浏览器控制 → 智能应用控制设置** 中将其关闭后再运行。

---

## 默认快捷键

### 全局快捷键（可在托盘右键 → `设置...` 中自定义）

| 功能 | 默认快捷键 | 说明 |
| :--- | :--- | :--- |
| **屏幕截图** | `F1` | 若 `F1` 已被其他程序占用，运行时将无损回退至 `Ctrl+Shift+A` |
| **延迟截图** | *（默认未绑定）* | 可选全局快捷键，使用设置的 `1–30 秒` 默认延迟（默认 `3 秒`）；也可随时从托盘 → **延迟截图**（`3 秒` / `5 秒` / `10 秒`）触发 |
| **剪贴板贴图** | `F3` | 将剪贴板中的图像（保留 PNG 透明通道）居中贴图至光标所在显示器 |
| **显示 / 隐藏全部贴图** | `Shift+F3` | 切换所有悬浮贴图的可见性，不会关闭贴图 |

### 截图与贴图窗口内快捷键

| 场景 | 快捷键 / 操作 | 功能 |
| :--- | :--- | :--- |
| 截图（选区阶段） | 悬停 + 单击 / 按下拖动 | 自动识别并锁定悬停元素或窗口 / 拖动覆写为自由选区 |
| 截图（选区阶段） | `Tab` | 逐级向上切换已识别的子元素 / 父容器 / 顶层窗口 |
| 截图 | `,` / `.` *（可在设置中自定义）* | 切换到上一条 / 下一条截图历史（仅截图内生效，支持继续编辑选区与标注） |
| 截图 | `Enter` / `Ctrl+C` / 双击空白区域 | 复制选区到剪贴板并结束截图 |
| 截图 | `Ctrl+Shift+C` | 复制选区为 PNG 文件（`CF_HDROP`），可直接粘贴到文件夹或应用 |
| 截图 | `Ctrl+O` | 离线文字识别（PP-OCRv4），在选区外侧弹出非关闭式结果面板，支持侧边栏翻译（Form A）与 **覆盖原图**（Form B） |
| 截图 | `Ctrl+L` | 对当前选区启动 **滚动截屏** *（Beta）* |
| 截图 | `Ctrl+S` | 将选区保存为 PNG 或 JPEG |
| 截图 | `Ctrl+T` | 将选区直接贴图到屏幕 |
| 截图 | `Ctrl+Z` / `Ctrl+Y`（`Ctrl+Shift+Z`） | 撤销 / 重做标注（单次橡皮擦拖拽合并为单步撤销） |
| 截图（标注调节） | 鼠标滚轮 | 实时调节矩形框 / 箭头 / 画笔粗细（`1–24 px`）、马赛克宽度/块大小、橡皮擦大小（`8–64 px`）或文字字号（`8–144 px`） |
| 截图（标注编辑） | 单击 / 拖动手柄 / `Delete` 或 `Backspace` | 选中并移动 / 调整矩形框、箭头端点或文本换行宽度 / 删除选中标注 |
| 截图（文字编辑） | 双击文字 / `Enter` / `Ctrl+Enter` / `Esc` | 行内重新编辑 / 换行（自动增高） / 提交文字 / 仅取消当前文字编辑 |
| 截图 | 鼠标右键 / `Esc` | 逐级回退（OCR 面板 / 编辑 / 文字 → 取消选中 → 退出工具 → 清除选区 → 取消截图） |
| 滚动截屏 *（Beta）* | `Enter` 或 `Space` / `Esc` | 完成拼接并打开预览 / 取消滚动截屏 |
| 贴图窗口 | 鼠标滚轮 / `Ctrl + 滚轮` | 缩放（`10%–800%`） / 调节透明度（`15%–100%`） |
| 贴图窗口 | `Ctrl+C` / `Ctrl+Shift+C` / `Ctrl+O` / `Ctrl+S` | 复制贴图 / 复制为 PNG 文件（`CF_HDROP`） / 离线文字识别（OCR） / 另存为 PNG 或 JPEG |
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
# 1. 下载并 SHA-256 校验离线 RapidOCR 运行库与 PP-OCRv4 模型至 third_party/ocr-cache/
powershell -ExecutionPolicy Bypass -File .\scripts\fetch-ocr-assets.ps1

# 2. 配置并构建 Release 版本（开启 /W4 并将警告视为错误）
cmake --preset windows-x64-release `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.12.1\msvc2022_64" `
  -DAIDIEDIEPASTE_WARNINGS_AS_ERRORS=ON `
  -DAIDIEDIEPASTE_REQUIRE_RAPIDOCR=ON
cmake --build --preset windows-x64-release

# 3. 运行全部单元测试与离线 OCR 端到端测试
ctest --preset windows-x64-release --output-on-failure

# 4. 打包绿色便携 ZIP 与 SHA256SUMS.txt（打包 13 个审计二进制 + 2 个 PP-OCRv4 ONNX 模型）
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
- **ONNX Runtime 1.20.1**（`onnxruntime.dll`，来自微软官方 NuGet `Microsoft.ML.OnnxRuntime`）依据 **MIT 协议** 在运行时按需动态加载 —— 详见 [third_party_licenses/ONNXRUNTIME-MIT.txt](third_party_licenses/ONNXRUNTIME-MIT.txt)。
- **PaddleOCR PP-OCRv4 Mobile / RapidOCR ONNX 模型**（`ocr/ch_PP-OCRv4_det_infer.onnx`、`ocr/ch_PP-OCRv4_rec_infer.onnx`）依据 **Apache License, Version 2.0** 协议随包分发 —— 详见 [third_party_licenses/PADDLEOCR-RAPIDOCR-APACHE-2.0.txt](third_party_licenses/PADDLEOCR-RAPIDOCR-APACHE-2.0.txt)。
- **miniz 3.0.2** 依据 **MIT 协议** 静态编译至 `Aidiediepaste.exe`，用于防 Zip-Slip 的进程内更新包安全解压（零新增运行时 DLL；全包严格保持 **13 个已审计二进制文件 + 2 个 `ocr/*.onnx` 模型**）—— 详见 [third_party_licenses/miniz-LICENSE.txt](third_party_licenses/miniz-LICENSE.txt)。
- 完整的第三方声明与许可证文本位于 [third_party_licenses/](third_party_licenses/)，运行时与依赖许可审计记录详见 [docs/licensing-audit-qt-6.12.1.md](docs/licensing-audit-qt-6.12.1.md)。
