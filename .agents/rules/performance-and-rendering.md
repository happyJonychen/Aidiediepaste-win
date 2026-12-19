---
trigger: model_decision
description: "Apply when working on capture latency, QPainter rendering, pixel buffers, mosaic or annotation drawing performance, pin window scaling, startup time, or memory usage optimization."
---

# Performance, Rendering & Memory Rules

Apply these standards to capture, rendering, annotation, pin window, and startup paths (do not over-engineer unrelated boilerplate).

## 1. Baseline Environment & Measurement Method
All targets below are evaluated on a **baseline Windows 10 (1903+) / Windows 11 x64 PC** (4+ core x64 CPU, 8+ GB RAM, integrated or discrete D3D11 GPU, 1080p–4K display) running an optimized **Release** build with no debugger attached:
- **Memory**: Measure **Private Working Set** (Process Explorer / Task Manager / `WorkingSetSize` & `PrivateUsage`) at two checkpoints: (a) 10 s after cold launch to system tray with no overlays/pins open; (b) 10 s after completing or cancelling a full-screen capture session.
- **Latency & Startup**: Measure wall-clock elapsed time via `std::chrono::steady_clock` (median and p95 across 10 warm-cache runs).
- **Frame Rate**: Measure frame interval (p95) via `QElapsedTimer` / `steady_clock` during continuous drag/brush input on a 4K display.

## 2. Performance Targets (Acceptance Gate vs. Stretch Goal)
- **Idle Tray Memory**: **≤ 35 MB** acceptance gate (**≤ 25 MB** stretch goal).
- **Interactive Drawing / Dragging**: **≥ 60 FPS** acceptance gate (**120 FPS** stretch goal on 120 Hz+ displays).
- **Hotkey-to-Overlay Latency**: **≤ 80 ms** acceptance gate from `WM_HOTKEY` receipt to first overlay `paintEvent` completion (**≤ 50 ms** stretch goal).
- **Cold Startup to Tray**: **≤ 500 ms** acceptance gate from `main()` entry to tray icon ready (**≤ 300 ms** stretch goal).

## 3. Memory Hygiene
- **Immediate Ephemeral Cleanup**: As soon as a capture session ends (copied, saved, pinned, or cancelled), immediately release full-screen `QPixmap`/`QImage` buffers, overlay surfaces, and pre-computed mosaic caches. Never retain full-desktop bitmaps while idle.
- **Minimal Pin Footprint**: Each pinned window holds only its cropped image and minimal metadata—never retain the full desktop capture.
- **Disk-Backed Capture History**: Store historical capture background images off-RAM as compressed temporary files in `%TEMP%` (capped ring buffer, written asynchronously off the GUI thread, cleaned on exit/startup), keeping only lightweight metadata and vector annotations in memory so idle tray memory remains within the `≤ 35 MB` gate.

## 4. Hot-Path Pixel & Repaint Efficiency
- Prefer `QImage::Format_ARGB32_Premultiplied` or `Format_RGB32` matching native BGRA capture buffers to avoid redundant format conversions and copies.
- Cache the static base/composited layer during interactive editing and use minimal dirty-rect repaints so mouse movement only redraws the active tool or selection handles.
- Keep disk I/O (PNG/JPEG encoding and file saving) and heavy system enumeration off the GUI thread.

## 5. Mosaic Rendering Efficiency
- Pre-compute a pixelated offscreen image once per capture session (or when block size changes) and composite mosaic strokes/regions via clip paths or alpha masks.
- Never recompute full-image pixelation inside `mouseMoveEvent`.

## 6. Pin Window Zoom Filtering
- **Downscaling (`< 100%`)**: Use smooth anti-aliased filtering (`Qt::SmoothTransformation`).
- **Upscaling (`> 100%`)**: Switch to nearest-neighbor (`Qt::FastTransformation`) for crisp pixel-level inspection.
