---
trigger: model_decision
description: "Apply when designing, implementing, or reviewing Aidiediepaste V1 user features: screen capture flow, box/arrow/text/mosaic annotations, pin windows, or customizable hotkey settings."
---

# Aidiediepaste V1 Feature Specifications

Build V1 features cleanly and completely while strictly preventing scope creep.

## 1. Screen Capture Flow
- Triggered by a customizable global hotkey; immediately freezes the display(s) and dims unselected regions.
- **Smart Window & Sub-Element Auto-Detection**: On capture entry (before a selection is locked), immediately highlight the top-level desktop window under the cursor (Snipaste-style) and asynchronously refine to bounded UI sub-elements when available: single-click locks the suggested region, while dragging overrides it with a freeform selection rectangle.
- **Capture History Navigation (`,` / `.`)**: During an active capture session (when not typing in `InlineTextEditor`), allow stepping backward/forward through recent completed captures via `,` and `.`, restoring the historical capture image, selection rectangle, and fully editable vector annotations so the user can continue editing or re-exporting.
- Interactive selection rectangle with drag-to-move, 8-way resize handles, live pixel dimension readout, and `Esc` to cancel.
- **Capture Floating Toolbar & Style Bar UX**:
  - **Theme-Independent Light Surface**: Render the capture floating toolbar, style sub-bar, and custom dropdown/tooltip popups with a fixed light surface (white/near-white background, dark/black icons & text, subtle border/shadow) independent of Windows Light/Dark mode—never rely on inherited system `QPalette` colors that can render buttons invisible in Light mode.
  - **Icon-Only Actions**: Use clear, self-drawn `QPainter` vector icons without text labels on toolbar action buttons (do not introduce `Qt6Svg.dll` or external icon packs).
  - **Delayed Hover Tooltip (Consistent English UI)**: Show a crisp, theme-independent hover tooltip in consistent **English** after a natural dwell delay (e.g., ~`700 ms`, avoiding flashes on quick mouse sweeps, with smooth switching between adjacent buttons once active), displaying the action name and shortcut (e.g., `Copy to Clipboard (Ctrl+C / Enter)`), and hide immediately on leave, click, or session end.
- Output actions on floating toolbar & shortcuts: **Copy to Clipboard (`Ctrl+C` / `Enter`)**, **Copy as File (`Ctrl+Shift+C`)**, **Save to File (PNG/JPEG, `Ctrl+S`)**, **Pin to Screen (`Ctrl+T`)**, and **Cancel (`Esc`)**.

## 2. Non-Destructive Vector Annotation Engine
- Store all annotations in `src/core/` as editable objects in a scene graph with a **Command-pattern Undo/Redo stack**.
- Keep the base screenshot untouched until final Copy / Copy as File / Save / Pin rasterization.
- **Interactive Editing of Committed Annotations (Box, Arrow/Line, Text)**:
  - Committed **Box**, **Arrow/Line**, and **Text** objects support click-to-select (hit-testing), drag-to-move, handle-based geometry editing (Box 8-way resize handles, Arrow/Line start/end endpoint handles), double-click Text to re-edit inline, live style updates, and `Delete`/`Backspace` to remove the selected item.
  - All move, resize, edit, style-update, and delete operations execute via the Command-pattern Undo/Redo stack.
- **V1 Annotation Tools**:
  1. **Box / Rectangle**: Configurable stroke color and line thickness.
  2. **Arrow / Line**: Clean anti-aliased directional arrow or plain line (no arrowhead) with solid or dashed stroke selected via a single compact merged dropdown (`Solid Arrow`, `Dashed Arrow`, `Solid Line`, `Dashed Line`), plus configurable color and line thickness.
  3. **Text**: Click-to-place inline text editor (`QPlainTextEdit`/`QTextEdit` or custom overlay input), configurable font size and color, crisp HiDPI rendering.
  4. **Mosaic**: Drag-to-apply pixelation mosaic (brush and/or rectangular region) with configurable block size, fully integrated into Undo/Redo.

## 3. Pin to Screen (Floating Image Windows)
- Frameless, always-on-top floating windows displaying pinned captures or clipboard images.
- Interactive controls: smooth dragging across monitors (including mixed-DPI), mouse-wheel zoom, opacity adjustment (e.g., `Ctrl + Wheel` or menu), right-click context menu (Copy, Save, Close), and double-click or `Esc` to close.

## 4. Settings, Customizable Global Hotkeys & Optional Startup
- Provide a clean Settings UI to inspect and rebind global shortcuts (at minimum: **Capture Screen**, **Pin from Clipboard**, and **Show/Hide All Pins**) and toggle **Launch at Windows Startup** (OFF by default, strictly non-admin per-user).
- **Explicit Click-to-Record Hotkeys**: Opening Settings must **NOT** auto-focus a hotkey recorder or suspend global hotkeys. Enter recording mode and temporarily suspend global hotkeys **only** while the user actively clicks/activates a specific hotkey input field, resuming immediately when recording finishes, cancels, or loses focus.
- Validate conflicts immediately with user-visible error messages, apply changes live without restarting the app, and persist bindings via the portable config storage (`<exe_dir>/config/settings.ini` when writable, with explicit user-notified fallback if read-only).

## 5. V1 Non-Goals (Do Not Implement in V1)
- No OCR, no GIF/MP4 screen recording, no scrolling capture, no cloud sync, no user accounts, and no macOS/Linux support.
