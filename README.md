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
  - **Two-Tier Window & Sub-Element Auto-Detection**: Instant DWM (`DWMWA_EXTENDED_FRAME_BOUNDS`) top-level window snapping at capture entry paired with bounded background UI Automation (`IUIAutomation`) sub-element detection (Chrome/Edge, VS Code, File Explorer, Windows Settings, Taskbar), `Tab` to cycle upward through ancestor containers/windows, bare-desktop monitor fallback, and graceful non-admin UIPI fallback on elevated windows — single-click to lock, or press and drag to override with a freeform region.
  - **Capture History (`,` / `.`, customizable in Settings)**: Browse recent completed captures during an active capture session and continue editing their selection and vector annotations (disk-backed ephemeral `%TEMP%` cache, automatically cleaned on exit, keeping idle RAM `≤ 35 MB`). Rebind or clear Previous/Next history shortcuts under **Capture Shortcuts (In-Capture Only)** in `Settings...` without registering them system-wide.
  - **Copy Image as File (`Ctrl+Shift+C`)**: Stage a PNG into `%TEMP%` off the GUI thread and copy via `CF_HDROP` so screenshots (and pinned images) paste directly into File Explorer folders or file-accepting apps.
  - **Theme-Independent Light Icon-Only Toolbar**: Crisp fixed-light floating capture toolbar and style sub-bar with custom vector icons and localized hover tooltips (action + shortcut), remaining high-contrast and consistent across both Windows Light Mode and Dark Mode.
- **Offline Text Recognition / OCR (Beta)**:
  - Extract text offline via **`Ctrl+O`** or the toolbar OCR icon during capture (and via `Ctrl+O` or right-click on any pinned image), powered by built-in `Windows.Media.Ocr` with **0 MB** extra bundle size, CJK-aware line joining, and an editable result dialog with live Windows OCR language switching.
  - *Beta note*: Recognition currently relies on Windows' built-in OCR engine and accuracy is still limited on complex backgrounds, small or low-contrast text, and stylized fonts.
- **Non-Destructive Vector Annotations, Post-Draw Editing & Undo/Redo**:
  - **Box** (hollow rectangle), **Arrow / Plain Line** (single compact light dropdown for `Solid Arrow`, `Dashed Arrow`, `Solid Line`, and `Dashed Line`), **Text** (multiline inline editor with CJK IME support), and **Mosaic** (lazy offscreen pixelation cache supporting both Brush and Rectangle modes).
  - **Interactive Post-Draw Editing** for committed **Box**, **Arrow / Line**, and **Text** annotations: click to select, drag to move, resize via 8 Box handles or 2 Arrow/Line endpoint handles, double-click Text to re-edit inline, restyle live (including switching Arrow/Line presets) from the style bar, and remove with `Delete` / `Backspace`.
  - Command-pattern **Undo / Redo** (`Ctrl+Z` / `Ctrl+Y`) across draw, move, resize, re-edit, restyle, and delete operations with 100% WYSIWYG parity between preview, clipboard, copied files, saved files, and pinned windows.
- **Pin to Screen**:
  - Pin directly from a capture (`Ctrl+T`) or from the Windows clipboard (`F3`, preserving PNG alpha transparency).
  - Always-on-top (`WS_EX_TOPMOST`) without cluttering the taskbar or `Alt+Tab` (`WS_EX_TOOLWINDOW`), smooth mixed-DPI dragging, mouse-wheel zoom (`< 100%` smooth anti-aliased, `100%` crisp 1:1 physical pixels, `> 100%` pixel-crisp nearest-neighbor), `Ctrl + Mouse Wheel` opacity control, `Ctrl+O` offline OCR (Beta), `Ctrl+Shift+C` Copy as File, and `Shift+F3` Show/Hide All Pins.
- **Bilingual UI (English & Simplified Chinese)**:
  - Defaults to `Auto` (automatically follows Windows UI display language) and switches live between **English** and **简体中文** in `Settings...` without restarting.
- **New Geometric Origami "A" Brand Icon**:
  - Crisp, unified multi-resolution vector brand icon across File Explorer, Taskbar, System Tray (Light & Dark Mode), `About`, and all dialogs.
- **Customizable Shortcuts & Optional Non-Admin Startup**:
  - Live rebinding in `Settings...` without restarting for both **Global Hotkeys** (`F1`–`F24`, `PrintScreen`, `Delete`, modifier combos) and **In-Capture History Shortcuts** (never globally hijacked), with explicit click-to-record fields (opening Settings never disables global hotkeys) and automatic conflict detection & rollback.
  - **Optional Non-Admin Launch at Startup**: Opt-in per-user `HKCU\...\Run` toggle in `Settings...` (OFF by default; zero admin/UAC required and zero Registry writes unless explicitly enabled).
- **Zero-Install Portable**: Unzip anywhere and run — bundles audited Qt 6.12.1 DLLs and App-Local MSVC CRT DLLs so no Visual C++ Redistributable or admin privileges are needed. Settings are stored at `<exe_dir>/config/settings.ini` (with an automatic, user-notified fallback to `%LOCALAPPDATA%\Aidiediepaste\config\settings.ini` when run from a read-only folder).

