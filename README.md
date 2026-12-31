<p align="center">
  <img src="docs/assets/aidiediepaste-icon.png" alt="Aidiediepaste Logo" width="96" height="96">
</p>

<h1 align="center">Aidiediepaste</h1>

<p align="center">
  <strong>English</strong> | <a href="README.zh-CN.md">简体中文</a>
</p>

An ultra-fast, lightweight, open-source, commercially usable screenshot and screen-pinning utility for **Windows 10 (1903+) / Windows 11 (x64)**.

Built with modern **C++20** and **Qt 6 Widgets** — zero Electron, zero installer, zero Windows Registry writes by default, and low private memory at idle.

---

## Features

- **Smart Multi-Monitor Capture, Two-Tier Auto-Detection & Capture History**:
  - Per-monitor `PerMonitorV2` mixed-DPI capture overlays with frozen screen preview, 8-way resize handles, physical pixel dimensions (`W × H`), dual-format clipboard output (alpha-preserving `"PNG"` + `CF_DIBV5`), and off-GUI-thread PNG/JPEG saving.
  - **Two-Tier Window & Sub-Element Auto-Detection**: Instant DWM (`DWMWA_EXTENDED_FRAME_BOUNDS`) top-level window snapping at capture entry paired with bounded background UI Automation (`IUIAutomation`) sub-element detection (Chrome/Edge, VS Code, Windows File Explorer — including crisp cold-start pane, toolbar, address bar, and item granularity — Windows Settings, Taskbar), `Tab` to cycle upward through ancestor containers/windows, bare-desktop monitor fallback, and graceful non-admin UIPI fallback on elevated windows — single-click to lock, or press and drag to override with a freeform region.
  - **Capture History (`,` / `.`, customizable in Settings)**: Browse recent completed captures during an active capture session and continue editing their selection and vector annotations (disk-backed ephemeral `%TEMP%` cache, automatically cleaned on exit, keeping idle RAM `≤ 35 MB`). Rebind or clear Previous/Next history shortcuts under **Capture Shortcuts (In-Capture Only)** in `Settings...` without registering them system-wide.
  - **Copy Image as File (`Ctrl+Shift+C`)**: Stage a PNG into `%TEMP%` off the GUI thread and copy via `CF_HDROP` so screenshots (and pinned images) paste directly into File Explorer folders or file-accepting apps.
  - **Theme-Independent Light Icon-Only Toolbar**: Crisp fixed-light floating capsule capture toolbar and style sub-bar with custom monoline vector icons, brand Indigo/Coral visual accents, and localized hover tooltips (action + shortcut), remaining high-contrast and consistent across both Windows Light Mode and Dark Mode.
  - **Quick System Tray Controls**: Single left-click the System Tray icon to start screen capture immediately, and hover over the tray icon anytime to view your live active **Capture** and **Pin** hotkeys.
- **Snipaste-Style Pixel Magnifier & Color Picker**:
  - **Built-In Capture Magnifier**: Automatically displays a crisp fixed-light `11 × 11` physical-pixel zoom loupe (nearest-neighbor sampling from the untouched screen buffer with dual-contrast center pixel reticle, live color swatch, formatted color value, and physical `(x, y)` coordinates) while hovering or dragging a selection during capture. Press **`Shift`** to toggle **`HEX` (`#RRGGBB`) ↔ `RGB` (`R, G, B`)** (persisted in `settings.ini`), or press **`C`** to copy the sampled color to the clipboard, exit capture, and show a localized tray confirmation.
  - **Standalone Tray Color Picker**: Launch **System Tray → Color Picker** to freeze all monitors completely un-dimmed with zero window-detection overhead — press **Left-Click** or **`C`** to copy the color and exit, **`Shift`** to toggle `HEX` / `RGB`, or **`Esc` / Right-Click** to cancel.
  - **Palette Screen Eyedropper**: Click the **Eyedropper** button inside the custom color palette to sample any pixel across monitors straight into your active annotation tool, open `InlineTextEditor`, or selected committed annotation without leaving capture.
- **Delayed Capture**:
  - Capture right-click context menus, dropdowns, and hover tooltips cleanly via the System Tray **Delayed Capture** submenu (`3 s` / `5 s` / `10 s`, plus your configured `1–30 s` default delay) or an optional customizable global hotkey (unbound by default in `Settings...`).
  - Displays a compact, non-focus-stealing, capture-excluded floating countdown HUD (`WS_EX_NOACTIVATE` + `WDA_EXCLUDEFROMCAPTURE`) so open menus and tooltips never close; cancel anytime via the HUD `×` button, `Esc`, or the System Tray.
