#include "core/capture/CaptureSession.h"
#include "core/capture/MonitorScreenMatcher.h"
#include "core/capture/SubElementFilter.h"
#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"

#include <QCoreApplication>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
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

bool testThreeMonitorMixedDpiMatchingAndCaptureSession() {
    bool ok = true;

    // 1. 3-monitor mixed-DPI horizontal chain:
    //    Primary laptop 1920x1080 @ 150% + two identical 1920x1080 @ 100% external monitors.
    const std::vector<PhysicalMonitorInput> horizontal3 = {
        {
            .deviceName = "\\\\.\\DISPLAY1",
            .physicalBounds = {0, 0, 1920, 1080},
            .nativeDpiScale = 1.5,
            .isPrimary = true,
        },
        {
            .deviceName = "\\\\.\\DISPLAY2",
            .physicalBounds = {1920, 0, 1920, 1080},
            .nativeDpiScale = 1.0,
            .isPrimary = false,
        },
        {
            .deviceName = "\\\\.\\DISPLAY3",
            .physicalBounds = {3840, 0, 1920, 1080},
            .nativeDpiScale = 1.0,
            .isPrimary = false,
        },
    };

    // 1a. Exact device names -> 1-to-1 matched with matchedScreenName preserved.
    {
        const std::vector<QtScreenSnapshot> exactScreens = {
            {.name = "\\\\.\\DISPLAY1", .logicalGeometry = {0, 0, 1280, 720}, .devicePixelRatio = 1.5, .isPrimary = true},
            {.name = "\\\\.\\DISPLAY2", .logicalGeometry = {1920, 0, 1920, 1080}, .devicePixelRatio = 1.0, .isPrimary = false},
            {.name = "\\\\.\\DISPLAY3", .logicalGeometry = {3840, 0, 1920, 1080}, .devicePixelRatio = 1.0, .isPrimary = false},
        };
        const auto matches = matchPhysicalMonitorsToQtScreens(horizontal3, exactScreens);
        ok &= expect(matches.size() == 3U, "Exact 3-monitor match must return all 3 monitors");
        if (matches.size() == 3U) {
            ok &= expect(matches[0].screenIndex == 0 && matches[1].screenIndex == 1 &&
                             matches[2].screenIndex == 2,
                         "Exact 3-monitor match must assign distinct screens 0, 1, 2");
            ok &= expect(matches[2].descriptor.physicalBounds == PhysicalRect{3840, 0, 1920, 1080} &&
                             matches[2].descriptor.matchedScreenName == "\\\\.\\DISPLAY3",
                         "Monitor 3 must preserve exact physical bounds and matchedScreenName");
        }
    }

    // 1b. USB-C / DisplayLink dock rename (names differ + stitched logical coords 1280, 3200):
    //     Two identical 1920x1080 external displays must NEVER collide onto the same QScreen.
    {
        const std::vector<QtScreenSnapshot> dockScreens = {
            {.name = "Dock-Right-1080p", .logicalGeometry = {3200, 0, 1920, 1080}, .devicePixelRatio = 1.0, .isPrimary = false},
            {.name = "Laptop-Internal", .logicalGeometry = {0, 0, 1280, 720}, .devicePixelRatio = 1.5, .isPrimary = true},
            {.name = "Dock-Middle-1080p", .logicalGeometry = {1280, 0, 1920, 1080}, .devicePixelRatio = 1.0, .isPrimary = false},
        };
        const auto matches = matchPhysicalMonitorsToQtScreens(horizontal3, dockScreens);
        ok &= expect(matches.size() == 3U, "Renamed dock 3-monitor match must return all 3 monitors");
        if (matches.size() == 3U) {
            ok &= expect(matches[0].screenIndex == 1, "Primary monitor must match Laptop-Internal");
            ok &= expect(matches[1].screenIndex == 2, "Monitor 2 (x=1920) must match Dock-Middle-1080p");
            ok &= expect(matches[2].screenIndex == 0, "Monitor 3 (x=3840) must match Dock-Right-1080p");
            ok &= expect(matches[1].screenIndex != matches[2].screenIndex,
                         "Identical-resolution external monitors must get distinct 1-to-1 QScreens");
            ok &= expect(findBestQtScreenIndexForDescriptor(matches[2].descriptor, dockScreens) == 0,
                         "findBestQtScreenIndexForDescriptor must resolve Monitor 3 via matchedScreenName");
        }
    }

    // 2. Negative-X chain (-3840, -1920, 0) + mixed DPIs (100% / 125% / 150%) and CaptureSession ops.
    {
        const std::vector<PhysicalMonitorInput> negChain = {
            {.deviceName = "\\\\.\\DISPLAY3", .physicalBounds = {-3840, 0, 1920, 1080}, .nativeDpiScale = 1.0, .isPrimary = false},
            {.deviceName = "\\\\.\\DISPLAY2", .physicalBounds = {-1920, 0, 1920, 1080}, .nativeDpiScale = 1.25, .isPrimary = false},
            {.deviceName = "\\\\.\\DISPLAY1", .physicalBounds = {0, 0, 1920, 1080}, .nativeDpiScale = 1.5, .isPrimary = true},
        };
        const std::vector<QtScreenSnapshot> negScreens = {
            {.name = "Ext-FarLeft", .logicalGeometry = {-3840, 0, 1920, 1080}, .devicePixelRatio = 1.0, .isPrimary = false},
            {.name = "Ext-MidLeft", .logicalGeometry = {-1920, 0, 1536, 864}, .devicePixelRatio = 1.25, .isPrimary = false},
            {.name = "Primary-Right", .logicalGeometry = {0, 0, 1280, 720}, .devicePixelRatio = 1.5, .isPrimary = true},
        };
        const auto matches = matchPhysicalMonitorsToQtScreens(negChain, negScreens);
        ok &= expect(matches.size() == 3U && matches[0].screenIndex == 0 &&
                         matches[1].screenIndex == 1 && matches[2].screenIndex == 2,
                     "Negative-X 3-monitor mixed-DPI chain must match 1-to-1 by position and DPR");

        CaptureSession session;
        std::vector<MonitorDescriptor> descs;
        for (const auto& m : matches) {
            descs.push_back(m.descriptor);
        }
        ok &= expect(session.beginCapture() && session.onMonitorsCaptured(std::move(descs)),
                     "CaptureSession must accept all 3 monitors");
        ok &= expect(session.virtualBounds() == PhysicalRect{-3840, 0, 5760, 1080},
                     "3-monitor negative-X virtualBounds must cover [-3840..1920)");

        const MonitorDescriptor* farLeft = session.monitorAt({-3500, 500});
        ok &= expect(farLeft != nullptr && farLeft->id == "\\\\.\\DISPLAY3",
                     "monitorAt(-3500, 500) must resolve Monitor 3");

        const PhysicalRect selOnMon3{-3600, 200, 400, 300};
        const MonitorDescriptor* ownerMon = session.monitorForRect(selOnMon3);
        ok &= expect(ownerMon != nullptr && ownerMon->id == "\\\\.\\DISPLAY3",
                     "monitorForRect on Monitor 3 must resolve Monitor 3");

        // Clamping drag starting on Monitor 3 past left desktop edge clamps at -3840.
        session.beginDrag({-3500, 200}, 6);
        session.updateDrag({-4500, 500});
        session.endDrag();
        ok &= expect(session.selection() == PhysicalRect{-3840, 200, 340, 300},
                     "Selection drag on Monitor 3 must clamp cleanly at -3840");
    }

    // 3. L-shaped negative-Y + right-of-primary layout with renamed screens.
    {
        const std::vector<PhysicalMonitorInput> lShaped = {
            {.deviceName = "\\\\.\\DISPLAY1", .physicalBounds = {0, 0, 1920, 1080}, .nativeDpiScale = 1.5, .isPrimary = true},
            {.deviceName = "\\\\.\\DISPLAY2", .physicalBounds = {0, -1080, 1920, 1080}, .nativeDpiScale = 1.0, .isPrimary = false},
            {.deviceName = "\\\\.\\DISPLAY3", .physicalBounds = {1920, 0, 1920, 1080}, .nativeDpiScale = 1.0, .isPrimary = false},
        };
        const std::vector<QtScreenSnapshot> lScreens = {
            {.name = "RightMon", .logicalGeometry = {1920, 0, 1920, 1080}, .devicePixelRatio = 1.0, .isPrimary = false},
            {.name = "TopMon", .logicalGeometry = {0, -1080, 1920, 1080}, .devicePixelRatio = 1.0, .isPrimary = false},
            {.name = "CenterPrim", .logicalGeometry = {0, 0, 1280, 720}, .devicePixelRatio = 1.5, .isPrimary = true},
        };
        const auto matches = matchPhysicalMonitorsToQtScreens(lShaped, lScreens);
        ok &= expect(matches.size() == 3U && matches[0].screenIndex == 2 &&
                         matches[1].screenIndex == 1 && matches[2].screenIndex == 0,
                     "L-shaped negative-Y + right-of-primary 3 monitors must match 1-to-1");
    }

    // 4. Missing 3rd QScreen (3 Win32 physical monitors, Qt only knows 2 screens):
    //    Monitor 3 must get screenIndex == -1, exact physicalBounds & nativeDpiScale, never dropped.
    {
        const std::vector<PhysicalMonitorInput> threePhys = {
            {.deviceName = "\\\\.\\DISPLAY1", .physicalBounds = {0, 0, 1920, 1080}, .nativeDpiScale = 1.5, .isPrimary = true},
            {.deviceName = "\\\\.\\DISPLAY2", .physicalBounds = {1920, 0, 1920, 1080}, .nativeDpiScale = 1.0, .isPrimary = false},
            {.deviceName = "\\\\.\\DISPLAY3", .physicalBounds = {3840, 0, 2560, 1440}, .nativeDpiScale = 1.25, .isPrimary = false},
        };
        const std::vector<QtScreenSnapshot> twoScreens = {
            {.name = "\\\\.\\DISPLAY1", .logicalGeometry = {0, 0, 1280, 720}, .devicePixelRatio = 1.5, .isPrimary = true},
            {.name = "\\\\.\\DISPLAY2", .logicalGeometry = {1920, 0, 1920, 1080}, .devicePixelRatio = 1.0, .isPrimary = false},
        };
        const auto matches = matchPhysicalMonitorsToQtScreens(threePhys, twoScreens);
        ok &= expect(matches.size() == 3U, "Missing 3rd QScreen must still return all 3 physical monitors");
        if (matches.size() == 3U) {
            ok &= expect(matches[0].screenIndex == 0 && matches[1].screenIndex == 1 &&
                             matches[2].screenIndex == -1,
                         "Monitor 3 must remain unmatched (-1) instead of stealing Monitor 2's QScreen");
            ok &= expect(matches[2].descriptor.physicalBounds == PhysicalRect{3840, 0, 2560, 1440} &&
                             std::abs(matches[2].descriptor.devicePixelRatio - 1.25) < 0.01 &&
                             matches[2].descriptor.logicalBounds == LogicalRect{3840, 0, 2048, 1152},
                         "Unmatched Monitor 3 must preserve physicalBounds, nativeDpiScale 1.25, and synthesized logicalBounds");
            ok &= expect(findBestQtScreenIndexForDescriptor(matches[2].descriptor, twoScreens) == -1,
                         "Single-descriptor fallback must not map 1440p Monitor 3 onto 1080p Monitor 2");
        }
    }

    return ok;
}

