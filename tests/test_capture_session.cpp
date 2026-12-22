#include "core/capture/CaptureSession.h"
#include "core/capture/SubElementFilter.h"
#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"

#include <QCoreApplication>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <vector>

namespace {

using namespace aidiediepaste::core;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

std::vector<MonitorDescriptor> makeMixedDpiMonitors() {
    // Left monitor at negative X (-1920, 0, 1920x1080) @ 100%
    // Primary monitor at (0, 0, 3840x2160) @ 150% (logical 2560x1440)
    return {
        MonitorDescriptor{
            .id = "\\\\.\\DISPLAY2",
            .physicalBounds = {-1920, 0, 1920, 1080},
            .logicalBounds = {-1920, 0, 1920, 1080},
            .devicePixelRatio = 1.0,
            .isPrimary = false,
        },
        MonitorDescriptor{
            .id = "\\\\.\\DISPLAY1",
            .physicalBounds = {0, 0, 3840, 2160},
            .logicalBounds = {0, 0, 2560, 1440},
            .devicePixelRatio = 1.5,
            .isPrimary = true,
        },
    };
}

bool testStateMachineAndNegativeVirtualBounds() {
    CaptureSession session;
    bool ok = true;
    ok &= expect(session.state() == CaptureState::Idle, "Initial state must be Idle");
    ok &= expect(session.beginCapture(), "beginCapture from Idle must succeed");
    ok &= expect(session.state() == CaptureState::Capturing, "State must be Capturing");
    ok &= expect(!session.beginCapture(), "Duplicate beginCapture must fail");

    ok &= expect(session.onMonitorsCaptured(makeMixedDpiMonitors()),
                 "onMonitorsCaptured must succeed");
    ok &= expect(session.state() == CaptureState::Selecting, "State must be Selecting");

    const PhysicalRect vb = session.virtualBounds();
    ok &= expect(vb == PhysicalRect{-1920, 0, 5760, 2160},
                 "Virtual bounds must span negative left monitor and 4K primary");

    // Verify fractional DPI coordinate round-trip on 150% primary monitor
    const auto& primary = session.monitors()[1];
    const PhysicalPoint phys = primary.localLogicalToGlobalPhysical(1280.0, 720.0);
    ok &= expect(phys == PhysicalPoint{1920, 1080},
                 "150% logical midpoint (1280,720) must map to physical (1920,1080)");
    ok &= expect(std::abs(primary.globalPhysicalToLocalLogicalX(3840) - 2560.0) < 0.01,
                 "Right physical edge 3840 must map back to logical 2560");

    // Cannot commit without selection
    ok &= expect(!session.beginCommit(), "beginCommit without selection must fail");

    // Cancel returns to Idle and releases monitor descriptors
    session.cancel();
    ok &= expect(session.state() == CaptureState::Idle, "cancel must return to Idle");
    ok &= expect(session.monitors().empty(), "cancel must clear monitors");
    return ok;
}

bool testDragCreateMoveAndTwoStepClear() {
    CaptureSession session;
    bool ok = true;
    ok &= expect(session.beginCapture(), "beginCapture");
    ok &= expect(session.onMonitorsCaptured(makeMixedDpiMonitors()), "onMonitorsCaptured");

    // Drag across negative monitor boundary from right-to-left (reverse drag)
    session.beginDrag({200, 300}, 10);
    session.updateDrag({-300, 100});
    session.endDrag();

    ok &= expect(session.state() == CaptureState::Adjusting, "Release must enter Adjusting");
    ok &= expect(session.selection() == PhysicalRect{-300, 100, 500, 200},
                 "Reverse drag across x=0 must normalize accurately");

    // Largest-intersection monitor lookup: 300px wide on left monitor vs 200px wide on primary
    const MonitorDescriptor* bestMon = session.monitorForRect(session.selection());
    ok &= expect(bestMon != nullptr && bestMon->id == "\\\\.\\DISPLAY2",
                 "monitorForRect must choose monitor with largest overlap area");

    // Move selection far past left negative edge -> must clamp preserving 500x200 size
    session.beginDrag({-50, 200}, 10);
    session.updateDrag({-5000, -500});
    session.endDrag();

    ok &= expect(session.selection() == PhysicalRect{-1920, 0, 500, 200},
                 "Move clamping must preserve exact 500x200 dimensions at negative bounds");

    // 2-step right-click clearSelection -> returns to Selecting with empty selection
    session.clearSelection();
    ok &= expect(session.state() == CaptureState::Selecting,
                 "clearSelection must return to Selecting");
    ok &= expect(!session.hasSelection(), "clearSelection must clear selection rect");
    return ok;
}

bool testAllEightResizeHandlesAndEdgeFlip() {
    CaptureSession session;
    bool ok = true;
    ok &= expect(session.beginCapture(), "beginCapture");
    ok &= expect(session.onMonitorsCaptured(makeMixedDpiMonitors()), "onMonitorsCaptured");

    // Create initial rect (100, 100, 400x300) -> right=500, bottom=400
    session.beginDrag({100, 100}, 10);
    session.updateDrag({500, 400});
    session.endDrag();
    ok &= expect(session.selection() == PhysicalRect{100, 100, 400, 300}, "Initial rect");

    // Hit test all 8 handles + MoveBody + None
    ok &= expect(session.hitTest({100, 100}, 8) == ResizeHandle::TopLeft, "Hit TopLeft");
    ok &= expect(session.hitTest({300, 100}, 8) == ResizeHandle::Top, "Hit Top");
    ok &= expect(session.hitTest({500, 100}, 8) == ResizeHandle::TopRight, "Hit TopRight");
    ok &= expect(session.hitTest({100, 250}, 8) == ResizeHandle::Left, "Hit Left");
    ok &= expect(session.hitTest({500, 250}, 8) == ResizeHandle::Right, "Hit Right");
    ok &= expect(session.hitTest({100, 400}, 8) == ResizeHandle::BottomLeft, "Hit BottomLeft");
    ok &= expect(session.hitTest({300, 400}, 8) == ResizeHandle::Bottom, "Hit Bottom");
    ok &= expect(session.hitTest({500, 400}, 8) == ResizeHandle::BottomRight, "Hit BottomRight");
    ok &= expect(session.hitTest({250, 250}, 8) == ResizeHandle::MoveBody, "Hit MoveBody");
    ok &= expect(session.hitTest({800, 800}, 8) == ResizeHandle::None, "Hit None");

    // Resize TopLeft inward
    session.beginDrag({100, 100}, 8);
    session.updateDrag({150, 120});
    session.endDrag();
    ok &= expect(session.selection() == PhysicalRect{150, 120, 350, 280}, "TopLeft resize");

    // Resize Right edge past Left edge (edge flip normalization)
    session.beginDrag({500, 260}, 8);
    session.updateDrag({50, 260});
    session.endDrag();
    ok &= expect(session.selection() == PhysicalRect{50, 120, 100, 280},
                 "Edge flip must normalize cleanly");

    // Resize BottomRight past virtual desktop bottom-right (clamping check)
    session.beginDrag({150, 400}, 8);
    session.updateDrag({99999, 99999});
    session.endDrag();
    ok &= expect(session.selection() == PhysicalRect{50, 120, 3840 - 50, 2160 - 120},
                 "BottomRight resize must clamp to virtualBounds");

    // Commit transition
    ok &= expect(session.beginCommit(), "beginCommit from Adjusting must succeed");
    ok &= expect(session.state() == CaptureState::Committing, "State must be Committing");
    session.finishSession();
    ok &= expect(session.state() == CaptureState::Idle, "finishSession returns to Idle");
    return ok;
}

bool testExtendedAppSettingsSchema() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path tempRoot =
        fs::temp_directory_path() / ("aidiediepaste_m2_cfg_" + std::to_string(stamp));
    fs::create_directories(tempRoot / "app");

