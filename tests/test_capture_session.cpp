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

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool allPassed = true;
    allPassed &= testStateMachineAndNegativeVirtualBounds();
    allPassed &= testDragCreateMoveAndTwoStepClear();
    allPassed &= testAllEightResizeHandlesAndEdgeFlip();
    allPassed &= testExtendedAppSettingsSchema();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All CaptureSession and M2 AppSettings tests passed.\n";
    return EXIT_SUCCESS;
}