bool testSubElementRetryAndFallback() {
    constexpr std::uintptr_t hwnd = 1;
    constexpr std::uintptr_t other = 2;
    constexpr PhysicalRect bounds{0, 0, 1000, 800};
    constexpr PhysicalRect list{100, 100, 800, 600};
    constexpr PhysicalRect group{100, 100, 800, 300};
    constexpr PhysicalRect row{100, 118, 800, 32};
    constexpr PhysicalPoint pt{250, 135};
    const std::vector<WindowCandidate> candidates{
        {hwnd, bounds}, {other, {-1000, 0, 900, 800}},
    };
    CaptureSession session;
    bool ok = expect(session.beginCapture() && session.onMonitorsCaptured(makeMixedDpiMonitors()),
                     "Retry fixture must enter Selecting");
    session.setWindowCandidates(candidates);

    // A cold root timeout can have neither Win32 nor UIA hits.
    SubElementScan empty(bounds, pt);
    empty.markIncomplete();
    session.mergeSubElementScan(hwnd, pt, std::move(empty).finish(bounds));
    ok &= expect(session.hasSubElementsForWindow(hwnd) && session.needsSubElementProbe(hwnd, pt),
                 "An empty timeout spends the initial attempt but allows a warm retry");
    session.mergeSubElementScan(hwnd, pt, {.subRects = {list},
                                            .resolvedRects = {list, bounds},
                                            .status = SubElementScanStatus::Incomplete});
    session.updateHoverWindow(pt);
    ok &= expect(session.hoveredWindowRect() == bounds && !session.needsSubElementProbe(hwnd, pt),
                 "Second timeout must stop chaining and restore the DWM hit");
    ok &= expect(!session.needsSubElementProbe(hwnd, {257, 135}) &&
                     session.needsSubElementProbe(hwnd, {258, 135}),
                 "Jitter must not restart retries, but eight physical pixels must");
    ok &= expect(session.needsSubElementProbe(other, {-500, 100}),
                 "A paused hover must never block a different HWND");
    session.updateHoverWindow({-500, 100});
    session.updateHoverWindow(pt);
    ok &= expect(session.needsSubElementProbe(hwnd, pt),
                 "Returning from another window must re-arm the original point");

    session.mergeSubElementsForWindow(hwnd, {list, group, row}, {row});
    const PhysicalPoint whitespace{250, 325};
    const PhysicalRect tentative{120, 300, 550, 70};
    const auto partial = [&]() {
        return SubElementScanResult{.subRects = {list, group, row, tentative},
                                    .resolvedRects = {group, tentative},
                                    .status = SubElementScanStatus::Incomplete};
    };
    session.mergeSubElementScan(hwnd, whitespace, partial());
    session.updateHoverWindow(whitespace);
    ok &= expect(session.hoveredWindowRect() == tentative &&
                     session.needsSubElementProbe(hwnd, whitespace),
                 "Partial descendants can preview without suppressing the retry");
    session.mergeSubElementScan(hwnd, whitespace, partial());
    session.updateHoverWindow(whitespace);
    ok &= expect(session.hoveredWindowRect() == group &&
                     !session.needsSubElementProbe(hwnd, whitespace),
                 "Dropping tentative geometry must preserve a previously complete group");
    ok &= expect(session.needsSubElementProbe(hwnd, {250, 350}),
                 "A retry pause must not resolve the entire group");
    session.updateHoverWindow(pt);
    ok &= expect(session.hoveredWindowRect() == row && !session.needsSubElementProbe(hwnd, pt),
                 "Overlapping partial hits must not remove a confirmed row or its resolution");

    session.mergeSubElementScan(hwnd, whitespace, {.subRects = {tentative},
                                                    .status = SubElementScanStatus::Unavailable});
    session.updateHoverWindow(pt);
    ok &= expect(session.hoveredWindowRect() == bounds && !session.needsSubElementProbe(hwnd, pt) &&
                     !session.needsSubElementProbe(hwnd, whitespace),
                 "Denial must suppress both cached and newly enumerated child HWNDs");
    session.setSubElementsForWindow(hwnd, {list});
    ok &= expect(session.needsSubElementProbe(hwnd, pt), "Replacement clears terminal state");

    session.setWindowCandidates(candidates);
    for (int i = 0; i < kMaxSubElementProbesPerWindow; ++i) {
        const PhysicalPoint moved{200 + i * 10, 135};
        ok &= expect(session.needsSubElementProbe(hwnd, moved), "Expected remaining probe budget");
        session.mergeSubElementScan(hwnd, moved, {.status = SubElementScanStatus::Incomplete});
    }
    ok &= expect(!session.needsSubElementProbe(hwnd, {600, 135}),
                 "Repeated movement must not bypass the per-window limit");
    session.cancel();
    ok &= expect(session.beginCapture() && session.onMonitorsCaptured(makeMixedDpiMonitors()),
                 "A new F1 must start a fresh session");
    session.setWindowCandidates(candidates);
    ok &= expect(!session.hasSubElementsForWindow(hwnd) && session.needsSubElementProbe(hwnd, pt),
                 "A new capture must start with the full initial budget");
    return ok;
}