    bool ok = true;
    {
        auto loc = resolveConfigLocation(tempRoot / "app", tempRoot / "fallback");
        AppSettings settings(loc);
        ok &= expect(settings.captureHotkey() == QStringLiteral("F1"),
                     "Default capture hotkey must be F1");
        ok &= expect(!settings.hasExplicitCaptureHotkey(),
                     "Unmodified F1 must not be treated as explicit custom hotkey");
        ok &= expect(settings.lastSaveFormat() == QStringLiteral("png"),
                     "Default save format must be png");

        settings.setCaptureHotkey(QStringLiteral("Ctrl+Alt+S"));
        settings.setLastSaveDirectory(QStringLiteral("C:/Screenshots"));
        settings.setLastSaveFormat(QStringLiteral("jpeg"));
    }

    {
        auto loc = resolveConfigLocation(tempRoot / "app", tempRoot / "fallback");
        AppSettings reloaded(loc);
        ok &= expect(reloaded.captureHotkey() == QStringLiteral("Ctrl+Alt+S"),
                     "Saved capture hotkey must reload");
        ok &= expect(reloaded.hasExplicitCaptureHotkey(),
                     "Custom hotkey must be detected as explicit");
        ok &= expect(reloaded.lastSaveDirectory() == QStringLiteral("C:/Screenshots"),
                     "Saved lastSaveDirectory must reload");
        ok &= expect(reloaded.lastSaveFormat() == QStringLiteral("jpg"),
                     "Saved jpeg format must normalize to jpg");
    }

    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    return ok;
}

