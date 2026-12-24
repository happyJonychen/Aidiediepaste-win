---
trigger: model_decision
description: "Apply when implementing or debugging Windows native platform code: screen capture, multi-monitor mixed-DPI coordinates, HDR validation, DWM window bounds, global hotkeys, dual-format clipboard, or pin window styles."
---

# Windows Platform Implementation Rules

All Win32, DXGI, WGC, and DWM headers and calls MUST remain isolated inside `src/platform/` behind clean C++ interfaces.

## 1. Per-Monitor DPI Awareness v2 & Multi-Monitor Coordinates
- Embed a Windows application manifest declaring `PerMonitorV2` DPI awareness.
- **One Overlay per Physical Monitor**: Prefer creating one borderless overlay window per physical monitor coordinated by a shared selection controller in `src/core/`, rather than stretching a single giant widget across a mixed-DPI virtual desktop (e.g., 4K 150% + 1080p 100%).
- **Coordinate Safety**:
  - Never assume `(0, 0)` is the top-left of the virtual desktop (monitors placed left or above primary have negative coordinates).
  - Explicitly distinguish physical pixel coordinates from logical DIP coordinates in types and variable names.

## 2. Screen Capture Backend & HDR (Verify Before Adding Complexity)
- **Single Verified Primary Backend First**: Implement one clean primary capture backend behind `IScreenCapturer` (candidate technologies: DXGI Desktop Duplication, Windows.Graphics.Capture, or GDI `BitBlt` for initial bring-up) and verify latency, correctness, and stability on target Windows 10/11 hardware before expanding scope.
- **No Speculative Fallback Stacking**: Do **NOT** blindly pile multiple capture backends or automatic fallback chains just to satisfy a checklist. Add a secondary fallback (e.g., for RDP or specific GPU/driver failures) only after validating the primary backend and reproducing/testing the fallback path on real environments.
- **Validate HDR Before Writing Conversion Code**: Keep pixel-format interfaces clean enough to accommodate HDR later, but do **NOT** hardcode unverified HDR-to-SDR tone-mapping formulas or DisplayConfig APIs without testing on real HDR-enabled Windows hardware first. Verify whether target HDR setups actually exhibit washed-out/overexposed captures before deciding whether and how to implement conversion.

## 3. Two-Tier Window & Sub-Element Auto-Detection (`IWindowDetector`)
- **Tier 1 (Instant DWM Top-Level Snapshot)**:
  - Use `DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, ...)` (falling back to `GetWindowRect` only if DWM fails) to exclude invisible Windows 10/11 drop-shadow margins.
  - Snapshot visible top-level windows **once at capture entry** in Z-order (topmost first) into physical pixel coordinates, filtering out invisible (`!IsWindowVisible`), minimized (`IsIconic`), cloaked UWP/virtual-desktop (`DWMWA_CLOAKED != 0`), transparent/zero-alpha helper windows, zero-area windows, desktop shell containers (`Progman`/`WorkerW`), and Aidiediepaste's own capture overlays/toolbars; clamp/clip bounds to the monitor / virtual desktop.
  - Perform hover hit-testing purely in memory against the snapshot—**never** poll Win32 `EnumWindows`/`WindowFromPoint` or invoke synchronous UI Automation on the GUI thread inside `mouseMoveEvent`.
- **Tier 2 (Bounded Off-GUI-Thread UI Automation Sub-Elements)**:
  - Sub-element detection (using Windows `IUIAutomation`) MUST run on a dedicated background worker thread (never blocking `WM_HOTKEY -> firstPaint` or `mouseMoveEvent`), targeting the pre-snapped `HWND` (`ElementFromHandle`) with strict depth, node-count, and time budgets, per-window session caching, and immediate cancellation on selection lock or session end.
  - Gracefully fall back to the Tier 1 DWM top-level rect whenever UIPI (`ACCESS_DENIED` on elevated windows) or a slow target prevents sub-element inspection.

## 4. Always-On-Top Pin Windows
- Apply `WS_EX_TOPMOST | WS_EX_TOOLWINDOW` so pinned windows float reliably above standard windows without appearing in the taskbar or `Alt+Tab` switcher.
- **Mixed-DPI Drag Stability**: Never recompute `scale_` from `QWidget::size()` or let `WM_DPICHANGED` oscillate window size across monitor seams. Compute logical size strictly from `(imagePhysicalSize * scale_) / targetDpr`, anchoring drag position using physical cursor coordinates (`GetCursorPos`) and cursor-owned screen DPR with clean seam stability.

## 5. Global Hotkeys
- Register system-wide shortcuts cleanly (e.g., `RegisterHotKey` / `UnregisterHotKey` via native event filter).
- Detect registration conflicts with clear user feedback, support live re-registration without restarting the app, and guarantee unregistration on exit.
- Only suspend global hotkeys while a Settings hotkey input field is actively recording—never disable global hotkeys merely because the Settings dialog is open.