bool testSubElementCoverageLimits() {
    constexpr PhysicalRect bounds{0, 0, 1000, 6000};
    constexpr PhysicalRect border{1, 1, 998, 5998};
    constexpr PhysicalPoint pt{250, 5135};
    bool ok = true;
    for (const bool pending : {false, true}) {
        SubElementScan scan(bounds, pt);
        for (int i = 0; i < kMaxSubElementExpandedNodes; ++i) {
            ok &= expect(scan.beginExpansion(), "All 64 expansions are usable");
            scan.finishExpansion(bounds);
        }
        if (pending) {
            ok &= expect(!scan.beginExpansion(), "A waiting 65th node must truncate the scan");
        }
        const auto result = std::move(scan).finish(border);
        const bool settled = std::find(result.resolvedRects.begin(), result.resolvedRects.end(),
                                       border) != result.resolvedRects.end();
        ok &= expect(pending ? result.status == SubElementScanStatus::Incomplete &&
                                   result.resolvedRects.empty()
                             : result.status == SubElementScanStatus::Complete && settled,
                     "Only a drained traversal may settle the one-pixel border");
    }

    SubElementScan late(bounds, pt);
    ok &= expect(late.beginExpansion(), "Late root read");
    late.finishExpansion(bounds);
    late.markIncomplete();
    ok &= expect(std::move(late).finish(border).resolvedRects.empty(),
                 "A late last provider call must invalidate earlier resolutions");

    SubElementScan deep(bounds, pt);
    ok &= expect(deep.beginExpansion(), "Depth limit fixture");
    const SubElementNodeInput pane{.rawBounds = {1, 1, 999, 5999}, .hasValidBounds = true};
    ok &= expect(!deep.inspectChild(pane, kMaxSubElementDepth).descendChildren &&
                     std::move(deep).finish(border).status == SubElementScanStatus::Incomplete,
                 "A depth-limited visible container is not a confirmed leaf");

    SubElementScan wrappers(bounds, pt);
    ok &= expect(wrappers.beginExpansion(), "Wrapper limit fixture");
    for (int i = 0; i < kMaxEmptyWrapperDescentsPerNode; ++i) {
        ok &= expect(wrappers.inspectChild({}, 1).descendChildren, "Allowed empty wrapper");
    }
    ok &= expect(!wrappers.inspectChild({}, 1).descendChildren &&
                     std::move(wrappers).finish(bounds).status == SubElementScanStatus::Incomplete,
                 "A dropped ninth wrapper must prevent blanket resolution");

    // The 513th row is omitted. The 514th is under the cursor and must survive
    // both the recording cap and cleanup after a subsequent empty timeout.
    SubElementScan large(bounds, pt);
    ok &= expect(large.beginExpansion(), "Large folder fixture");
    for (int i = 0; i < kMaxSubElementRecordedRects + 2; ++i) {
        const double y = i * 10.0;
        (void)large.inspectChild({.rawBounds = {100, y, 900, y + 10.0},
                                  .hasValidBounds = true,
                                  .uiaControlTypeId = 50007, .frameworkId = "DirectUI"}, 1);
    }
    large.finishExpansion(bounds);
    auto result = std::move(large).finish(bounds);
    ok &= expect(result.status == SubElementScanStatus::Incomplete && result.resolvedRects.empty() &&
                     result.subRects.size() == 513U,
                 "A dropped sibling must prevent resolving the list and preserve the cursor hit");
    CaptureSession session;
    ok &= expect(session.beginCapture() && session.onMonitorsCaptured({
                     MonitorDescriptor{.physicalBounds = bounds, .devicePixelRatio = 1.0}}),
                 "Large folder session");
    session.setWindowCandidates({{1, bounds}});
    session.mergeSubElementScan(1, pt, std::move(result));
    session.mergeSubElementScan(1, pt, {.status = SubElementScanStatus::Incomplete});
    session.updateHoverWindow(pt);
    ok &= expect(session.hoveredWindowRect() == PhysicalRect{100, 5130, 800, 10} &&
                     !session.needsSubElementProbe(1, pt) &&
                     session.needsSubElementProbe(1, {250, 5125}),
                 "Keep the overflow row visible, pause this point and allow the omitted sibling");
    return ok;
}