- **Offline Text Recognition / OCR (`Ctrl+O`), Sidebar Translation (Form A) & In-Image Overlay Translation (Form B)**:
  - Built-in **100% offline RapidOCR** powered by **PP-OCRv4 Mobile** ONNX models (`Apache-2.0`) and dynamically loaded **ONNX Runtime** (`MIT`, zero OpenCV DLLs, zero cold-startup overhead), delivering crisp accuracy across Simplified/Traditional Chinese, English, code, dark-mode terminals, and small UI text (with positioned line bounding boxes from both RapidOCR and `Windows.Media.Ocr` fallback).
  - **Non-Closing External Side Panel During Capture & Privacy-Safe Redaction**: Triggering `Ctrl+O` (or the toolbar OCR icon) keeps the frozen screenshot, selection, annotations, and action bar alive while displaying a theme-independent light `OCR Result` panel strictly outside the selection — supporting partial selection + `Ctrl+C`, `Copy All`, live selection resize + `Re-recognize`, and `Esc` panel-first dismissal. **Mosaic and Brush annotations automatically redact underlying pixels before OCR and translation** so masked sensitive text is never recognized or transmitted, while Box, Arrow, and Text callouts stay excluded so they never degrade OCR accuracy. Cached ONNX sessions unload automatically when OCR closes/idles so tray RAM rebounds `≤ 35 MB`.
  - **Sidebar Translation (Form A)** in both the in-capture OCR panel and the Pin / Scrolling Capture OCR result dialog: pick a target language (`Auto (ZH ↔ EN)`, `Simplified Chinese`, `English`, `Japanese`, `Korean`, `French`, `German`) and click **Translate** to compare Original OCR and Translated text side-by-side with one-click **Copy Translation**.
  - **In-Image Overlay Translation (Form B)**: Integrated directly into `CaptureOcrPanel` and `OcrResultDialog` via the checkable **Overlay** toggle (zero extra main-toolbar clutter). Groups positioned OCR line boxes into natural paragraphs while preserving multi-column and button boundaries, runs a single-call batch translation across all configured providers, samples noise-immune border-median background and WCAG high-contrast foreground colors (handling Light, Dark `#1E1E1E`, and colored UIs cleanly), and auto-fits translated typography with collision-free bounded expansion. During capture, Overlay renders live and non-destructively beneath user annotations for instant A/B toggling and automatically bakes into **Copy**, **Copy as File**, **Save As**, and **Pin** while active; in `OcrResultDialog`, it shows a translated image preview with **Copy Image**, **Save Image...**, and **Pin Image** actions (releasing preview buffers immediately on close).
  - **Multi-Provider BYOK & Local Translation Engine**: Supports **OpenAI-Compatible** endpoints (quick presets for **DeepSeek**, **Qwen / DashScope**, **Zhipu GLM**, **OpenAI**, local **Ollama** `127.0.0.1:11434`, local **LM Studio** `127.0.0.1:1234` with `/models` discovery, and **Custom**), **Youdao AI Cloud v3**, **Baidu Translate**, and **DeepL API** (Free `:fx` & Pro auto-routing) for both single-text and single-call batch overlay translation. Built on Windows native **`WinHTTP`** + **`BCrypt`** (HTTPS enforced for all remote hosts; HTTP restricted strictly to local loopback bypassing system proxies; zero `Qt6Network.dll` or new bundled DLLs).
  - **Windows DPAPI Secret Encryption**: API keys and secrets configured in Settings are encrypted via native Windows **DPAPI** (`CRYPT32.dll`, current-user scope) as `"dpapi:v1:<base64>"` before writing to portable `<exe_dir>/config/settings.ini` — plaintext secrets are never written to disk or logs.
- **Scrolling Capture (`Ctrl+L`, Beta)**:
  - *Beta feature*: Capture tall webpages, documents, chat logs, and code files vertically via **`Ctrl+L`** or the toolbar Scroll Capture icon with a pure C++20 sticky-header, sticky-footer, and scrollbar-resistant vertical stitcher (zero OpenCV, up to `20,000 px` height cap).
  - Features **zero-cursor-hijack auto-scrolling** (posts `WM_MOUSEWHEEL` directly to the target window without ever moving or seizing the user's mouse cursor, keeping the HUD's **Pause / Finish / Cancel** buttons freely accessible at all times), click-through external borders & capture-excluded floating HUD with live downsampled preview, automatic non-admin UIPI / unsupported-window fallback to **Manual Scroll Mode**, and a lightweight preview dialog exporting to **Copy**, **Copy as File**, **Save As**, **Pin**, or **OCR**.
