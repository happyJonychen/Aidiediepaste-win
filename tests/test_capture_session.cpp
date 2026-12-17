#include "core/capture/CaptureSession.h"
#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"

#include <QCoreApplication>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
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
    session.setWindowCandidates({topDialog, bgWindow, leftMonitorApp});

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
    session.setWindowCandidates({smallWindow, maximizedPrimary});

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

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All CaptureSession and M2 AppSettings tests passed.\n";
    return EXIT_SUCCESS;
}
