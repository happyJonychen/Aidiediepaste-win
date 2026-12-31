#include "core/capture/CaptureKeyRouting.h"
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

bool testCapturePopupMousePressRouting() {
    bool ok = true;

    // 1. When no popup is open, every target passes through untouched.
    ok &= expect(routeCapturePopupMousePress(false, CapturePopupMouseTarget::PopupSurface) ==
                     CapturePopupMouseDecision::NoPopupOpen,
                 "Closed popup must return NoPopupOpen for PopupSurface");
    ok &= expect(routeCapturePopupMousePress(false, CapturePopupMouseTarget::ActiveTrigger) ==
                     CapturePopupMouseDecision::NoPopupOpen,
                 "Closed popup must return NoPopupOpen for ActiveTrigger");
    ok &= expect(routeCapturePopupMousePress(false, CapturePopupMouseTarget::OverlayCanvas) ==
                     CapturePopupMouseDecision::NoPopupOpen,
                 "Closed popup must return NoPopupOpen for OverlayCanvas");
    ok &= expect(routeCapturePopupMousePress(false, CapturePopupMouseTarget::OtherToolbarOrApp) ==
                     CapturePopupMouseDecision::NoPopupOpen,
                 "Closed popup must return NoPopupOpen for OtherToolbarOrApp");

    // 2. Open popup: Pass-1 QWidgetWindow* or Pass-2 QWidget* inside popup MUST NOT dismiss popup.
    ok &= expect(routeCapturePopupMousePress(true, CapturePopupMouseTarget::PopupSurface) ==
                     CapturePopupMouseDecision::KeepPopupAndPass,
                 "Click on popup surface (Pass-1 QWidgetWindow* or Pass-2 QWidget*) must keep popup open");

    // 3. Open popup: Pass-1 styleBar QWidgetWindow* hit on active trigger or Pass-2 trigger click
    //    MUST NOT dismiss on press so button clicked() cleanly toggles popup closed without bounce.
    ok &= expect(routeCapturePopupMousePress(true, CapturePopupMouseTarget::ActiveTrigger) ==
                     CapturePopupMouseDecision::KeepPopupAndPass,
                 "Click on active popup trigger must keep popup open for toggle-on-release");

    // 4. Open popup: click on capture canvas (Pass-1 overlay QWidgetWindow* or Pass-2 overlay)
    //    MUST dismiss popup AND absorb the press (preventing stray stroke or deselection).
    ok &= expect(routeCapturePopupMousePress(true, CapturePopupMouseTarget::OverlayCanvas) ==
                     CapturePopupMouseDecision::DismissAndAbsorb,
                 "Click on capture overlay canvas must dismiss popup and absorb event");

    // 5. Open popup: click on another toolbar or style-bar control MUST dismiss popup AND pass
    //    through so the clicked swatch / thickness / action executes in a single click.
    ok &= expect(routeCapturePopupMousePress(true, CapturePopupMouseTarget::OtherToolbarOrApp) ==
                     CapturePopupMouseDecision::DismissAndPassThrough,
                 "Click on another toolbar control must dismiss popup and pass event through");

    return ok;
}