## 6. Clipboard Export (Dual-Format Image & File Drop)
- **Copy Image**: Write **both** registered `"PNG"` format (preserves alpha transparency for modern apps) and standard `CF_DIBV5` / `CF_DIB` fallback (compatibility with legacy Win32 apps).
- **Copy Image as File**: Encode the PNG off the GUI thread to an ephemeral file in `%TEMP%\Aidiediepaste\clipboard\` (with automatic cleanup of stale temp files), then publish `CF_HDROP` (`DROPFILES` UTF-16) + `Preferred DropEffect` (`DROPEFFECT_COPY`) so users can paste directly into File Explorer or file-accepting apps.

## 7. Optional Launch at Startup (`IStartupManager`)
- Strictly **opt-in** (OFF by default; zero Registry writes unless the user explicitly enables it).
- Use per-user, non-admin `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` only (never `HKLM`, never Task Scheduler admin tasks, never UAC elevation).
- Delete the value cleanly when disabled, quote the executable path safely, and detect when a portable folder has been moved to a different path.

## 8. Non-Administrator (Standard User) Execution Discipline
- Every feature MUST work cleanly under a standard, non-administrator Windows user account with `<requestedExecutionLevel level="asInvoker" uiAccess="false"/>` in the manifest—never require UAC elevation or administrator privileges.
- Never write to `HKLM`, `Program Files`, `%SystemRoot%`, or other admin-protected paths; confine temporary/fallback data to user-writable locations (`%TEMP%`, `%LOCALAPPDATA%`, or writable `<exe_dir>/config/`).
- Treat Win32/COM/UIA `ERROR_ACCESS_DENIED` / `E_ACCESSDENIED` errors from elevated (Admin) target windows under UIPI as normal runtime conditions with clean fallback, never crashes or error-dialog spam.

## 9. Offline OCR (`IOcrService` — RapidOCR PP-OCRv4 + ONNX Runtime Primary, `Windows.Media.Ocr` Fallback)
- **Primary Backend (`RapidOcrService`)**: Use dynamic `LoadLibraryW("onnxruntime.dll")` + ONNX Runtime C API (`MIT`, fetched from official Microsoft NuGet `Microsoft.ML.OnnxRuntime` with SHA-256 pinning) running PP-OCRv4 mobile ONNX models (`ocr/ch_PP-OCRv4_det_infer.onnx` and `ocr/ch_PP-OCRv4_rec_infer.onnx`, `Apache-2.0`) with pure C++20 DBNet/CTC pre/post-processing (**zero OpenCV DLLs**).
- **Automatic Fallback (`WinOcrService`)**: Retain Windows built-in `Windows.Media.Ocr` (`<windows.media.ocr.h>`, `runtimeobject`) as an automatic fallback whenever `onnxruntime.dll` or `ocr/*.onnx` models are unavailable (e.g., stripped builds), ensuring `Aidiediepaste.exe` always starts cleanly.
- **Zero Startup & Idle Memory Impact**: Load `onnxruntime.dll` and `OrtSession`s lazily on a dedicated background worker thread only on OCR invocation; release `OrtSession`s cleanly after OCR closes/idles so idle tray Private Working Set rebounds within the `≤ 35 MB` gate.
- **Licensing & Packaging Compliance**: Include ONNX Runtime (`MIT`) and PaddleOCR/RapidOCR (`Apache-2.0`) notices in `THIRD_PARTY_LICENSES/`, and verify `onnxruntime.dll` via `dumpbin /dependents` PE closure in CI and `scripts/package-portable.ps1`.

## 10. In-App Update Check & Portable Self-Update (`IUpdateService`)
- **Native Windows HTTP & Crypto (Zero `Qt6Network.dll` / OpenSSL)**: Use built-in Win32 `WinHTTP` (`<winhttp.h>`, `winhttp.lib`, `WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY` to respect system/corporate proxies, strictly HTTPS) and Windows CNG `BCrypt` (`bcrypt.lib`) for SHA-256 verification against the release's `SHA256SUMS.txt`—keeping all networking off the GUI thread and adding zero new shipped DLLs.
- **Non-Blocking Startup Check**: When startup auto-check is enabled, delay the check (e.g., ~5 seconds after launch) on a background worker with bounded timeouts and remain completely silent on offline/network errors (zero cold-startup impact).
- **Safe Non-Admin In-Place Replacement (Zero `cmd.exe` / `powershell.exe`)**:
  - Extract verified release ZIPs in-process with strict Zip-Slip path validation (e.g., `miniz` MIT, recorded in `THIRD_PARTY_LICENSES/`) into `%TEMP%\Aidiediepaste\update\`.
  - Check `<exe_dir>` writability before applying: if read-only, never request UAC—clearly notify the user and offer "Open Release Page" / "Save ZIP" fallback.
  - Perform file replacement via the newly staged `Aidiediepaste.exe --apply-update` process (never spawning `.bat`/`.cmd`/`.ps1` scripts), waiting for the old PID to exit, preserving `<exe_dir>/config/` untouched, applying atomic backup-and-rollback if any file copy fails, and cleaning temporary staging directories on relaunch.

## 11. BYOK / Local Sidebar Translation & DPAPI Secret Storage (`ITranslationService`)
- **Native Windows HTTP & Crypto (Zero New DLLs)**: Reuse Win32 `WinHTTP` (`winhttp.lib`, automatic system/corporate proxy, background worker thread, cooperative cancellation) and `BCrypt` (`bcrypt.lib` for Youdao SHA-256 and Baidu MD5 request signing) — zero `Qt6Network.dll`, zero OpenSSL, zero unauthorized scraping of web translation endpoints.
- **Transport Security**: Enforce `https://` for all remote endpoints; allow plaintext `http://` **strictly** for local loopback addresses (`127.0.0.1`, `localhost`, `[::1]`) to support local Ollama / LM Studio servers without leaking cloud API keys.
- **DPAPI Portable Secret Protection**: Encrypt user-provided API keys and app secrets via Windows native `DPAPI` (`CryptProtectData` / `CryptUnprotectData`, `crypt32.lib`, `CRYPTPROTECT_UI_FORBIDDEN`, current-user scope) before storing encoded values in portable `config/settings.ini` — zero Registry writes, non-admin compatible, safe if the portable folder is copied to another machine (fails decryption gracefully as empty), and plaintext secrets are never written to disk or logs.