---

## Download & Portable Usage

1. Download the latest `Aidiediepaste-<version>-win64-portable.zip` and `SHA256SUMS.txt` from [GitHub Releases](https://github.com/happyJonychen/Aidiediepaste-win/releases/latest).
2. *(Optional)* Verify the archive checksum in PowerShell:
   ```powershell
   Get-FileHash .\Aidiediepaste-*-win64-portable.zip -Algorithm SHA256
   Get-Content .\SHA256SUMS.txt
   ```
3. Extract the ZIP to any folder (or USB drive) and run `Aidiediepaste.exe`.
4. Aidiediepaste starts silently into the **Windows System Tray**. Right-click the tray icon for Capture, Pin from Clipboard, Show/Hide/Close All Pins, Settings, and About.

> **Note on Windows SmartScreen & Windows 11 Smart App Control**: Open-source release binaries are built transparently via GitHub Actions, but are currently **unsigned** (no code-signing certificate yet).
> - **Windows Defender SmartScreen** (*"Windows protected your PC"*): Verify the download against `SHA256SUMS.txt` (or build from source below), then click **More info → Run anyway**.
> - **Windows 11 Smart App Control** (*"Smart App Control blocked an app that may be unsafe"*): On Windows 11 systems with Smart App Control enabled, unsigned executables without established cloud reputation are blocked without a *"Run anyway"* option. Until signed releases are available, running unsigned builds requires disabling Smart App Control under **Windows Security → App & browser control → Smart App Control settings** (verify `SHA256SUMS.txt` or review the source code first).

---

## Default Hotkeys

### Global Shortcuts (customizable in Tray → `Settings...`)

| Action | Default Hotkey | Notes |
| :--- | :--- | :--- |
| **Capture Screen** | `F1` | Falls back non-destructively to `Ctrl+Shift+A` at runtime if `F1` is already claimed by another app |
| **Pin from Clipboard** | `F3` | Pins image data from the clipboard (PNG alpha preserved) centered on the cursor's monitor |
| **Show / Hide All Pins** | `Shift+F3` | Toggles visibility of all floating pins without closing them |

### In-Capture & Pin Window Shortcuts

| Context | Shortcut / Input | Action |
| :--- | :--- | :--- |
| Capture (Selecting) | Hover + Click / Press & Drag | Auto-detect and lock hovered sub-element or window / Override with freeform region |
| Capture (Selecting) | `Tab` | Cycle detected sub-element / ancestor container / window hierarchy |
| Capture | `,` / `.` *(customizable in Settings)* | Previous / Next capture history entry (in-capture only, with full selection & annotation re-editing) |
| Capture | `Enter` / `Ctrl+C` / Double-click empty area | Copy selection to clipboard and end capture |
| Capture | `Ctrl+Shift+C` | Copy selection as PNG file (`CF_HDROP`) for File Explorer or file-accepting apps |
| Capture | `Ctrl+O` | Recognize text offline / OCR *(Beta)* from the selected region |
| Capture | `Ctrl+S` | Save selection as PNG or JPEG |
| Capture | `Ctrl+T` | Pin selection directly onto the screen |
| Capture | `Ctrl+Z` / `Ctrl+Y` (`Ctrl+Shift+Z`) | Undo / Redo annotation |
| Capture (Annotation) | Click / Drag handles / `Delete` or `Backspace` | Select & move / Resize Box or Arrow/Line endpoints / Delete selected annotation |
| Capture (Text) | Double-click Text / `Enter` / `Ctrl+Enter` / `Esc` | Re-edit inline / Newline / Commit text / Cancel text edit only |
| Capture | Right-click / `Esc` | Progressive back-out (edit/text → deselect → tool → clear selection → cancel) |
| Pin Window | Mouse Wheel / `Ctrl + Wheel` | Zoom (`10%–800%`) / Adjust opacity (`15%–100%`) |
| Pin Window | `Ctrl+C` / `Ctrl+Shift+C` / `Ctrl+O` / `Ctrl+S` | Copy pinned image / Copy as PNG file (`CF_HDROP`) / Recognize text (OCR — Beta) / Save As PNG or JPEG |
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
# 1. Configure & build Release (with /W4 warnings enforced as errors)
cmake --preset windows-x64-release `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.12.1\msvc2022_64" `
  -DAIDIEDIEPASTE_WARNINGS_AS_ERRORS=ON
cmake --build --preset windows-x64-release

# 2. Run all unit tests
ctest --preset windows-x64-release --output-on-failure

# 3. Build portable ZIP + SHA256SUMS.txt (bundles audited Qt DLLs + App-Local MSVC CRT)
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
- Full third-party notices and license texts are included in [third_party_licenses/](third_party_licenses/) and audited in [docs/licensing-audit-qt-6.12.1.md](docs/licensing-audit-qt-6.12.1.md).