- **Non-Destructive Vector Annotations, Freehand Brush, Smart Hybrid Vector Eraser, Wheel Sizing, Post-Draw Editing & Undo/Redo**:
  - **Box** (hollow rectangle), **Arrow / Plain Line** (single compact light dropdown for `Solid Arrow`, `Dashed Arrow`, `Solid Line`, and `Dashed Line`), **Freehand Brush** (smooth anti-aliased quadratic-Bézier strokes with point decimation and single-click dots), **Text** (resizable, auto-expanding inline text box with 8 handles, zero silent vertical scroll-off, CJK IME support, fixed-light **Bold / Italic / Underline / Strikethrough** format dropdown, and **Font Size** preset dropdown + custom `8–144 px` numeric input), **Mosaic** (lazy offscreen pixelation cache supporting both Brush and Rectangle modes), and **Smart Hybrid Vector Eraser** (capsule-sweep partial vector splitting of Brush and Mosaic Brush strokes in-place at original Z-order with zero pixel-mask buffers, hollow-interior-safe border-only erase for Box, whole-object removal with live dashed hover highlight for Arrow / Line, Text, and Mosaic Rect, live dual-contrast circular cursor ring, and single-gesture Undo/Redo).
  - **Custom HSV Color Palette & Recent Colors**: Open the non-focus-stealing (`WS_EX_NOACTIVATE`, CJK IME safe) fixed-light color palette directly from the annotation style bar — featuring a cached 2D Saturation × Value square, horizontal Hue spectrum bar, clickable `#RRGGBB` / `#RGB` Hex input editor, integrated screen **Eyedropper**, up to **6** persisted recent custom colors in `settings.ini`, and single-Undo drag coalescing for live restyling.
  - **Mouse-Wheel Real-Time Thickness & Size Adjustment**: Scroll the mouse wheel during capture to adjust **Stroke Width** (`1–24 px`) for Box / Arrow / Line / Brush, **Mosaic Brush Width** (`8–64 px`) or **Block Size** (`4–36 px`), **Eraser Size** (`8–64 px`), and **Font Size** (`8–144 px`) for Text — updating the style bar's live `N px` readout, displaying a crisp transient on-canvas diameter/size indicator (or live Eraser ring) near the cursor, coalescing consecutive wheel edits on a selected annotation into one Undo step, and persisting cleanly in `settings.ini`.
  - **Interactive Post-Draw Editing** for committed **Box**, **Arrow / Line**, **Brush**, and **Text** annotations: click to select, drag to move, resize via 8 Box handles, 2 Arrow/Line endpoint handles, or Left/Right Text wrap-width handles (with live word-wrap reflow), double-click Text for zero-jump inline re-editing, restyle live (including color, wheel/preset thickness, Arrow/Line presets, Text formatting, and custom font sizes) from the style bar, and remove with `Delete` / `Backspace`.
  - Command-pattern **Undo / Redo** (`Ctrl+Z` / `Ctrl+Y`) across draw, move, resize, re-edit, restyle, and delete operations with 100% WYSIWYG parity between preview, clipboard, copied files, saved files, and pinned windows.
- **Pin to Screen**:
  - Pin directly from a capture (`Ctrl+T`), from Scrolling Capture preview, or from the Windows clipboard (`F3`, preserving PNG alpha transparency).
  - Always-on-top (`WS_EX_TOPMOST`) without cluttering the taskbar or `Alt+Tab` (`WS_EX_TOOLWINDOW`), smooth monotonic mixed-DPI cross-monitor dragging, mouse-wheel zoom (`< 100%` smooth anti-aliased, `100%` crisp 1:1 physical pixels, `> 100%` pixel-crisp nearest-neighbor), `Ctrl + Mouse Wheel` opacity control, `Ctrl+O` offline OCR (positioned beside the pin), `Ctrl+Shift+C` Copy as File, and `Shift+F3` Show/Hide All Pins.