bool testStyleBarNumericInputKeyRouting() {
    bool ok = true;

    // 1. Numeric input open (InlineTextEditor CLOSED):
    //    Digits, Backspace, Delete, Enter, Esc targeted at StyleBarNumericInput MUST pass to widget.
    for (const bool isEsc : {false, true}) {
        for (const bool isEnter : {false, true}) {
            const auto d = routeCaptureKeyPress(InlineTextKeyRoutingInput{
                .hasActiveInlineText = false,
                .inlineTextHasFocus = false,
                .target = CaptureKeyEventTarget::StyleBarNumericInput,
                .isEscape = isEsc,
                .isReturnOrEnter = isEnter,
                .isCtrlOnly = false,
                .hasActiveStyleBarNumericInput = true,
            });
            ok &= expect(d == CaptureKeyRouteDecision::PassToWidget,
                         "Keys targeted at StyleBarNumericInput must always pass directly to QLineEdit");
        }
    }

    // 2. Numeric input open WHILE InlineTextEditor is ALSO open:
    //    StyleBarNumericInput MUST take priority over InlineTextEditor (never stolen back!).
    const auto whileInlineOpen = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = true,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::StyleBarNumericInput,
        .isEscape = false,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
        .hasActiveStyleBarNumericInput = true,
    });
    ok &= expect(whileInlineOpen == CaptureKeyRouteDecision::PassToWidget,
                 "StyleBarNumericInput must take key priority even while InlineTextEditor is open");

    // 3. Focus drifted to another capture window while numeric input is active:
    //    Esc cancels numeric input only, Enter commits numeric input only, other keys are consumed
    //    (NEVER returns HandleCaptureShortcuts so Delete/Enter/Esc cannot mutate or close capture).
    ok &= expect(routeCaptureKeyPress(InlineTextKeyRoutingInput{
                     .hasActiveInlineText = false,
                     .inlineTextHasFocus = false,
                     .target = CaptureKeyEventTarget::OtherCaptureObject,
                     .isEscape = true,
                     .isReturnOrEnter = false,
                     .isCtrlOnly = false,
                     .hasActiveStyleBarNumericInput = true,
                 }) == CaptureKeyRouteDecision::CancelStyleBarNumericInput,
                 "Drifted Esc while numeric input active must cancel numeric input only");
    ok &= expect(routeCaptureKeyPress(InlineTextKeyRoutingInput{
                     .hasActiveInlineText = false,
                     .inlineTextHasFocus = false,
                     .target = CaptureKeyEventTarget::OtherCaptureObject,
                     .isEscape = false,
                     .isReturnOrEnter = true,
                     .isCtrlOnly = false,
                     .hasActiveStyleBarNumericInput = true,
                 }) == CaptureKeyRouteDecision::CommitStyleBarNumericInput,
                 "Drifted Enter while numeric input active must commit numeric input only");
    ok &= expect(routeCaptureKeyPress(InlineTextKeyRoutingInput{
                     .hasActiveInlineText = false,
                     .inlineTextHasFocus = false,
                     .target = CaptureKeyEventTarget::OtherCaptureObject,
                     .isEscape = false,
                     .isReturnOrEnter = false,
                     .isCtrlOnly = false,
                     .hasActiveStyleBarNumericInput = true,
                 }) == CaptureKeyRouteDecision::ConsumeWithoutAction,
                 "Drifted keys (e.g. Delete/Backspace) while numeric input active must not trigger capture shortcuts");

    // 4. Both numeric input and InlineTextEditor closed -> normal capture shortcuts active.
    ok &= expect(routeCaptureKeyPress(InlineTextKeyRoutingInput{
                     .hasActiveInlineText = false,
                     .inlineTextHasFocus = false,
                     .target = CaptureKeyEventTarget::OtherCaptureObject,
                     .isEscape = false,
                     .isReturnOrEnter = true,
                     .isCtrlOnly = false,
                     .hasActiveStyleBarNumericInput = false,
                 }) == CaptureKeyRouteDecision::HandleCaptureShortcuts,
                 "Normal capture shortcuts resume once numeric input and InlineTextEditor are closed");

    return ok;
}