bool testWindowAutoDetectHoverAndDesktopFallback() {
    CaptureSession session;
    bool ok = true;
    ok &= expect(session.beginCapture(), "beginCapture");
    ok &= expect(session.onMonitorsCaptured(makeMixedDpiMonitors()), "onMonitorsCaptured");

    const PhysicalRect topDialog{200, 150, 400, 300};        // Z-order 0 (topmost)
    const PhysicalRect bgWindow{0, 0, 1920, 1080};           // Z-order 1 (behind dialog)
    const PhysicalRect leftMonitorApp{-1600, 100, 800, 600}; // On negative-X secondary monitor
    session.setWindowCandidates({
        WindowCandidate{.nativeHandle = 0x1001, .bounds = topDialog},
        WindowCandidate{.nativeHandle = 0x1002, .bounds = bgWindow},
        WindowCandidate{.nativeHandle = 0x1003, .bounds = leftMonitorApp},
    });

    // Overlap: topmost window wins over background window
    ok &= expect(session.updateHoverWindow({300, 250}),
                 "Initial hover over overlapping dialog must return changed=true");
    ok &= expect(session.hoveredWindowRect() == topDialog,
                 "Topmost Z-order candidate must win overlap hit-test");
    ok &= expect(!session.updateHoverWindow({320, 260}),
                 "Moving inside same hovered window must return changed=false");

    // Outside dialog but inside background window
    ok &= expect(session.updateHoverWindow({50, 50}),
                 "Moving to background window must return changed=true");
    ok &= expect(session.hoveredWindowRect() == bgWindow,
                 "Background window must be detected outside dialog");

    // Bare desktop fallback on primary 4K monitor (outside bgWindow 1920x1080)
    ok &= expect(session.updateHoverWindow({2500, 1500}),
                 "Hovering bare primary desktop must return changed=true");
    ok &= expect(session.hoveredWindowRect() == PhysicalRect{0, 0, 3840, 2160},
                 "Bare desktop fallback must return primary monitor physicalBounds");

    // Negative-coordinate secondary monitor window hit + bare desktop fallback
    ok &= expect(session.updateHoverWindow({-1200, 300}),
                 "Hovering secondary monitor window must return changed=true");
    ok &= expect(session.hoveredWindowRect() == leftMonitorApp,
                 "Secondary monitor candidate must be detected");

    ok &= expect(session.updateHoverWindow({-1900, 900}),
                 "Hovering bare secondary desktop must return changed=true");
    ok &= expect(session.hoveredWindowRect() == PhysicalRect{-1920, 0, 1920, 1080},
                 "Bare desktop fallback on negative monitor must return its physicalBounds");

    return ok;
}