- **Bilingual UI (English & Simplified Chinese) & First-Run User Guide**:
  - Defaults to `Auto` (automatically follows Windows UI display language) and switches live between **English** and **简体中文** in `Settings...` (or directly on Page 1 of the User Guide) without restarting.
  - **First-Run User Guide**: Compact 5-page bilingual interactive walkthrough shown once on first launch, featuring custom `QPainter` illustrations, an inline live language selector, and live display of your configured shortcuts. Skippable anytime, reopenable from the System Tray and `About`, and holds `0 KB` idle memory once closed.
- **Check for Updates & Non-Admin Portable Self-Update**:
  - Check for new releases manually from the System Tray (`Check for Updates...`), `Settings...` (`Check Now`), or `About`, plus an **Automatically check for updates on startup** toggle in `Settings...` (ON by default; runs a delayed non-blocking background check ~5 s after launch and remains completely silent when offline, up-to-date, or skipped).
  - Uses Windows built-in **`WinHTTP`** (HTTPS-only, strict official GitHub host allowlist, respects system/corporate proxies) and **`BCrypt`** `SHA256SUMS.txt` verification with in-process **`miniz`** (`MIT`) extraction — zero `Qt6Network.dll`, zero OpenSSL, zero shell scripts, and zero UAC prompts. Performs safe non-admin in-place file replacement with atomic backup-and-rollback while preserving `<exe_dir>/config/` and any unrelated files in the folder (offering a direct **Open Release Page** fallback when `<exe_dir>` is read-only).
- **New Geometric Origami "A" Brand Icon**:
  - Crisp, unified multi-resolution vector brand icon across File Explorer, Taskbar, System Tray (Light & Dark Mode), `About`, and all dialogs.
- **Two-Tab Settings Dialog (`General & Hotkeys` / `Translation`), Customizable Shortcuts & Optional Non-Admin Startup**:
  - Compact two-tab `Settings...` dialog separating **General & Hotkeys** (global hotkeys, in-capture shortcuts, UI language, capture delay, startup, updates, portable config) from **Translation** (provider & preset selection, masked DPAPI-protected credentials with Show/Hide toggles, `/models` discovery, and async **Test Connection**), preserving independent credentials across providers.
  - Live rebinding without restarting for both **Global Hotkeys** (`F1`–`F24`, `PrintScreen`, `Delete`, modifier combos) and **In-Capture History Shortcuts** (never globally hijacked), with explicit click-to-record fields (opening Settings or switching tabs never disables global hotkeys) and automatic conflict detection & rollback.
  - **Optional Non-Admin Launch at Startup**: Opt-in per-user `HKCU\...\Run` toggle in `Settings...` (OFF by default; zero admin/UAC required and zero Registry writes unless explicitly enabled).
- **Zero-Install Portable**: Unzip anywhere and run (~30–35 MB ZIP, 100% offline, zero admin privileges required) — bundles audited Qt 6.12.1 DLLs, App-Local MSVC CRT DLLs, dynamically loaded `onnxruntime.dll` (`MIT`), and offline PP-OCRv4 mobile OCR models (`Apache-2.0`) locally so no Visual C++ Redistributable, internet access, or installer is needed. Settings are stored at `<exe_dir>/config/settings.ini` (with an automatic, user-notified fallback to `%LOCALAPPDATA%\Aidiediepaste\config\settings.ini` when run from a read-only folder).

---

## Download & Portable Usage