bool testStyleBarHexInputKeyRouting() {
    bool ok = true;

    // 1. Hex input open (Pass-1 QWidgetWindow* or Pass-2 QLineEdit targeted at StyleBarHexInput):
    //    Enter, Esc, Backspace, Delete, Ctrl+V, Ctrl+C, Ctrl+A MUST pass directly to QLineEdit.
    for (const bool isEsc : {false, true}) {
        for (const bool isEnter : {false, true}) {
            for (const bool isCtrl : {false, true}) {
                const auto d = routeCaptureKeyPress(InlineTextKeyRoutingInput{
                    .hasActiveInlineText = false,
                    .inlineTextHasFocus = false,
                    .target = CaptureKeyEventTarget::StyleBarHexInput,
                    .isEscape = isEsc,
                    .isReturnOrEnter = isEnter,
                    .isCtrlOnly = isCtrl,
                    .hasActiveStyleBarNumericInput = false,
                    .hasActiveStyleBarHexInput = true,
                });
                ok &= expect(d == CaptureKeyRouteDecision::PassToWidget,
                             "All keys targeted at StyleBarHexInput must pass directly to QLineEdit");
            }
        }
    }

    // 2. Hex input open WHILE both InlineTextEditor and CaptureOcrPanel are ALSO open:
    //    StyleBarHexInput MUST take priority (never stolen back by InlineTextEditor or OcrPanel).
    const auto whileInlineAndOcrOpen = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = true,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::StyleBarHexInput,
        .isEscape = true,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
        .hasActiveStyleBarNumericInput = false,
        .hasActiveStyleBarHexInput = true,
        .hasActiveOcrPanel = true,
    });
    ok &= expect(whileInlineAndOcrOpen == CaptureKeyRouteDecision::PassToWidget,
                 "StyleBarHexInput must take Esc/key priority even while InlineTextEditor & OcrPanel are open");

    // 3. Drifted focus to another window while Hex input is active:
    //    Esc cancels ONLY Hex editor, Enter commits ONLY Hex editor, other keys are consumed.
    ok &= expect(routeCaptureKeyPress(InlineTextKeyRoutingInput{
                     .hasActiveInlineText = true,
                     .inlineTextHasFocus = false,
                     .target = CaptureKeyEventTarget::OtherCaptureObject,
                     .isEscape = true,
                     .isReturnOrEnter = false,
                     .isCtrlOnly = false,
                     .hasActiveStyleBarHexInput = true,
                 }) == CaptureKeyRouteDecision::CancelStyleBarHexInput,
                 "Drifted Esc while Hex input active must cancel Hex editor only (keep InlineText & capture)");
    ok &= expect(routeCaptureKeyPress(InlineTextKeyRoutingInput{
                     .hasActiveInlineText = false,
                     .inlineTextHasFocus = false,
                     .target = CaptureKeyEventTarget::OtherCaptureObject,
                     .isEscape = false,
                     .isReturnOrEnter = true,
                     .isCtrlOnly = false,
                     .hasActiveStyleBarHexInput = true,
                 }) == CaptureKeyRouteDecision::CommitStyleBarHexInput,
                 "Drifted Enter while Hex input active must commit Hex editor only");
    ok &= expect(routeCaptureKeyPress(InlineTextKeyRoutingInput{
                     .hasActiveInlineText = false,
                     .inlineTextHasFocus = false,
                     .target = CaptureKeyEventTarget::OtherCaptureObject,
                     .isEscape = false,
                     .isReturnOrEnter = false,
                     .isCtrlOnly = true,
                     .hasActiveStyleBarHexInput = true,
                 }) == CaptureKeyRouteDecision::ConsumeWithoutAction,
                 "Drifted Ctrl/Delete/Backspace keys while Hex input active must never trigger capture shortcuts");

    // 4. Once Hex input closes, normal capture shortcuts resume.
    ok &= expect(routeCaptureKeyPress(InlineTextKeyRoutingInput{
                     .hasActiveInlineText = false,
                     .inlineTextHasFocus = false,
                     .target = CaptureKeyEventTarget::OtherCaptureObject,
                     .isEscape = false,
                     .isReturnOrEnter = true,
                     .isCtrlOnly = false,
                     .hasActiveStyleBarHexInput = false,
                 }) == CaptureKeyRouteDecision::HandleCaptureShortcuts,
                 "Normal capture shortcuts must resume after Hex input closes");

    return ok;
}

bool testOcrSidePanelPlacement() {
    bool ok = true;
    const LogicalRect monitor{0, 0, 1920, 1080};
    const int panelW = 324;
    const int panelH = 276;

    // 1. Default: Right of selection when room exists
    {
        const LogicalRect sel{200, 180, 500, 320};
        const LogicalRect bar{360, 508, 340, 40};
        const LogicalRect placed =
            computeOcrSidePanelRect(sel, bar, panelW, panelH, monitor, 8, 6);
        ok &= expect(placed.left() == sel.right() + 8 && placed.top() == sel.top(),
                     "OCR side panel should place right of selection when room exists");
        ok &= expect(placed.right() <= monitor.right() - 6 && placed.bottom() <= monitor.bottom() - 6,
                     "Right placement must stay within monitor margin");
    }

    // 2. Near right edge -> Left fallback
    {
        const LogicalRect sel{1400, 200, 480, 300};
        const LogicalRect bar{1540, 508, 340, 40};
        const LogicalRect placed =
            computeOcrSidePanelRect(sel, bar, panelW, panelH, monitor, 8, 6);
        ok &= expect(placed.right() == sel.left() - 8 && placed.top() == sel.top(),
                     "OCR side panel should fall back left of selection when right side is tight");
    }

    // 3. Full width near top -> Below selection, stepping cleanly past actionBarRect
    {
        const LogicalRect sel{40, 60, 1840, 300};
        const LogicalRect bar{40, 368, 400, 40};
        const LogicalRect placed =
            computeOcrSidePanelRect(sel, bar, panelW, panelH, monitor, 8, 6);
        ok &= expect(placed.top() == bar.bottom() + 8,
                     "Below fallback must step past actionBarRect without overlapping it");
        ok &= expect(placed.top() >= sel.bottom() + 8,
                     "Below fallback must stay strictly below selection");
    }

    // 4. Full width near bottom -> Above selection, stepping cleanly above actionBarRect
    {
        const LogicalRect sel{40, 640, 1840, 360};
        const LogicalRect bar{40, 592, 400, 40};
        const LogicalRect placed =
            computeOcrSidePanelRect(sel, bar, panelW, panelH, monitor, 8, 6);
        ok &= expect(placed.bottom() == bar.top() - 8,
                     "Above fallback must step above actionBarRect without overlapping it");
        ok &= expect(placed.bottom() <= sel.top() - 8,
                     "Above fallback must stay strictly above selection");
    }

    // 5. Negative-coordinate secondary monitor (left of primary) clamping
    {
        const LogicalRect negMon{-1920, 0, 1920, 1080};
        const LogicalRect sel{-1800, 120, 500, 300};
        const LogicalRect placed =
            computeOcrSidePanelRect(sel, LogicalRect{}, panelW, panelH, negMon, 8, 6);
        ok &= expect(placed.left() == sel.right() + 8 &&
                         placed.left() >= negMon.left() + 6 &&
                         placed.right() <= negMon.right() - 6,
                     "Negative-coordinate secondary monitor placement must stay clamped inside monitor");
    }

    return ok;
}

