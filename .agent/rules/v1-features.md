---
trigger: model_decision
description: "Apply when designing, implementing, or reviewing Aidiediepaste V1 user features: screen capture flow, box/arrow/text/mosaic annotations, pin windows, or customizable hotkey settings."
---

# Aidiediepaste V1 Feature Specifications

Build V1 features cleanly and completely while strictly preventing scope creep.

## 1. Screen Capture Flow
- Triggered by a customizable global hotkey; immediately freezes the display(s) and dims unselected regions.
- **Smart Window & Sub-Element Auto-Detection**: On capture entry (before a selection is locked), immediately highlight the top-level desktop window under the cursor (Snipaste-style) and asynchronously refine to bounded UI sub-elements when available: single-click locks the suggested region, while dragging overrides it with a freeform selection rectangle.
- **Capture History Navigation (Customizable In-Capture Shortcuts, default `,` / `.`)**: During an active capture session (when not typing in `InlineTextEditor`), allow stepping backward/forward through recent completed captures via customizable in-capture shortcuts (local to capture only—never registered as Windows global hotkeys), restoring the historical capture image, selection rectangle, and fully editable vector annotations so the user can continue editing or re-exporting.
- Interactive selection rectangle with drag-to-move, 8-way resize handles, live pixel dimension readout, and `Esc` to cancel.
- **Capture Floating Toolbar & Style Bar UX**:
  - **Theme-Independent Light Surface**: Render the capture floating toolbar, style sub-bar, and custom dropdown/tooltip popups with a fixed light surface (white/near-white background, dark/black icons & text, subtle border/shadow) independent of Windows Light/Dark mode—never rely on inherited system `QPalette` colors that can render buttons invisible in Light mode.
  - **Icon-Only Actions**: Use clear, self-drawn `QPainter` vector icons without text labels on toolbar action buttons (do not introduce `Qt6Svg.dll` or external icon packs).
  - **Delayed Hover Tooltip (Localized UI)**: Show a crisp, theme-independent hover tooltip in the active UI language (`English` or `简体中文`) after a natural dwell delay (e.g., ~`700 ms`, avoiding flashes on quick mouse sweeps, with smooth switching between adjacent buttons once active), displaying the action name and shortcut, and hide immediately on leave, click, or session end.
- Output actions on floating toolbar & shortcuts: **Copy to Clipboard (`Ctrl+C` / `Enter`)**, **Copy as File (`Ctrl+Shift+C`)**, **Recognize Text / OCR (`Ctrl+O`)**, **Scrolling Capture (`Ctrl+L`)**, **Save to File (PNG/JPEG, `Ctrl+S`)**, **Pin to Screen (`Ctrl+T`)**, and **Cancel (`Esc`)**.
- **Delayed Capture**: Triggerable from the System Tray submenu (`3 s` / `5 s` / `10 s`) or an optional customizable global hotkey (default empty/unbound, using the Settings-configured delay `1–30 s`, default `3 s`). Displays a compact, non-focus-stealing countdown HUD (`WS_EX_NOACTIVATE`, excluded from capture and hidden before capture starts) so menus and tooltips remain open; `Esc` cancels cleanly.

## 2. Non-Destructive Vector Annotation Engine
- Store all annotations in `src/core/` as editable objects in a scene graph with a **Command-pattern Undo/Redo stack**.
- Keep the base screenshot untouched until final Copy / Copy as File / Save / Pin rasterization.
- **Interactive Editing of Committed Annotations (Box, Arrow/Line, Brush, Text)**:
  - Committed **Box**, **Arrow/Line**, **Brush**, and **Text** objects support click-to-select (hit-testing), drag-to-move, handle-based geometry editing (Box 8-way resize handles, Arrow/Line start/end endpoint handles, Text resizable width box), double-click Text to re-edit inline, live style updates, and `Delete`/`Backspace` to remove the selected item.
  - All move, resize, edit, style-update, and delete operations execute via the Command-pattern Undo/Redo stack.
- **Mouse-Wheel Thickness / Size Adjustment**: While in capture annotation mode (when the pointer is over the capture canvas, never stealing wheel scrolling from `CaptureOcrPanel`, `InlineTextEditor`, or open popups), scrolling the mouse wheel smoothly adjusts the active tool's or selected annotation's stroke thickness / mosaic width in real time, synced live with `AnnotationStyleBar` and `settings.ini`.
- **V1 Annotation Tools**:
  1. **Box / Rectangle**: Configurable stroke color and line thickness (style bar + mouse wheel).
  2. **Arrow / Line**: Clean anti-aliased directional arrow or plain line (no arrowhead) with solid or dashed stroke selected via a single compact merged dropdown (`Solid Arrow`, `Dashed Arrow`, `Solid Line`, `Dashed Line`), plus configurable color and line thickness (style bar + mouse wheel).
  3. **Brush / Freehand Pen**: Smooth quadratic-Bézier freehand vector stroke with configurable color and thickness (style bar + mouse wheel), click-to-select/move/style-edit, and full Undo/Redo integration.
  4. **Text**: Click-to-place resizable inline text editor (`QPlainTextEdit` or custom overlay input) with draggable width handles and **automatic height expansion with line count** (never silently scrolling text out of view!), configurable **format dropdown** (Bold, Italic, Underline, Strikethrough), **font-size dropdown + custom numeric input**, color, and crisp HiDPI rendering. While `InlineTextEditor` is open, plain `Enter`/`Return` MUST insert a newline (never ending capture!), `Ctrl+Enter` commits only the text box (staying in capture), and `Esc` cancels only the text box.
  5. **Mosaic**: Drag-to-apply pixelation mosaic (brush and/or rectangular region) with configurable block size and brush width (style bar + mouse wheel), fully integrated into Undo/Redo.