bool testPointPrunedDeepExplorerSubElementsAndIncrementalProbing() {
    bool ok = true;

    // 1. Atomic leaf policy check
    ok &= expect(isAtomicSubElementLeaf(50007, "DirectUI"), "DirectUI ListItem is atomic");
    ok &= expect(isAtomicSubElementLeaf(50007, "Win32"), "Win32 ListItem is atomic");
    ok &= expect(isAtomicSubElementLeaf(50007, ""), "Empty-framework ListItem is atomic");
    ok &= expect(!isAtomicSubElementLeaf(50007, "Chrome"), "Chrome ListItem card must remain expandable");
    ok &= expect(!isAtomicSubElementLeaf(50007, "XAML"), "XAML ListItem card must remain expandable");
    ok &= expect(!isAtomicSubElementLeaf(50026, "DirectUI"), "DirectUI Group (UIGroupItem) must remain expandable");
    ok &= expect(isAtomicSubElementLeaf(50000, "XAML"), "Button is atomic");
    ok &= expect(isAtomicSubElementLeaf(50020, "DirectUI"), "Text is atomic");

    // 2. Simulated deep Windows 11 Tabbed + Grouped File Explorer tree on negative-X monitor:
    //    Depth 0 CabinetWClass -> Depth 1 (TabBar, CommandBar, 350-item Corporate NavPane,
    //    ShellTabWindowClass) -> Depth 2 DUIView -> Depth 3 empty {0,0,0,0} offscreen XAML wrapper ->
    //    Depth 4 DirectUIHWND -> Depth 5 CtrlNotifySink -> Depth 6 SHELLDLL_DefView ->
    //    Depth 7 UIItemsView -> Depth 8 UIGroupItem 1 & 2 -> Depth 9 UIItem individual files!
    struct FakeUiaNode {
        RawSubElementRect bounds;
        bool hasValidBounds = true;
        bool isOffscreen = false;
        int controlType = 50033; // Pane
        std::string framework = "DirectUI";
        std::vector<FakeUiaNode> children;
    };

    const PhysicalRect winBounds{-3840, 0, 1920, 1080};
    const auto toRaw = [](const PhysicalRect& r) {
        return RawSubElementRect{
            static_cast<double>(r.left()),
            static_cast<double>(r.top()),
            static_cast<double>(r.right()),
            static_cast<double>(r.bottom()),
        };
    };

    const PhysicalRect tabBarRect{-3840, 0, 1920, 44};
    const PhysicalRect cmdBarRect{-3840, 44, 1920, 96};
    const PhysicalRect navPaneRect{-3840, 140, 300, 940};
    const PhysicalRect fileListRect{-3540, 140, 1620, 940};
    const PhysicalRect group1Rect{-3530, 160, 1590, 300};
    const PhysicalRect group2Rect{-3530, 480, 1590, 300};
    const PhysicalRect file1A{-3520, 190, 1560, 32};
    const PhysicalRect file1B{-3520, 226, 1560, 32};
    const PhysicalRect file1C{-3520, 262, 1560, 32};
    const PhysicalRect file2A{-3520, 510, 1560, 32};

    FakeUiaNode root{.bounds = toRaw(winBounds)};

    // Tab bar with 20 tab buttons
    FakeUiaNode tabBar{.bounds = toRaw(tabBarRect)};
    for (int i = 0; i < 20; ++i) {
        tabBar.children.push_back(FakeUiaNode{
            .bounds = toRaw({-3830 + i * 90, 4, 84, 36}),
            .controlType = 50019,
            .framework = "XAML",
        });
    }
    root.children.push_back(std::move(tabBar));

    // Command bar with 40 toolbar buttons
    FakeUiaNode cmdBar{.bounds = toRaw(cmdBarRect)};
    for (int i = 0; i < 40; ++i) {
        cmdBar.children.push_back(FakeUiaNode{
            .bounds = toRaw({-3830 + i * 44, 52, 40, 40}),
            .controlType = 50000,
            .framework = "XAML",
        });
    }
    root.children.push_back(std::move(cmdBar));

    // Corporate Navigation Pane with 350 OneDrive / SharePoint synced folders (would previously
    // exhaust kMaxVisitedNodes = 400 before UIItemsView was ever reached!)
    FakeUiaNode navPane{.bounds = toRaw(navPaneRect)};
    for (int i = 0; i < 350; ++i) {
        navPane.children.push_back(FakeUiaNode{
            .bounds = toRaw({-3830, 150 + (i % 30) * 28, 280, 24}),
            .controlType = 50024, // TreeItem
            .framework = "Win32",
        });
    }
    root.children.push_back(std::move(navPane));

    // Deep File List branch (Depth 1..9) including Depth 3 zero-rect isOffscreen=true wrapper!
    FakeUiaNode group1{.bounds = toRaw(group1Rect), .controlType = 50026};
    group1.children.push_back(FakeUiaNode{.bounds = toRaw(file1A), .controlType = 50007, .framework = "DirectUI"});
    group1.children.push_back(FakeUiaNode{.bounds = toRaw(file1B), .controlType = 50007, .framework = "DirectUI"});
    group1.children.push_back(FakeUiaNode{.bounds = toRaw(file1C), .controlType = 50007, .framework = "DirectUI"});

    FakeUiaNode group2{.bounds = toRaw(group2Rect), .controlType = 50026};
    group2.children.push_back(FakeUiaNode{.bounds = toRaw(file2A), .controlType = 50007, .framework = "DirectUI"});

    FakeUiaNode uiItemsView{.bounds = toRaw(fileListRect), .controlType = 50008}; // List
    uiItemsView.children.push_back(std::move(group1));
    uiItemsView.children.push_back(std::move(group2));

    FakeUiaNode shellDefView{.bounds = toRaw(fileListRect)};
    shellDefView.children.push_back(std::move(uiItemsView));

    FakeUiaNode ctrlNotifySink{.bounds = toRaw(fileListRect)};
    ctrlNotifySink.children.push_back(std::move(shellDefView));

    FakeUiaNode directUiHwnd{.bounds = toRaw(winBounds)};
    directUiHwnd.children.push_back(std::move(ctrlNotifySink));

    // Critical Bug 2 trap: empty {0,0,0,0} layout wrapper reporting isOffscreen == true!
    FakeUiaNode emptyOffscreenWrapper{
        .bounds = {0.0, 0.0, 0.0, 0.0},
        .hasValidBounds = true,
        .isOffscreen = true,
        .controlType = 50033,
        .framework = "XAML",
    };
    emptyOffscreenWrapper.children.push_back(std::move(directUiHwnd));

    FakeUiaNode duiView{.bounds = toRaw(winBounds)};
    duiView.children.push_back(std::move(emptyOffscreenWrapper));

    FakeUiaNode shellTab{.bounds = toRaw(winBounds)};
    shellTab.children.push_back(std::move(duiView));

    root.children.push_back(std::move(shellTab));

    // Only the tree and interruption point are simulated. Coverage decisions
    // and resolution use the production accumulator.
    const auto runSimulatedProbe = [&](PhysicalPoint cursorPt,
                                       PhysicalRect probeTargetRect,
                                       int& outExpandedNodes,
                                       int stopAfter = kMaxSubElementExpandedNodes) {
        struct QItem {
            const FakeUiaNode* node = nullptr;
            int depth = 0;
            PhysicalRect clippedRect;
        };
        std::deque<QItem> primaryQ;
        std::deque<QItem> emptyQ;
        primaryQ.push_back({&root, 0, winBounds});

        SubElementScan scan(winBounds, cursorPt);
        outExpandedNodes = 0;
        while (!primaryQ.empty() || !emptyQ.empty()) {
            if (outExpandedNodes == stopAfter) {
                scan.markIncomplete();
                break;
            }
            if (!scan.beginExpansion()) {
                break;
            }
            QItem cur;
            if (!primaryQ.empty()) {
                cur = primaryQ.front();
                primaryQ.pop_front();
            } else {
                cur = emptyQ.front();
                emptyQ.pop_front();
            }
            ++outExpandedNodes;

            for (const FakeUiaNode& child : cur.node->children) {
                const SubElementNodeInput in{
                    .rawBounds = child.bounds,
                    .hasValidBounds = child.hasValidBounds,
                    .isOffscreen = child.isOffscreen,
                    .uiaControlTypeId = child.controlType,
                    .frameworkId = child.framework,
                };
                const auto decision = scan.inspectChild(in, cur.depth + 1);
                if (decision.descendChildren) {
                    auto& queue = decision.isEmptyWrapper ? emptyQ : primaryQ;
                    queue.push_back({&child, cur.depth + 1, decision.clippedRect});
                }
            }
            scan.finishExpansion(cur.clippedRect);
        }
        return std::move(scan).finish(probeTargetRect);
    };

    // Setup CaptureSession on negative-X monitor with Explorer window + elevated UIPI window.
    CaptureSession session;
    ok &= expect(session.beginCapture(), "beginCapture must succeed for Explorer probe test");
    ok &= expect(session.onMonitorsCaptured({
                     MonitorDescriptor{
                         .id = "\\\\.\\DISPLAY3",
                         .physicalBounds = {-3840, 0, 1920, 1080},
                         .logicalBounds = {-3840, 0, 1920, 1080},
                         .devicePixelRatio = 1.0,
                         .isPrimary = false,
                     },
                     MonitorDescriptor{
                         .id = "\\\\.\\DISPLAY1",
                         .physicalBounds = {0, 0, 1920, 1080},
                         .logicalBounds = {0, 0, 1280, 720},
                         .devicePixelRatio = 1.5,
                         .isPrimary = true,
                     },
                 }),
                 "onMonitorsCaptured must succeed for Explorer probe test");
    constexpr std::uintptr_t kExplorerHwnd = 0xE001;
    constexpr std::uintptr_t kElevatedHwnd = 0xE002;
    const PhysicalRect elevatedBounds{100, 100, 800, 600};
    session.setWindowCandidates({
        WindowCandidate{.nativeHandle = kExplorerHwnd, .bounds = winBounds},
        WindowCandidate{.nativeHandle = kElevatedHwnd, .bounds = elevatedBounds},
    });

    // Probe 1: cursor over file1C (Depth 9) on negative-X monitor.
    const PhysicalPoint ptFile1C{-3200, 275};
    ok &= expect(session.needsSubElementProbe(kExplorerHwnd, ptFile1C),
                 "Unprobed Explorer window must request initial probe");
    // Depth 5 has just queued depth 6. Both wrappers and UIItemsView share fileListRect.
    int coldExpanded = 0;
    auto cold = runSimulatedProbe(ptFile1C, winBounds, coldExpanded, 6);
    ok &= expect(cold.status == SubElementScanStatus::Incomplete && cold.resolvedRects.empty(),
                 "No parent resolutions may escape a truncated scan");
    // Even stale resolutions from a provider must be ignored on incomplete results.
    cold.resolvedRects = {winBounds, fileListRect};
    session.mergeSubElementScan(kExplorerHwnd, ptFile1C, std::move(cold));
    ok &= expect(coldExpanded == 6 && session.updateHoverWindow(ptFile1C) &&
                     session.hoveredWindowRect() == fileListRect,
                 "Cold probe must stop on the list before reaching any row");
    ok &= expect(session.needsSubElementProbe(kExplorerHwnd, ptFile1C),
                 "Partial traversal of equal-sized Explorer wrappers must allow a stationary retry");
    int expanded1 = 0;
    auto first = runSimulatedProbe(
        ptFile1C, session.subElementProbeTargetRect(kExplorerHwnd, ptFile1C), expanded1);
    ok &= expect(expanded1 < 25,
                 "Point-pruned probe must visit < 25 nodes despite 350 NavPane + 60 toolbar siblings");

    session.mergeSubElementScan(kExplorerHwnd, ptFile1C, std::move(first));
    ok &= expect(session.updateHoverWindow(ptFile1C), "Hover must update after merge");
    ok &= expect(session.hoveredWindowRect() == file1C,
                 "Depth-9 File Explorer UIItem file1C (past empty offscreen wrapper) must be highlighted, not whole file list");

    // Moving to sibling file1A in Group 1: already discovered & resolved -> 0 extra probes!
    const PhysicalPoint ptFile1A{-3200, 200};
    ok &= expect(!session.needsSubElementProbe(kExplorerHwnd, ptFile1A),
                 "Sibling file1A already resolved in Group 1 must require zero extra probes");
    ok &= expect(session.updateHoverWindow(ptFile1A) && session.hoveredWindowRect() == file1A,
                 "Hovering sibling file1A must immediately highlight file1A");

    // Tab cycling up to group1Rect must be preserved when a no-op merge adds zero new rects.
    ok &= expect(session.cycleHoverHierarchy() && session.hoveredWindowRect() == group1Rect,
                 "Tab on file1A must step up to group1Rect");
    session.mergeSubElementsForWindow(kExplorerHwnd, {file1A}, {file1A});
    ok &= expect(session.hoveredWindowRect() == group1Rect,
                 "Merge adding zero new rects must preserve Tab ancestor cycling state");

    // Moving to Group 2 (unprobed sibling container): triggers targeted probe 2!
    const PhysicalPoint ptFile2A{-3200, 520};
    ok &= expect(session.needsSubElementProbe(kExplorerHwnd, ptFile2A),
                 "Moving into unprobed Group 2 must request incremental point-pruned probe");
    ok &= expect(session.subElementProbeTargetRect(kExplorerHwnd, ptFile2A) == group2Rect,
                 "Incremental probe target for Group 2 must be group2Rect");
    int expanded2 = 0;
    session.mergeSubElementScan(kExplorerHwnd, ptFile2A,
                                runSimulatedProbe(ptFile2A, group2Rect, expanded2));
    ok &= expect(session.updateHoverWindow(ptFile2A) && session.hoveredWindowRect() == file2A,
                 "Incremental probe 2 must highlight individual file2A inside Group 2");
    ok &= expect(!session.needsSubElementProbe(kExplorerHwnd, ptFile2A),
                 "Resolved file2A must require zero further probes");

    // Safeguard 2: 1-px Win32 vs. UIA border mismatch (e.g., EnumChildWindows SHELLDLL_DefView
    // 1 px smaller than UIA UIItemsView) while hovering empty whitespace inside file list.
    const PhysicalRect shellDefView1PxSmaller{-3539, 141, 1618, 938};
    session.mergeSubElementsForWindow(kExplorerHwnd, {shellDefView1PxSmaller}, {});
    const PhysicalPoint ptEmptySpace{-3200, 950};
    ok &= expect(session.subElementProbeTargetRect(kExplorerHwnd, ptEmptySpace) == shellDefView1PxSmaller,
                 "Empty space probe target is 1-px smaller EnumChildWindows rect");
    ok &= expect(session.needsSubElementProbe(kExplorerHwnd, ptEmptySpace),
                 "Unresolved 1-px smaller border rect probes once");
    int expandedEmpty = 0;
    session.mergeSubElementScan(kExplorerHwnd, ptEmptySpace,
                                runSimulatedProbe(ptEmptySpace, shellDefView1PxSmaller, expandedEmpty));
    ok &= expect(!session.needsSubElementProbe(kExplorerHwnd, ptEmptySpace),
                 "Safeguard 2: normal probe finding no smaller unresolved rect must mark 1-px border rect resolved (0 redundant re-probes)");

    // UIPI elevated window: failed UIA marks windowBounds resolved -> 0 retries.
    const PhysicalPoint ptElevated{300, 300};
    ok &= expect(session.needsSubElementProbe(kElevatedHwnd, ptElevated),
                 "Elevated window initially needs probe");
    session.mergeSubElementsForWindow(kElevatedHwnd, {}, {elevatedBounds});
    ok &= expect(!session.needsSubElementProbe(kElevatedHwnd, ptElevated),
                 "UIPI elevated window with windowBounds marked resolved must never retry");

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
    allPassed &= testThreeMonitorMixedDpiMatchingAndCaptureSession();
    allPassed &= testSubElementRetryAndFallback();
    allPassed &= testSubElementCoverageLimits();
    allPassed &= testPointPrunedDeepExplorerSubElementsAndIncrementalProbing();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All CaptureSession, MonitorScreenMatcher, SubElement, and M2 AppSettings tests passed.\n";
    return EXIT_SUCCESS;
}