bool testWindowClickToLockVsDragOverrideAndCancel() {
    CaptureSession session;
    bool ok = true;
    ok &= expect(session.beginCapture(), "beginCapture");
    ok &= expect(session.onMonitorsCaptured(makeMixedDpiMonitors()), "onMonitorsCaptured");

    const PhysicalRect maximizedPrimary{0, 0, 3840, 2160};
    const PhysicalRect smallWindow{100, 100, 600, 400};
    session.setWindowCandidates({
        WindowCandidate{.nativeHandle = 0x2001, .bounds = smallWindow},
        WindowCandidate{.nativeHandle = 0x2002, .bounds = maximizedPrimary},
    });

    // 1. Single-click with tiny sub-threshold jitter locks hovered window into Adjusting
    ok &= expect(session.updateHoverWindow({250, 250}), "Hover smallWindow");
    session.beginDrag({250, 250}, 10, 8);
    ok &= expect(session.isDragging() && session.isPendingWindowClick(),
                 "Press on hovered window enters PendingWindowClick");
    session.updateDrag({254, 253}); // distance = 5 < threshold 8
    ok &= expect(session.isPendingWindowClick(),
                 "Sub-threshold jitter must remain in PendingWindowClick");
    ok &= expect(session.hoveredWindowRect() == smallWindow,
                 "Hovered preview stays intact while below threshold");
    session.endDrag();

    ok &= expect(session.state() == CaptureState::Adjusting,
                 "Click release below threshold must lock window into Adjusting");
    ok &= expect(session.selection() == smallWindow,
                 "Locked selection must equal hovered window rect");
    ok &= expect(!session.hoveredWindowRect().has_value(),
                 "hoveredWindowRect must clear once locked");

    // 2. 2-step right-click clearSelection preserves candidates and re-enables hover
    session.clearSelection();
    ok &= expect(session.state() == CaptureState::Selecting, "clearSelection returns to Selecting");
    ok &= expect(session.windowCandidates().size() == 2,
                 "clearSelection must preserve windowCandidates");
    ok &= expect(session.updateHoverWindow({2000, 1200}),
                 "Hover must resume immediately after clearSelection");
    ok &= expect(session.hoveredWindowRect() == maximizedPrimary,
                 "Hovered maximizedPrimary after clearSelection");

    // 3. Drag past threshold inside maximized window overrides with freeform drag-create
    session.beginDrag({1000, 600}, 10, 8);
    ok &= expect(session.isPendingWindowClick(), "Press enters PendingWindowClick");
    session.updateDrag({1010, 600}); // dx=10 >= 8 -> transitions to CreateNew
    ok &= expect(session.isDragging() && !session.isPendingWindowClick(),
                 "Crossing threshold must transition out of PendingWindowClick");
    ok &= expect(!session.hoveredWindowRect().has_value(),
                 "Crossing threshold must clear hoveredWindowRect");
    session.updateDrag({1500, 950});
    session.endDrag();

    ok &= expect(session.state() == CaptureState::Adjusting,
                 "Freeform drag release enters Adjusting");
    ok &= expect(session.selection() == PhysicalRect{1000, 600, 500, 350},
                 "Freeform drag must originate from original press point");

    // 4. Right-click mid-drag cancelDrag safety (PendingWindowClick + stale endDrag no-op)
    session.clearSelection();
    ok &= expect(session.updateHoverWindow({250, 250}), "Hover smallWindow before cancelDrag");
    session.beginDrag({250, 250}, 10, 8);
    session.cancelDrag();
    ok &= expect(!session.isDragging(), "cancelDrag must clear dragging state");
    ok &= expect(session.state() == CaptureState::Selecting,
                 "cancelDrag from PendingWindowClick must return to Selecting");
    ok &= expect(!session.hasSelection(), "cancelDrag must not lock selection");
    ok &= expect(session.windowCandidates().size() == 2,
                 "cancelDrag must preserve windowCandidates");
    // Simulate stale left-button release after right-click cancel
    session.endDrag();
    ok &= expect(session.state() == CaptureState::Selecting && !session.hasSelection(),
                 "Stale endDrag after cancelDrag must be a safe no-op");

    // 5. cancel() / finishSession() clears windowCandidates and hoveredWindowRect
    ok &= expect(session.updateHoverWindow({250, 250}), "Hover before cancel()");
    session.cancel();
    ok &= expect(session.state() == CaptureState::Idle, "cancel() returns to Idle");
    ok &= expect(session.windowCandidates().empty(), "cancel() must clear windowCandidates");
    ok &= expect(!session.hoveredWindowRect().has_value(),
                 "cancel() must clear hoveredWindowRect");
    return ok;
}