bool testOcrPanelKeyRouting() {
    bool ok = true;

    // 1. Ctrl+C / Enter / Backspace / text keys targeted at OcrPanelWidget must pass to panel
    for (const bool isEnter : {false, true}) {
        for (const bool isCtrl : {false, true}) {
            const auto d = routeCaptureKeyPress(InlineTextKeyRoutingInput{
                .hasActiveInlineText = false,
                .inlineTextHasFocus = false,
                .target = CaptureKeyEventTarget::OcrPanelWidget,
                .isEscape = false,
                .isReturnOrEnter = isEnter,
                .isCtrlOnly = isCtrl,
                .hasActiveStyleBarNumericInput = false,
                .hasActiveOcrPanel = true,
            });
            ok &= expect(d == CaptureKeyRouteDecision::PassToWidget,
                         "Non-Esc keys targeted at OcrPanelWidget must pass straight to panel");
        }
    }

    // 2. Esc while OcrPanel is open closes ONLY OcrPanel (from panel OR overlay!)
    for (const auto tgt :
         {CaptureKeyEventTarget::OcrPanelWidget, CaptureKeyEventTarget::OtherCaptureObject}) {
        const auto d = routeCaptureKeyPress(InlineTextKeyRoutingInput{
            .hasActiveInlineText = false,
            .inlineTextHasFocus = false,
            .target = tgt,
            .isEscape = true,
            .isReturnOrEnter = false,
            .isCtrlOnly = false,
            .hasActiveStyleBarNumericInput = false,
            .hasActiveOcrPanel = true,
        });
        ok &= expect(d == CaptureKeyRouteDecision::CloseOcrPanel,
                     "Esc while OcrPanel is open must return CloseOcrPanel without ending capture");
    }

    // 2b. When Target Language combo popup inside OcrPanel is open, Esc/Enter/arrows must
    //     PassToWidget so the dropdown dismisses/commits before Esc closes OcrPanel.
    for (const bool isEsc : {false, true}) {
        for (const bool isEnter : {false, true}) {
            const auto d = routeCaptureKeyPress(InlineTextKeyRoutingInput{
                .hasActiveInlineText = false,
                .inlineTextHasFocus = false,
                .target = CaptureKeyEventTarget::OcrPanelWidget,
                .isEscape = isEsc,
                .isReturnOrEnter = isEnter,
                .isCtrlOnly = false,
                .hasActiveStyleBarNumericInput = false,
                .hasActiveOcrPanel = true,
                .hasActiveOcrPanelPopup = true,
            });
            ok &= expect(d == CaptureKeyRouteDecision::PassToWidget,
                         "Keys while OcrPanel combo popup is open must pass directly to widget");
        }
    }

    // 3. Overlay shortcuts still work when user focuses capture overlay while OcrPanel stays open
    const auto overlayCtrlC = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = false,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::OtherCaptureObject,
        .isEscape = false,
        .isReturnOrEnter = false,
        .isCtrlOnly = true,
        .hasActiveStyleBarNumericInput = false,
        .hasActiveOcrPanel = true,
    });
    ok &= expect(overlayCtrlC == CaptureKeyRouteDecision::HandleCaptureShortcuts,
                 "Non-Esc keys on capture overlay while OcrPanel is open still handle capture shortcuts");

    // 4. InlineTextEditor takes precedence over OcrPanel when editing text annotation
    const auto inlineEsc = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = true,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::OcrPanelWidget,
        .isEscape = true,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
        .hasActiveStyleBarNumericInput = false,
        .hasActiveOcrPanel = true,
    });
    ok &= expect(inlineEsc == CaptureKeyRouteDecision::CancelInlineText,
                 "Active InlineTextEditor must take Esc precedence over background OcrPanel");

    return ok;
}

