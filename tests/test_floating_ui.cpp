#include "core/capture/FloatingUiPlacement.h"

#include <cstdlib>
#include <iostream>

namespace {

using namespace aidiediepaste::core;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

bool testTooltipCenteredBelowDefault() {
    bool ok = true;
    const LogicalRect monitor{0, 0, 1920, 1080};
    const LogicalRect anchor{500, 400, 30, 30};

    const LogicalPoint pos = computeTooltipPosition(anchor, 120, 28, monitor, 6, 6);
    // Center X: 500 + (30 - 120) / 2 = 455
    // Below Y:  (400 + 30) + 6 = 436
    ok &= expect(pos == LogicalPoint{455, 436},
                 "Tooltip should center horizontally below anchor with 6px gap");
    return ok;
}

bool testTooltipFlipAboveNearBottomEdge() {
    bool ok = true;
    const LogicalRect monitor{0, 0, 1920, 1080};
    const LogicalRect anchor{500, 1042, 30, 30};

    // Below would be 1072 + 6 = 1078, bottom = 1106 > 1080 - 6 => flips above:
    // Above Y = 1042 - 28 - 6 = 1008
    const LogicalPoint pos = computeTooltipPosition(anchor, 120, 28, monitor, 6, 6);
    ok &= expect(pos == LogicalPoint{455, 1008},
                 "Tooltip near bottom edge should flip cleanly above anchor");
    return ok;
}

bool testTooltipClampLeftAndRightEdges() {
    bool ok = true;
    const LogicalRect monitor{0, 0, 1920, 1080};

    const LogicalRect leftAnchor{2, 200, 30, 30};
    const LogicalPoint leftPos = computeTooltipPosition(leftAnchor, 160, 28, monitor, 6, 6);
    ok &= expect(leftPos == LogicalPoint{6, 236},
                 "Tooltip overflowing left edge must clamp to monitor left + margin");

    const LogicalRect rightAnchor{1885, 200, 30, 30};
    const LogicalPoint rightPos = computeTooltipPosition(rightAnchor, 160, 28, monitor, 6, 6);
    // maxX = 1920 - 160 - 6 = 1754
    ok &= expect(rightPos == LogicalPoint{1754, 236},
                 "Tooltip overflowing right edge must clamp to monitor right - width - margin");
    return ok;
}

bool testTooltipNegativeSecondaryMonitorBounds() {
    bool ok = true;
    // Secondary monitor positioned left & slightly above primary monitor.
    const LogicalRect monitor{-1920, -200, 1920, 1080};

    // Near left edge of secondary monitor
    const LogicalRect leftAnchor{-1916, 100, 30, 30};
    const LogicalPoint leftPos = computeTooltipPosition(leftAnchor, 140, 28, monitor, 6, 6);
    ok &= expect(leftPos == LogicalPoint{-1914, 136},
                 "Negative-coordinate monitor must clamp left edge to -1920 + 6");

    // Near bottom-right corner of secondary monitor (bottom == 880, right == 0)
    const LogicalRect bottomRightAnchor{-35, 845, 30, 30};
    const LogicalPoint brPos = computeTooltipPosition(bottomRightAnchor, 140, 28, monitor, 6, 6);
    // maxX = 0 - 140 - 6 = -146; flip above Y = 845 - 28 - 6 = 811
    ok &= expect(brPos == LogicalPoint{-146, 811},
                 "Negative-coordinate monitor must flip above and clamp right edge cleanly");
    return ok;
}

bool testTooltipTightMonitorVerticalClamp() {
    bool ok = true;
    const LogicalRect tinyMonitor{0, 0, 200, 60};
    const LogicalRect anchor{80, 20, 30, 30};
    const LogicalPoint pos = computeTooltipPosition(anchor, 120, 28, tinyMonitor, 6, 6);
    // Below (56 + 28 > 54) flips above (20 - 28 - 6 = -14), clamped to minY = 6.
    ok &= expect(pos.y == 6, "Vertical clamp must keep tooltip inside monitor top margin");
    ok &= expect(pos.x >= 6 && pos.x + 120 <= 194,
                 "Horizontal clamp must keep tooltip inside monitor margins");
    return ok;
}

bool testHoverTimingInitialSessionWithinGraceWindow() {
    bool ok = true;
    TooltipHoverState state;
    ok &= expect(!state.isVisible(), "Initial hover state must not be visible");
    ok &= expect(!state.lastHideTimestampMs().has_value(),
                 "Initial lastHideTimestampMs must be std::nullopt");

    // Safeguard 2: hovering within the first 280 ms of a fresh capture session
    // MUST still require the full 700 ms initial dwell delay.
    ok &= expect(state.delayForHover(0) == 700, "Hover at t=0 ms must require 700 ms dwell");
    ok &= expect(state.delayForHover(50) == 700, "Hover at t=50 ms must require 700 ms dwell");
    ok &= expect(state.delayForHover(200) == 700, "Hover at t=200 ms must require 700 ms dwell");
    ok &= expect(state.delayForHover(280) == 700, "Hover at t=280 ms must require 700 ms dwell");
    return ok;
}

bool testHoverTimingQuickSweepNeverStartsGraceWindow() {
    bool ok = true;
    TooltipHoverState state;

    // User sweeps quickly over bar without completing 700 ms dwell, then leaves.
    state.onLeaveBar(350);
    ok &= expect(!state.lastHideTimestampMs().has_value(),
                 "Leaving bar before tooltip was ever shown must not record grace timestamp");
    ok &= expect(state.delayForHover(400) == 700,
                 "Re-entering shortly after a quick sweep must still wait 700 ms");
    return ok;
}

bool testHoverTimingActiveAndGraceWindowTransitions() {
    bool ok = true;
    TooltipHoverState state;

    state.onShown();
    ok &= expect(state.isVisible(), "State must be visible after onShown()");
    ok &= expect(state.delayForHover(1000) == 0,
                 "Switching to adjacent button while tooltip is visible must be immediate (0 ms)");

    state.onLeaveBar(1200);
    ok &= expect(!state.isVisible(), "State must not be visible after onLeaveBar()");
    ok &= expect(state.lastHideTimestampMs().has_value() && *state.lastHideTimestampMs() == 1200,
                 "onLeaveBar from visible state must record timestamp");

    ok &= expect(state.delayForHover(1200) == 0, "Immediate re-entry at dt=0 ms uses grace window");
    ok &= expect(state.delayForHover(1400) == 0, "Re-entry at dt=200 ms uses grace window");
    ok &= expect(state.delayForHover(1480) == 0,
                 "Re-entry at dt=280 ms boundary still uses grace window");
    ok &= expect(state.delayForHover(1481) == 700,
                 "Re-entry past 280 ms grace window must reset to 700 ms dwell");
    ok &= expect(state.delayForHover(1100) == 700,
                 "Non-monotonic timestamp < lastHideTimestampMs must not grant grace window");
    return ok;
}

bool testHoverTimingImmediateDismissResetsGraceWindow() {
    bool ok = true;
    TooltipHoverState state;

    state.onShown();
    state.onImmediateDismiss();
    ok &= expect(!state.isVisible(), "Immediate dismiss must hide state");
    ok &= expect(!state.lastHideTimestampMs().has_value(),
                 "Immediate dismiss must reset lastHideTimestampMs to std::nullopt");
    ok &= expect(state.delayForHover(100) == 700,
                 "Hover after immediate dismiss must require full 700 ms dwell (t=100)");
    ok &= expect(state.delayForHover(1500) == 700,
                 "Hover after immediate dismiss must require full 700 ms dwell (t=1500)");
    return ok;
}

bool testDropdownPositionPlacementAndFlip() {
    bool ok = true;
    const LogicalRect monitor{0, 0, 1920, 1080};

    // 1. Default left-aligned below trigger button
    const LogicalRect trigger{400, 300, 46, 22};
    const LogicalPoint below = computeDropdownPosition(trigger, 152, 120, monitor, 4, 6);
    ok &= expect(below == LogicalPoint{400, 326},
                 "Dropdown should left-align below trigger with 4px gap");

    // 2. Bottom-edge flip above trigger
    const LogicalRect bottomTrigger{400, 1040, 46, 22};
    // Below: 1062 + 4 + 120 = 1186 > 1074 => flip above: 1040 - 120 - 4 = 916
    const LogicalPoint flipped = computeDropdownPosition(bottomTrigger, 152, 120, monitor, 4, 6);
    ok &= expect(flipped == LogicalPoint{400, 916},
                 "Dropdown near bottom edge must flip above trigger");

    // 3. Right-edge clamp
    const LogicalRect rightTrigger{1860, 300, 46, 22};
    // maxX = 1920 - 152 - 6 = 1762
    const LogicalPoint clampedR = computeDropdownPosition(rightTrigger, 152, 120, monitor, 4, 6);
    ok &= expect(clampedR == LogicalPoint{1762, 326},
                 "Dropdown near right edge must clamp inside monitor margin");

    // 4. Negative-coordinate secondary monitor bottom-right flip & clamp
    const LogicalRect negMonitor{-1920, -200, 1920, 1080};
    const LogicalRect negTrigger{-60, 840, 46, 22};
    // maxX = 0 - 152 - 6 = -158; bottom = 880, below overflows => flip above: 840 - 120 - 4 = 716
    const LogicalPoint negPos = computeDropdownPosition(negTrigger, 152, 120, negMonitor, 4, 6);
    ok &= expect(negPos == LogicalPoint{-158, 716},
                 "Dropdown on negative-coordinate secondary monitor must flip and clamp cleanly");
    return ok;
}

} // namespace

int main() {
    bool allPassed = true;
    allPassed &= testTooltipCenteredBelowDefault();
    allPassed &= testTooltipFlipAboveNearBottomEdge();
    allPassed &= testTooltipClampLeftAndRightEdges();
    allPassed &= testTooltipNegativeSecondaryMonitorBounds();
    allPassed &= testTooltipTightMonitorVerticalClamp();
    allPassed &= testHoverTimingInitialSessionWithinGraceWindow();
    allPassed &= testHoverTimingQuickSweepNeverStartsGraceWindow();
    allPassed &= testHoverTimingActiveAndGraceWindowTransitions();
    allPassed &= testHoverTimingImmediateDismissResetsGraceWindow();
    allPassed &= testDropdownPositionPlacementAndFlip();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All floating UI placement & hover timing tests passed.\n";
    return EXIT_SUCCESS;
}