bool testSubElementSanitization() {
    bool ok = true;
    const PhysicalRect parent{100, 100, 1000, 800}; // right=1100, bottom=900
    const double nanVal = std::numeric_limits<double>::quiet_NaN();
    const double infVal = std::numeric_limits<double>::infinity();

    const std::vector<RawSubElementRect> raw = {
        {nanVal, 120.0, 300.0, 200.0},            // NaN -> drop
        {120.0, infVal, 300.0, 200.0},            // +Inf -> drop
        {-infVal, 120.0, 300.0, 200.0},           // -Inf -> drop
        {120.0, 120.0, 2'000'000.0, 200.0},       // Extreme coord -> drop
        {400.0, 200.0, 300.0, 250.0},             // Inverted X -> drop
        {200.0, 300.0, 300.0, 300.0},             // Zero height -> drop
        {120.0, 120.0, 127.0, 160.0},             // Tiny width 7 < 8 -> drop
        {120.0, 120.0, 160.0, 127.0},             // Tiny height 7 < 8 -> drop
        {100.0, 100.0, 1100.0, 900.0},            // Exact parent-identical -> drop
        {50.0, 50.0, 1200.0, 1000.0},             // Clips to exact parent -> drop
        {200.0, 200.0, 600.0, 500.0},             // Valid 400x300 (area 120000)
        {50.4, 90.6, 200.4, 200.6},               // Rounds to {50,91,200,201}, clips to {100,100,100,101} (area 10100)
        {300.0, 300.0, 400.0, 350.0},             // Valid 100x50 (area 5000)
        {300.0, 300.0, 400.0, 350.0},             // Duplicate -> drop
    };

    const std::vector<PhysicalRect> clean = sanitizeSubElementRects(raw, parent);
    ok &= expect(clean.size() == 3, "Sanitizer must keep exactly 3 valid deduplicated sub-rects");
    if (clean.size() == 3) {
        ok &= expect(clean[0] == PhysicalRect{300, 300, 100, 50},
                     "Smallest sub-element must sort first");
        ok &= expect(clean[1] == PhysicalRect{100, 100, 100, 101},
                     "Overhanging rect must round and clip strictly to parent");
        ok &= expect(clean[2] == PhysicalRect{200, 200, 400, 300},
                     "Largest sub-element must sort last");
    }

    // 64-bit area comparison check (> INT32_MAX without signed 32-bit overflow)
    const PhysicalRect hugeParent{0, 0, 100000, 100000};
    const std::vector<RawSubElementRect> hugeRaw = {
        {0.0, 0.0, 60000.0, 50000.0}, // area = 3,000,000,000
        {0.0, 0.0, 50000.0, 50000.0}, // area = 2,500,000,000
    };
    const std::vector<PhysicalRect> hugeClean = sanitizeSubElementRects(hugeRaw, hugeParent);
    ok &= expect(hugeClean.size() == 2 &&
                     hugeClean[0] == PhysicalRect{0, 0, 50000, 50000} &&
                     hugeClean[1] == PhysicalRect{0, 0, 60000, 50000},
                 "64-bit area sort must order > INT32_MAX rects without overflow");
    return ok;
}