bool testMagnifierRectPlacement() {
    bool ok = true;
    const LogicalRect monitor{0, 0, 1920, 1080};
    constexpr int kW = 156;
    constexpr int kH = 202;
    constexpr int kOff = 18;
    constexpr int kMargin = 6;

    // 1. Top-left interior -> preferred bottom-right of cursor
    {
        const LogicalRect r = computeMagnifierRect({100, 120}, kW, kH, monitor, kOff, kMargin);
        ok &= expect(r.x == 118 && r.y == 138 && r.width == kW && r.height == kH,
                     "Magnifier must place bottom-right of cursor when space is available");
    }

    // 2. Near right edge -> flips left of cursor, stays below vertically
    {
        const LogicalRect r = computeMagnifierRect({1900, 120}, kW, kH, monitor, kOff, kMargin);
        ok &= expect(r.x == 1900 - kOff - kW && r.y == 138,
                     "Magnifier must flip left near the right monitor edge");
        ok &= expect(r.left() >= monitor.left() + kMargin && r.right() <= monitor.right() - kMargin,
                     "Right-edge flipped magnifier must stay within monitor horizontal margins");
    }

    // 3. Near bottom edge -> stays right horizontally, flips above cursor
    {
        const LogicalRect r = computeMagnifierRect({100, 1060}, kW, kH, monitor, kOff, kMargin);
        ok &= expect(r.x == 118 && r.y == 1060 - kOff - kH,
                     "Magnifier must flip above near the bottom monitor edge");
        ok &= expect(r.top() >= monitor.top() + kMargin && r.bottom() <= monitor.bottom() - kMargin,
                     "Bottom-edge flipped magnifier must stay within monitor vertical margins");
    }

    // 4. Bottom-right corner -> flips BOTH left and above
    {
        const LogicalRect r = computeMagnifierRect({1915, 1075}, kW, kH, monitor, kOff, kMargin);
        ok &= expect(r.right() <= 1915 && r.bottom() <= 1075,
                     "Magnifier near bottom-right corner must flip left and above cursor");
        ok &= expect(r.left() >= monitor.left() + kMargin && r.right() <= monitor.right() - kMargin &&
                         r.top() >= monitor.top() + kMargin &&
                         r.bottom() <= monitor.bottom() - kMargin,
                     "Bottom-right corner magnifier must stay strictly inside monitor margins");
    }

    // 5. Negative-coordinate secondary monitor (left + raised above primary)
    {
        const LogicalRect negMon{-1920, -200, 1920, 1080};
        const LogicalRect rTopLeft =
            computeMagnifierRect({-1910, -190}, kW, kH, negMon, kOff, kMargin);
        ok &= expect(rTopLeft.x == -1892 && rTopLeft.y == -172,
                     "Negative-coordinate secondary monitor top-left placement must be exact");

        const LogicalRect rBotRight =
            computeMagnifierRect({-10, 870}, kW, kH, negMon, kOff, kMargin);
        ok &= expect(rBotRight.left() >= negMon.left() + kMargin &&
                         rBotRight.right() <= negMon.right() - kMargin &&
                         rBotRight.top() >= negMon.top() + kMargin &&
                         rBotRight.bottom() <= negMon.bottom() - kMargin,
                     "Negative-coordinate bottom-right corner must flip & clamp inside monitor");
    }

    // 6. Tight / small viewports clamp without overflow
    {
        const LogicalRect tight{0, 0, 160, 206};
        const LogicalRect rTight = computeMagnifierRect({150, 190}, kW, kH, tight, kOff, kMargin);
        ok &= expect(rTight.left() >= tight.left() && rTight.right() <= tight.right() &&
                         rTight.top() >= tight.top() && rTight.bottom() <= tight.bottom(),
                     "Tight viewport must clamp magnifier strictly inside monitor bounds");

        const LogicalRect tiny{10, 20, 100, 100};
        const LogicalRect rTiny = computeMagnifierRect({50, 50}, kW, kH, tiny, kOff, kMargin);
        ok &= expect(rTiny.x == 10 && rTiny.y == 20,
                     "Viewport smaller than card must pin safely to monitor top-left");
    }

    return ok;
}