## 3. Pin to Screen, Offline OCR, Sidebar Translation & Scrolling Capture
- **Pin Windows**: Frameless, always-on-top floating windows displaying pinned captures or clipboard images, with smooth mixed-DPI dragging (zero DPI-seam scaling feedback loops), mouse-wheel zoom, `Ctrl + Wheel` opacity, double-click / `Esc` close, and right-click menu (**Copy**, **Copy as File**, **Recognize Text (OCR)**, **Save**, **Close**).
- **Offline Text Recognition (OCR)**: Available from both the capture toolbar (`Ctrl+O`) and `PinWindow` (`Ctrl+O`), executed asynchronously off the GUI thread. During capture, OCR MUST keep the capture overlay open and display its result panel **outside** the selection rectangle so users can inspect/copy text while retaining their capture; supports partial selection, one-click Copy All, OCR language selection, and clean CJK spacing post-processing.
- **Sidebar Translation (Form A — Original / Translated Comparison)**: Integrated directly into both `CaptureOcrPanel` (in-capture) and `OcrResultDialog` (Pin/Scroll), supporting one-click translation with side-by-side/stacked Original + Translated view, target language selection (default Auto Chinese ↔ English), and Copy Translation. Supports commercial-safe BYOK / local providers: **OpenAI-compatible** (presets for DeepSeek, Qwen/DashScope, Zhipu GLM, OpenAI, local Ollama & LM Studio with model discovery, and Custom), **Youdao AI Cloud**, **Baidu Translate**, and **DeepL API**.
- **Scrolling Capture**: Captures tall scrollable content inside a selected region via pure C++20 vertical stitching (resistant to sticky headers/scrollbars), supporting both auto-wheel scrolling and manual-wheel fallback under non-admin UIPI, releasing all intermediate frames immediately after completion.

## 4. Settings, Hotkeys, Language, User Guide, Updates & Optional Startup
- **Tabbed Settings Layout**: Organize `SettingsDialog` cleanly into two tabs (**General & Hotkeys** and **Translation**) so settings stay compact on laptop screens.
- **Global Hotkeys**: Inspect and rebind system-wide shortcuts (**Capture Screen**, **Delayed Capture** default unbound, **Pin from Clipboard**, **Show/Hide All Pins**) with immediate conflict validation and live re-registration.
- **In-Capture Shortcuts**: Inspect and rebind capture-only shortcuts (**Previous Capture History** default `,`, **Next Capture History** default `.`) without registering them as Windows global hotkeys.
- **Explicit Click-to-Record Hotkeys**: Opening Settings must **NOT** auto-focus a hotkey recorder or suspend global hotkeys. Enter recording mode and temporarily suspend global hotkeys **only** while the user actively clicks/activates a specific hotkey input field, resuming immediately when recording finishes, cancels, or loses focus.
- **UI Language (`Auto` / `English` / `简体中文`)**: Default to `Auto` (follows Windows UI locale: Chinese locale → `简体中文`, otherwise `English`), switchable live without restarting the app, implemented without requiring `Qt6::LinguistTools` or external `.qm` files.
- **First-Run User Guide**: Compact, bilingual, pure-`QPainter` interactive walkthrough shown once on first launch (`[General]/onboarding_completed` in `settings.ini`), displaying the user's live configured shortcuts, skippable anytime, reopenable from the System Tray and About dialog, and holding zero idle memory once closed.
- **Check for Updates & Portable Self-Update**: Manual **Check for Updates...** from Tray / About / Settings plus a Settings toggle **Auto-check for updates on startup** (ON by default, delayed non-blocking background check, silent on offline/network errors). Downloads official GitHub Release portable ZIPs over HTTPS, verifies `SHA256SUMS.txt`, and performs non-admin self-update while preserving `<exe_dir>/config/`.
- **Optional Startup**: Toggle **Launch at Windows Startup** (OFF by default, strictly non-admin per-user).
- Persist all preferences via portable config storage (`<exe_dir>/config/settings.ini` when writable, with explicit user-notified fallback if read-only).

## 5. V1 Non-Goals (Do Not Implement in V1)
- No GIF/MP4 screen recording, no cloud sync, no user accounts, and no macOS/Linux support.