bool testSubElementZOrderIsolationAndSmallestArea() {
    CaptureSession session;
    bool ok = true;
    ok &= expect(session.beginCapture(), "beginCapture");
    ok &= expect(session.onMonitorsCaptured(makeMixedDpiMonitors()), "onMonitorsCaptured");

    const PhysicalRect fgDialog{200, 150, 400, 300}; // Z-order 0 (foreground)
    const PhysicalRect bgWindow{0, 0, 1920, 1080};   // Z-order 1 (background)
    constexpr std::uintptr_t kDialogHandle = 0x3001;
    constexpr std::uintptr_t kBgHandle = 0x3002;
    session.setWindowCandidates({
        WindowCandidate{.nativeHandle = kDialogHandle, .bounds = fgDialog},
        WindowCandidate{.nativeHandle = kBgHandle, .bounds = bgWindow},
    });

    const PhysicalRect bgHiddenBtn{250, 200, 80, 40};  // Lies underneath fgDialog!
    const PhysicalRect bgVisibleBtn{20, 20, 100, 50};  // Visible outside fgDialog
    const PhysicalRect bgToolbar{0, 0, 1920, 80};      // Encloses bgVisibleBtn
    session.setSubElementsForWindow(kBgHandle, {bgToolbar, bgHiddenBtn, bgVisibleBtn});
    ok &= expect(session.hasSubElementsForWindow(kBgHandle),
                 "hasSubElementsForWindow must be true after caching");

    // 1. Strict Z-order isolation: cursor inside fgDialog must NEVER pick bgWindow's hidden button
    ok &= expect(session.updateHoverWindow({270, 210}), "Hover inside fgDialog");
    ok &= expect(session.hoveredTopLevelWindow().has_value() &&
                     session.hoveredTopLevelWindow()->nativeHandle == kDialogHandle,
                 "Top-level hovered window must be fgDialog");
    ok &= expect(session.hoveredWindowRect() == fgDialog,
                 "Foreground dialog must block background window sub-elements");

    // 2. UIPI elevated-window empty cache fallback: empty vector still marks window as scanned
    session.setSubElementsForWindow(kDialogHandle, {});
    ok &= expect(session.hasSubElementsForWindow(kDialogHandle),
                 "Empty UIPI fallback cache must still mark window scanned");
    ok &= expect(!session.updateHoverWindow({280, 220}) && session.hoveredWindowRect() == fgDialog,
                 "UIPI fallback window must highlight top-level bounds cleanly");

    // 3. Smallest containing sub-element wins on visible area of bgWindow
    ok &= expect(session.updateHoverWindow({40, 40}), "Move onto bgVisibleBtn");
    ok &= expect(session.hoveredTopLevelWindow().has_value() &&
                     session.hoveredTopLevelWindow()->nativeHandle == kBgHandle,
                 "Top-level hovered window must now be bgWindow");
    ok &= expect(session.hoveredWindowRect() == bgVisibleBtn,
                 "Smallest containing sub-element must win over larger enclosing toolbar");

    // 4. Cursor inside bgWindow but outside all sub-elements falls back cleanly to bgWindow bounds
    ok &= expect(session.updateHoverWindow({1000, 800}), "Move to empty region of bgWindow");
    ok &= expect(session.hoveredWindowRect() == bgWindow,
                 "Missing all sub-elements must fall back cleanly to top-level window bounds");

    // 5. Bare desktop fallback has nativeHandle == 0
    ok &= expect(session.updateHoverWindow({2500, 1500}), "Move to bare desktop");
    ok &= expect(session.hoveredTopLevelWindow().has_value() &&
                     session.hoveredTopLevelWindow()->nativeHandle == 0 &&
                     session.hoveredWindowRect() == PhysicalRect{0, 0, 3840, 2160},
                 "Bare desktop fallback must have nativeHandle == 0 and monitor bounds");
    return ok;
}

bool testHoverHierarchyTabCyclingAndReset() {
    CaptureSession session;
    bool ok = true;
    ok &= expect(session.beginCapture(), "beginCapture");
    ok &= expect(session.onMonitorsCaptured(makeMixedDpiMonitors()), "onMonitorsCaptured");

    const PhysicalRect winRect{0, 0, 1920, 1080};
    constexpr std::uintptr_t kWinHandle = 0x4001;
    session.setWindowCandidates({WindowCandidate{.nativeHandle = kWinHandle, .bounds = winRect}});

    const PhysicalRect button{120, 60, 80, 32};
    const PhysicalRect siblingButton{300, 60, 80, 32};
    const PhysicalRect toolbar{0, 40, 1920, 64};
    const PhysicalRect panel{0, 40, 1920, 400};
    session.setSubElementsForWindow(kWinHandle, {panel, toolbar, button, siblingButton});

    // 1. Initial hover lands on smallest containing sub-element (button)
    ok &= expect(session.updateHoverWindow({150, 75}), "Hover button");
    ok &= expect(session.hoveredWindowRect() == button, "Initial hover must select button");

    // 2. Tab steps upward: button -> toolbar -> panel -> winRect -> wrap to button
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == toolbar,
                 "Tab 1 must step to toolbar");

    // Small cursor tremor inside the exact same containing stack preserves cycled level (toolbar)
    ok &= expect(!session.updateHoverWindow({154, 77}) && session.hoveredWindowRect() == toolbar,
                 "Hand tremor inside same stack must preserve Tab-cycled toolbar");

    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == panel,
                 "Tab 2 must step to panel");
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == winRect,
                 "Tab 3 must step to top-level window");
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == button,
                 "Tab 4 must wrap back to button");

    // 3. Moving to a different containing stack resets cycle index cleanly to 0
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == toolbar,
                 "Step to toolbar before moving to sibling button");
    ok &= expect(session.updateHoverWindow({320, 75}) && session.hoveredWindowRect() == siblingButton,
                 "Moving to sibling button must reset cycle index to 0 (siblingButton)");

    // 4. Fresh async sub-elements arriving for the hovered window reset cycle index to 0
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == toolbar,
                 "Step to toolbar before async refresh");
    session.setSubElementsForWindow(kWinHandle, {panel, toolbar, button, siblingButton});
    ok &= expect(session.updateHoverWindow({320, 75}) && session.hoveredWindowRect() == siblingButton,
                 "Async sub-element arrival must reset cycle index to 0");

    // 5. Single-rect stack returns false from cycleHoverHierarchy()
    ok &= expect(session.updateHoverWindow({1000, 900}) && session.hoveredWindowRect() == winRect,
                 "Hover single-rect area of window");
    ok &= expect(!session.cycleHoverHierarchy() && session.hoveredWindowRect() == winRect,
                 "Single-rect stack must return false on Tab cycle");

    // 6. Clicking while cycled to toolbar locks toolbar cleanly into Adjusting
    ok &= expect(session.updateHoverWindow({150, 75}), "Hover button");
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == toolbar,
                 "Cycle to toolbar");
    session.beginDrag({150, 75}, 10, 8);
    session.endDrag();
    ok &= expect(session.state() == CaptureState::Adjusting && session.selection() == toolbar,
                 "Click after Tab cycle must lock toolbar rect into Adjusting");

    // 7. History mode suppresses both Tier 1 and Tier 2 hover + Tab cycling
    session.clearSelection();
    ok &= expect(session.updateHoverWindow({150, 75}) && session.hoveredWindowRect() == button,
                 "Hover resumes after clearSelection");
    session.setWindowHoverEnabled(false);
    ok &= expect(!session.hoveredWindowRect().has_value() &&
                     !session.hoveredTopLevelWindow().has_value(),
                 "History mode clears hover rect and top-level window");
    ok &= expect(!session.updateHoverWindow({150, 75}) && !session.cycleHoverHierarchy(),
                 "History mode suppresses hover updates and Tab cycling");

    // 8. finishSession() clears cached sub-elements cleanly
    session.finishSession();
    ok &= expect(!session.hasSubElementsForWindow(kWinHandle) &&
                     session.windowCandidates().empty() &&
                     !session.hoveredTopLevelWindow().has_value(),
                 "finishSession must clear all Tier 1 and Tier 2 caches");
    return ok;
}