bool testColorPickerAndEyedropperKeyRouting() {
    bool ok = true;

    // 1. Bare C / Shift (non-Esc, non-Enter, non-Ctrl) MUST NEVER reach HandleCaptureShortcuts
    //    while InlineTextEditor, CustomHexColorEditor, CustomFontSizeEditor, or OcrPanelWidget is active.
    const auto inlineTyping = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = true,
        .inlineTextHasFocus = true,
        .target = CaptureKeyEventTarget::InlineTextWidget,
        .isEscape = false,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
    });
    ok &= expect(inlineTyping == CaptureKeyRouteDecision::PassToWidget,
                 "Bare C/Shift inside InlineTextEditor must pass directly to editor");

    const auto inlineOtherWin = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = true,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::OtherCaptureObject,
        .isEscape = false,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
    });
    ok &= expect(inlineOtherWin != CaptureKeyRouteDecision::HandleCaptureShortcuts,
                 "Bare C/Shift while InlineTextEditor is active must never trigger capture shortcuts");

    const auto hexTyping = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = false,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::StyleBarHexInput,
        .isEscape = false,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
        .hasActiveStyleBarHexInput = true,
    });
    ok &= expect(hexTyping == CaptureKeyRouteDecision::PassToWidget,
                 "Bare C/Shift inside CustomHexColorEditor must pass directly to QLineEdit");

    const auto numTyping = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = false,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::StyleBarNumericInput,
        .isEscape = false,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
        .hasActiveStyleBarNumericInput = true,
    });
    ok &= expect(numTyping == CaptureKeyRouteDecision::PassToWidget,
                 "Bare C/Shift inside CustomFontSizeEditor must pass directly to QLineEdit");

    const auto ocrTyping = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = false,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::OcrPanelWidget,
        .isEscape = false,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
        .hasActiveOcrPanel = true,
    });
    ok &= expect(ocrTyping == CaptureKeyRouteDecision::PassToWidget,
                 "Keys inside CaptureOcrPanel must pass directly to OCR panel widget");

    // 2. Active Eyedropper mode: Esc cancels ONLY Eyedropper even when InlineTextEditor or
    //    CaptureOcrPanel remain open in the background; Shift/other keys route to controller.
    const auto eyeEscWithInline = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = true,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::InlineTextHostWindow,
        .isEscape = true,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
        .hasActiveOcrPanel = true,
        .hasActiveEyedropper = true,
    });
    ok &= expect(eyeEscWithInline == CaptureKeyRouteDecision::CancelEyedropper,
                 "Esc during Eyedropper must return CancelEyedropper even if InlineText & OCR are open");

    const auto eyeShiftWithInline = routeCaptureKeyPress(InlineTextKeyRoutingInput{
        .hasActiveInlineText = true,
        .inlineTextHasFocus = false,
        .target = CaptureKeyEventTarget::InlineTextHostWindow,
        .isEscape = false,
        .isReturnOrEnter = false,
        .isCtrlOnly = false,
        .hasActiveEyedropper = true,
    });
    ok &= expect(eyeShiftWithInline == CaptureKeyRouteDecision::HandleCaptureShortcuts,
                 "Non-Esc keys (e.g. Shift) during Eyedropper must route to CaptureController");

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
    allPassed &= testCapturePopupMousePressRouting();
    allPassed &= testStyleBarNumericInputKeyRouting();
    allPassed &= testStyleBarHexInputKeyRouting();
    allPassed &= testOcrSidePanelPlacement();
    allPassed &= testOcrPanelKeyRouting();
    allPassed &= testMagnifierRectPlacement();
    allPassed &= testColorPickerAndEyedropperKeyRouting();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All floating UI placement, hover timing, and key routing tests passed.\n";
    return EXIT_SUCCESS;
}