1. Download the latest `Aidiediepaste-<version>-win64-portable.zip` and `SHA256SUMS.txt` from [GitHub Releases](https://github.com/happyJonychen/Aidiediepaste-win/releases/latest).
2. *(Optional)* Verify the archive checksum in PowerShell:
   ```powershell
   Get-FileHash .\Aidiediepaste-*-win64-portable.zip -Algorithm SHA256
   Get-Content .\SHA256SUMS.txt
   ```
3. Extract the ZIP to any folder (or USB drive) and run `Aidiediepaste.exe`.
4. Aidiediepaste starts into the **Windows System Tray** (showing the 5-page **User Guide** once on first run). **Left-click** the tray icon to capture immediately, **hover** over it to see your live Capture & Pin hotkeys, or **right-click** for Capture, Delayed Capture, Color Picker, Pin from Clipboard, Show/Hide/Close All Pins, Settings, User Guide, Check for Updates, and About.

> **Note on Windows SmartScreen & Windows 11 Smart App Control**: Open-source release binaries are built transparently via GitHub Actions, but are currently **unsigned** (no code-signing certificate yet).
> - **Windows Defender SmartScreen** (*"Windows protected your PC"*): Verify the download against `SHA256SUMS.txt` (or build from source below), then click **More info → Run anyway**.
> - **Windows 11 Smart App Control** (*"Smart App Control blocked an app that may be unsafe"*): On Windows 11 systems with Smart App Control enabled, unsigned executables without established cloud reputation are blocked without a *"Run anyway"* option. Until signed releases are available, running unsigned builds requires disabling Smart App Control under **Windows Security → App & browser control → Smart App Control settings** (verify `SHA256SUMS.txt` or review the source code first).

---

## Default Hotkeys

### Global Shortcuts (customizable in Tray → `Settings...`)

| Action | Default Hotkey | Notes |
| :--- | :--- | :--- |
| **Capture Screen** | `F1` | Falls back non-destructively to `Ctrl+Shift+A` at runtime if `F1` is already claimed by another app |
| **Delayed Capture** | *(Unbound by default)* | Optional global hotkey using the configured `1–30 s` default delay (`3 s` default); also triggerable anytime from Tray → **Delayed Capture** (`3 s` / `5 s` / `10 s`) |
| **Pin from Clipboard** | `F3` | Pins image data from the clipboard (PNG alpha preserved) centered on the cursor's monitor |
| **Show / Hide All Pins** | `Shift+F3` | Toggles visibility of all floating pins without closing them |

### In-Capture & Pin Window Shortcuts

| Context | Shortcut / Input | Action |
| :--- | :--- | :--- |
| System Tray | Left-click / Hover | Start screen capture immediately / View live Capture & Pin hotkeys in tooltip |
| Capture (Selecting) | Hover + Click / Press & Drag | Auto-detect and lock hovered sub-element or window / Override with freeform region |
| Capture (Selecting) | `Tab` | Cycle detected sub-element / ancestor container / window hierarchy |
| Capture (Selecting) / Color Picker | `Shift` / `C` | Toggle magnifier color format (`HEX` ↔ `RGB`) / Copy pixel color to clipboard and exit |
| Color Picker (Tray) / Eyedropper | Left-click / Right-click or `Esc` | Copy pixel color (Tray) or pick into annotation (Eyedropper) / Cancel |
| Capture | `,` / `.` *(customizable in Settings)* | Previous / Next capture history entry (in-capture only, with full selection & annotation re-editing) |
| Capture | `Enter` / `Ctrl+C` / Double-click empty area | Copy selection to clipboard and end capture |
| Capture | `Ctrl+Shift+C` | Copy selection as PNG file (`CF_HDROP`) for File Explorer or file-accepting apps |
| Capture | `Ctrl+O` | Recognize text offline (PP-OCRv4) in a non-closing external side panel with Sidebar (Form A) & In-Image **Overlay** (Form B) translation |
| Capture | `Ctrl+L` | Start **Scrolling Capture** *(Beta)* on the selected region |
| Capture | `Ctrl+S` | Save selection as PNG or JPEG |
| Capture | `Ctrl+T` | Pin selection directly onto the screen |
| Capture | `Ctrl+Z` / `Ctrl+Y` (`Ctrl+Shift+Z`) | Undo / Redo annotation (single-step restore for Eraser gestures) |
| Capture (Annotation) | Mouse Wheel | Adjust Box / Arrow / Brush thickness (`1–24 px`), Mosaic width/block size, Eraser size (`8–64 px`), or Text font size (`8–144 px`) live |
| Capture (Annotation) | Click / Drag handles / `Delete` or `Backspace` | Select & move / Resize Box, Arrow/Line endpoints, or Text wrap width / Delete selected annotation |
| Capture (Text) | Double-click Text / `Enter` / `Ctrl+Enter` / `Esc` | Re-edit inline / Newline (auto-expands) / Commit text / Cancel text edit only |
| Capture | Right-click / `Esc` | Progressive back-out (OCR panel / edit / text → deselect → tool → clear selection → cancel) |
| Scrolling Capture *(Beta)* | `Enter` or `Space` / `Esc` | Finish & open preview / Cancel scrolling capture |
| Pin Window | Mouse Wheel / `Ctrl + Wheel` | Zoom (`10%–800%`) / Adjust opacity (`15%–100%`) |
| Pin Window | `Ctrl+C` / `Ctrl+Shift+C` / `Ctrl+O` / `Ctrl+S` | Copy pinned image / Copy as PNG file (`CF_HDROP`) / Recognize text (offline OCR) / Save As PNG or JPEG |
| Pin Window | Double-click / `Esc` | Close pinned window |

---

## Build from Source (Windows x64)

### Prerequisites
- Windows 10 (1903+) or Windows 11 (x64)
- Visual Studio 2022 or 2026 (Desktop development with C++ x64 toolset)
- **Qt 6.12.1** dynamic MSVC kit (`win64_msvc2022_64`, `Qt6Core`, `Qt6Gui`, `Qt6Widgets`)
- CMake 3.24+ and Ninja

### Configure, Build, Test & Package

Run from an **x64 Native Tools Command Prompt for VS** (or after calling `vcvarsall.bat x64`):

```powershell
# 1. Fetch and SHA-256 verify offline RapidOCR runtime & PP-OCRv4 models into third_party/ocr-cache/
powershell -ExecutionPolicy Bypass -File .\scripts\fetch-ocr-assets.ps1

# 2. Configure & build Release (with /W4 warnings enforced as errors)
cmake --preset windows-x64-release `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.12.1\msvc2022_64" `
  -DAIDIEDIEPASTE_WARNINGS_AS_ERRORS=ON `
  -DAIDIEDIEPASTE_REQUIRE_RAPIDOCR=ON
cmake --build --preset windows-x64-release

# 3. Run all unit & offline OCR E2E tests
ctest --preset windows-x64-release --output-on-failure

# 4. Build portable ZIP + SHA256SUMS.txt (bundles 13 audited binaries + 2 PP-OCRv4 ONNX models)
powershell -ExecutionPolicy Bypass -File .\scripts\package-portable.ps1 `
  -BuildDir build\windows-x64-release `
  -QtDir "C:\Qt\6.12.1\msvc2022_64"
```

The staged folder, portable archive `Aidiediepaste-<version>-win64-portable.zip`, and `SHA256SUMS.txt` are created under `dist/`.

---

## Licensing

- **Aidiediepaste** source code is licensed under the **Apache License, Version 2.0** — see [LICENSE](LICENSE).
- **Qt 6.12.1** (`Qt6Core.dll`, `Qt6Gui.dll`, `Qt6Widgets.dll`, `platforms/qwindows.dll`, `styles/qmodernwindowsstyle.dll`, `imageformats/qjpeg.dll`) is dynamically linked under **LGPL-3.0-only** with zero anti-relinking or DRM restrictions; users may replace the shipped Qt DLLs with interface-compatible modified builds. Corresponding unmodified Qt 6.12.1 source is publicly available from [download.qt.io/official_releases/qt/6.12/6.12.1/](https://download.qt.io/official_releases/qt/6.12/6.12.1/).
- **Microsoft Visual C++ Redistributable Runtime** (`msvcp140.dll`, `msvcp140_1.dll`, `msvcp140_2.dll`, `vcruntime140.dll`, `vcruntime140_1.dll`) is redistributed unmodified app-locally under the Microsoft Visual Studio License Terms (`REDIST.TXT`).
- **ONNX Runtime 1.20.1** (`onnxruntime.dll`, from official Microsoft NuGet `Microsoft.ML.OnnxRuntime`) is dynamically loaded at runtime under the **MIT License** — see [third_party_licenses/ONNXRUNTIME-MIT.txt](third_party_licenses/ONNXRUNTIME-MIT.txt).
- **PaddleOCR PP-OCRv4 Mobile / RapidOCR ONNX Models** (`ocr/ch_PP-OCRv4_det_infer.onnx`, `ocr/ch_PP-OCRv4_rec_infer.onnx`) are bundled under the **Apache License, Version 2.0** — see [third_party_licenses/PADDLEOCR-RAPIDOCR-APACHE-2.0.txt](third_party_licenses/PADDLEOCR-RAPIDOCR-APACHE-2.0.txt).
- **miniz 3.0.2** is statically compiled into `Aidiediepaste.exe` under the **MIT License** for Zip-Slip-guarded in-process update extraction (adding zero runtime DLLs; total shipped portable binaries remain strictly **13** plus **2** `ocr/*.onnx` models) — see [third_party_licenses/miniz-LICENSE.txt](third_party_licenses/miniz-LICENSE.txt).
- Full third-party notices and license texts are included in [third_party_licenses/](third_party_licenses/) and audited in [docs/licensing-audit-qt-6.12.1.md](docs/licensing-audit-qt-6.12.1.md).