bool testInterItemSeamBridgingPreventsExplorerListFlicker() {
    CaptureSession session;
    bool ok = true;
    ok &= expect(session.beginCapture(), "beginCapture");
    ok &= expect(session.onMonitorsCaptured(makeMixedDpiMonitors()), "onMonitorsCaptured");

    // Simulate Windows File Explorer on 150% primary monitor (maxSeamGapPx = 24 px):
    // Explorer window -> UIItemsView file list container -> stacked file rows with 5-px gaps.
    const PhysicalRect explorerWin{100, 80, 1400, 900};
    const PhysicalRect navPane{100, 160, 260, 820};
    const PhysicalRect fileList{366, 160, 1134, 820};
    const PhysicalRect file0{380, 200, 900, 36}; // y = [200, 236)
    const PhysicalRect file1{380, 241, 900, 36}; // y = [241, 277) -> 5-px odd gap [236..240]
    const PhysicalRect file2{380, 283, 900, 36}; // y = [283, 319) -> 6-px even gap [277..282]
    constexpr std::uintptr_t kExplorerHandle = 0x5001;

    session.setWindowCandidates(
        {WindowCandidate{.nativeHandle = kExplorerHandle, .bounds = explorerWin}});
    session.setSubElementsForWindow(kExplorerHandle, {navPane, fileList, file0, file1, file2});

    // 1. Moving pixel-by-pixel downward across file0 -> gap -> file1 -> gap -> file2 must NEVER
    //    flash outward to `fileList` or `explorerWin`.
    ok &= expect(session.updateHoverWindow({600, 220}) && session.hoveredWindowRect() == file0,
                 "Inside file0 must highlight file0");

    // Odd 5-px gap [236, 237, 238, 239, 240]:
    // y=236 (dist0=1, dist1=5) -> file0
    // y=237 (dist0=2, dist1=4) -> file0
    // y=238 (dist0=3, dist1=3) -> midpoint tie keeps previous hover (file0)
    // y=239 (dist0=4, dist1=2) -> switches smoothly to file1
    // y=240 (dist0=5, dist1=1) -> file1
    for (int y = 236; y <= 238; ++y) {
        (void)session.updateHoverWindow({600, y});
        ok &= expect(session.hoveredWindowRect() == file0,
                     "Upper half & midpoint of gap moving down must stay on file0 without flashing fileList");
    }
    for (int y = 239; y <= 241; ++y) {
        (void)session.updateHoverWindow({600, y});
        ok &= expect(session.hoveredWindowRect() == file1,
                     "Lower half of gap must switch directly to file1 without flashing fileList");
    }

    // Moving back UP to midpoint y=238 from file1 must keep file1 (hysteresis prevents jitter)
    (void)session.updateHoverWindow({600, 238});
    ok &= expect(session.hoveredWindowRect() == file1,
                 "Midpoint hysteresis moving up must stay on file1");

    // Even 6-px gap [277..282] between file1 and file2: never flashes fileList
    for (int y = 277; y <= 282; ++y) {
        (void)session.updateHoverWindow({600, y});
        const auto cur = session.hoveredWindowRect();
        ok &= expect(cur == file1 || cur == file2,
                     "Every pixel in gap between file1 and file2 must snap to file1 or file2, never fileList");
    }

    // 2. Tab cycling still works inside the bridged seam (file2 -> fileList -> explorerWin)
    (void)session.updateHoverWindow({600, 281});
    ok &= expect(session.hoveredWindowRect() == file2, "Lower half of gap selects file2");
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == fileList,
                 "Tab inside bridged seam must still step up to fileList");
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == explorerWin,
                 "Second Tab inside bridged seam must step up to explorerWin");

    // 3. Moving below the LAST file into genuine open whitespace of fileList MUST highlight fileList
    (void)session.updateHoverWindow({600, 322});
    ok &= expect(session.hoveredWindowRect() == fileList,
                 "Open whitespace below last file (no sibling below) must highlight fileList");
    (void)session.updateHoverWindow({600, 600});
    ok &= expect(session.hoveredWindowRect() == fileList,
                 "Deep empty space inside fileList must highlight fileList");

    // 4. 2D Icon grid horizontal + diagonal '+' junction bridging, with clean outer margin fallback
    const PhysicalRect icon00{400, 400, 80, 80}; // [400,480) x [400,480)
    const PhysicalRect icon01{492, 400, 80, 80}; // 12-px horiz gap [480..491]
    const PhysicalRect icon10{400, 492, 80, 80}; // 12-px vert gap [480..491]
    const PhysicalRect icon11{492, 492, 80, 80};
    session.setSubElementsForWindow(
        kExplorerHandle, {navPane, fileList, icon00, icon01, icon10, icon11});

    (void)session.updateHoverWindow({440, 440});
    ok &= expect(session.hoveredWindowRect() == icon00, "Inside icon00");
    (void)session.updateHoverWindow({484, 440}); // Horizontal seam between icon00 and icon01
    ok &= expect(session.hoveredWindowRect() == icon00,
                 "Horizontal seam between grid icons must stay on closer icon without flashing fileList");
    (void)session.updateHoverWindow({485, 485}); // Center '+' corner junction between 4 icons
    ok &= expect(session.hoveredWindowRect() == icon00 || session.hoveredWindowRect() == icon01 ||
                     session.hoveredWindowRect() == icon10 || session.hoveredWindowRect() == icon11,
                 "2D '+' corner junction between 4 grid icons must snap to an icon, never fileList");
    (void)session.updateHoverWindow({578, 578}); // Outside bottom-right corner of grid
    ok &= expect(session.hoveredWindowRect() == fileList,
                 "Outside grid corner must NOT bridge and must highlight fileList");

    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool allPassed = true;
    allPassed &= testStateMachineAndNegativeVirtualBounds();
    allPassed &= testDragCreateMoveAndTwoStepClear();
    allPassed &= testAllEightResizeHandlesAndEdgeFlip();
    allPassed &= testExtendedAppSettingsSchema();
    allPassed &= testWindowAutoDetectHoverAndDesktopFallback();
    allPassed &= testWindowClickToLockVsDragOverrideAndCancel();
    allPassed &= testSubElementSanitization();
    allPassed &= testSubElementZOrderIsolationAndSmallestArea();
    allPassed &= testHoverHierarchyTabCyclingAndReset();
    allPassed &= testInterItemSeamBridgingPreventsExplorerListFlicker();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All CaptureSession, SubElement, and M2 AppSettings tests passed.\n";
    return EXIT_SUCCESS;
}
