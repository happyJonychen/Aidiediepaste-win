---
trigger: always_on
description: "Core invariants for Aidiediepaste Windows V1: C++20, Qt 6 Widgets, Apache-2.0 + dynamic Qt LGPLv3, portable-first behavior, and V1 scope."
---

# Aidiediepaste — Core Project Rules (Windows V1)

You are working on **Aidiediepaste**, an ultra-fast, lightweight, open-source, commercially usable screenshot and screen-pinning desktop utility for **Windows 10 (1903+) / Windows 11 (x64)**, inspired by Snipaste.

## Core Tech Stack
- **Language**: Modern **C++20** (RAII, smart pointers, `std::span`, `std::optional`/`std::variant`, `enum class`, `constexpr`; do NOT use C++23-only APIs such as `std::expected`).
- **UI**: **Qt 6 (`Qt Widgets` + `QPainter`)** only. Do **NOT** introduce Qt Quick/QML, Qt WebEngine, Electron, WebView2, or Chromium.
- **Build**: **CMake** (3.24+) with strict warnings (`/W4` on MSVC, `-Wall -Wextra` on Clang/GCC).

## Architecture Boundaries (Windows V1 Only)
- `src/core/`: Pure domain logic (capture state machine, vector annotation scene graph, Undo/Redo stack, mosaic logic, portable config). Keep `<windows.h>`, DXGI, and DWM headers out of `src/core/`.
- `src/platform/`: Windows native integration behind clean C++ interfaces (`IScreenCapturer`, `IWindowDetector`, `ISubElementDetector`, `IHotkeyManager`, `IClipboardService`, `IPinWindowHelper`, `IStartupManager`, `IOcrService`, `IScrollHelper`, `IUpdateService`, `ITranslationService`).
- `src/ui/`: Qt Widgets UI (capture overlays, floating toolbar, pin windows, settings/hotkey dialog, user guide, update dialog, system tray).
- **Windows Only in V1**: Do **NOT** create macOS/Linux stubs, build targets, or cross-OS boilerplate in V1.

## Non-Negotiable Invariants
1. **Commercial-Safe Open Source**: Project code is **Apache-2.0**. Link Qt 6 **dynamically** under **LGPLv3** only—never statically link Qt, always verify module/plugin licenses for the exact Qt version used, and never add GPL/AGPL/non-commercial third-party dependencies.
2. **Zero-Install Portable & Non-Admin First**: Must run reliably under a standard, non-administrator Windows user account (`asInvoker` manifest, zero UAC prompts, zero `HKLM`/system-directory writes, graceful handling of UIPI when inspecting elevated windows). Must run unzipped from any folder with no installer and no Registry writes by default (per-user opt-in integrations such as Launch at Startup may write only per-user entries when explicitly enabled by the user and remove them when disabled). Store config in `<exe_dir>/config/` whenever writable; if `<exe_dir>` is read-only, fall back to a user-writable directory and explicitly notify the user.
3. **Fast & Low-Memory**: Keep idle tray memory low, release full-screen capture buffers immediately when capture ends, and never block the GUI thread on heavy I/O or system calls.
4. **V1 Scope**: Region capture (with window/sub-element detection, delayed capture, capture history & scrolling capture), Box, Arrow/Line, Brush, Text, Mosaic, Pin to screen, Offline OCR, BYOK/Local Sidebar Translation, First-run User Guide, Bilingual UI (English / Simplified Chinese), Customizable hotkeys, and Portable self-update check. Do not add screen recording, cloud sync, or accounts in V1.

## Working Rule
Before writing code or making design decisions, check only the invariants above and the `.agents/rules/*.md` files **relevant to the current task**.
