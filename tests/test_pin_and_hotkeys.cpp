#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/hotkeys/HotkeyBinding.h"
#include "core/i18n/TranslationCatalog.h"
#include "core/pin/PinTransform.h"

#include <QCoreApplication>
#include <QString>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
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

bool nearEq(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

bool testPinScaleOpacityAndFilters() {
    bool ok = true;

    // Scale clamping
    ok &= expect(nearEq(clampPinScale(0.01), kMinPinScale), "Scale below min must clamp to 0.10");
    ok &= expect(nearEq(clampPinScale(12.0), kMaxPinScale), "Scale above max must clamp to 8.00");
    ok &= expect(nearEq(clampPinScale(1.0), 1.0), "Scale 1.0 must remain exact 1.0");
    ok &= expect(nearEq(clampPinScale(std::nan("")), 1.0), "NaN scale must reset to 1.0");

    // Discrete zoom steps & clean snap through 1.00
    const double zoomedUp = stepPinScale(1.0, +1);
    ok &= expect(zoomedUp > 1.0 && zoomedUp <= 1.25, "Stepping up from 1.0 must increase scale cleanly");
    const double snappedBackDown = stepPinScale(zoomedUp, -1);
    ok &= expect(nearEq(snappedBackDown, 1.0), "Stepping back down across 1.0 must snap to exact 1.0");

    const double zoomedDown = stepPinScale(1.0, -1);
    ok &= expect(zoomedDown < 1.0 && zoomedDown >= 0.80, "Stepping down from 1.0 must decrease scale cleanly");
    const double snappedBackUp = stepPinScale(zoomedDown, +1);
    ok &= expect(nearEq(snappedBackUp, 1.0), "Stepping back up across 1.0 must snap to exact 1.0");

    ok &= expect(nearEq(stepPinScale(0.10, -5), kMinPinScale), "Stepping below min scale must clamp at 0.10");
    ok &= expect(nearEq(stepPinScale(8.00, +5), kMaxPinScale), "Stepping above max scale must clamp at 8.00");

    // Opacity clamping & stepping
    ok &= expect(nearEq(clampPinOpacity(0.0), kMinPinOpacity), "Opacity below min must clamp to 0.15");
    ok &= expect(nearEq(clampPinOpacity(2.0), kMaxPinOpacity), "Opacity above max must clamp to 1.00");
    ok &= expect(nearEq(clampPinOpacity(std::nan("")), 1.0), "NaN opacity must reset to 1.00");
    ok &= expect(nearEq(stepPinOpacity(1.0, -1), 0.90), "Opacity step -1 from 1.0 must be 0.90");
    ok &= expect(nearEq(stepPinOpacity(0.90, +1), 1.00), "Opacity step +1 from 0.90 must be 1.00");
    ok &= expect(nearEq(stepPinOpacity(0.20, -3), kMinPinOpacity), "Opacity must clamp at 0.15");

    // Scale filter selection rule (<100% smooth, 100% exact 1:1, >100% nearest-neighbor)
    ok &= expect(selectPinScaleFilter(0.75) == PinScaleFilter::SmoothDownscale,
                 "<100% scale must select SmoothDownscale");
    ok &= expect(selectPinScaleFilter(1.00) == PinScaleFilter::ExactOneToOne,
                 "100% scale must select ExactOneToOne");
    ok &= expect(selectPinScaleFilter(1.50) == PinScaleFilter::NearestUpscale,
                 ">100% scale must select NearestUpscale");

    return ok;
}

bool testPinInitialPlacement() {
    bool ok = true;

    const LogicalRect monitor{0, 0, 1920, 1080};

    // 1. Pin from Capture: preserve exact capture rect when inside monitor
    const LogicalRect preferred{200, 150, 400, 300};
    const auto capturePlacement = computeInitialPinPlacement(
        PhysicalSize{600, 450}, 1.5, monitor, preferred);
    ok &= expect(nearEq(capturePlacement.initialScale, 1.0), "Pin from capture must start at 100%");
    ok &= expect(capturePlacement.bounds.x == 200 && capturePlacement.bounds.y == 150 &&
                     capturePlacement.bounds.width == 400 && capturePlacement.bounds.height == 300,
                 "Pin from capture inside monitor must keep exact capture bounds");

    // 2. Pin from Capture clamped when slightly off-edge on a negative-offset monitor
    const LogicalRect leftMonitor{-1920, 0, 1920, 1080};
    const LogicalRect offEdge{-1950, -20, 300, 200};
    const auto clampedCapture = computeInitialPinPlacement(
        PhysicalSize{300, 200}, 1.0, leftMonitor, offEdge);
    ok &= expect(clampedCapture.bounds.x == -1920 && clampedCapture.bounds.y == 0,
                 "Off-edge capture pin must clamp inside negative-offset monitor bounds");

    // 3. Pin from Clipboard (small image): centered at 100% scale
    const auto smallClip = computeInitialPinPlacement(
        PhysicalSize{600, 300}, 1.5, monitor, std::nullopt);
    ok &= expect(nearEq(smallClip.initialScale, 1.0), "Small clipboard image must stay at 100% scale");
    ok &= expect(smallClip.bounds.width == 400 && smallClip.bounds.height == 200,
                 "600x300 @ 1.5 DPR must be 400x200 logical");
    ok &= expect(smallClip.bounds.x == (1920 - 400) / 2 && smallClip.bounds.y == (1080 - 200) / 2,
                 "Small clipboard image must be centered inside monitor available rect");

    // 4. Pin from Clipboard (oversized 4K image on 1080p 1.0 DPR monitor): downscaled to <= 85% and centered
    const auto hugeClip = computeInitialPinPlacement(
        PhysicalSize{3840, 2160}, 1.0, monitor, std::nullopt);
    ok &= expect(hugeClip.initialScale < 1.0 && hugeClip.initialScale >= kMinPinScale,
                 "Oversized clipboard image must downscale below 100%");
    ok &= expect(hugeClip.bounds.width <= static_cast<int>(std::ceil(1920 * 0.85)) + 1 &&
                     hugeClip.bounds.height <= static_cast<int>(std::ceil(1080 * 0.85)) + 1,
                 "Oversized clipboard image must fit within 85% of monitor bounds");
    ok &= expect(hugeClip.bounds.x >= monitor.x && hugeClip.bounds.y >= monitor.y,
                 "Oversized clipboard image must stay inside monitor top-left");

    return ok;
}

bool testPinWindowFirstPrinciplesSizing() {
    bool ok = true;

    const PhysicalSize img{600, 400};
    constexpr std::array<double, 5> kDprs = {1.0, 1.25, 1.5, 1.75, 2.0};
    constexpr std::array<double, 4> kScales = {0.5, 1.0, 1.5, 2.0};

    for (const double dpr : kDprs) {
        for (const double scale : kScales) {
            const auto logical = computePinWindowLogicalSize(img, scale, dpr, 1);
            const int expectedW =
                std::max(kMinPinContentLogicalPx,
                         static_cast<int>(std::lround(img.width * scale / dpr))) +
                2;
            const int expectedH =
                std::max(kMinPinContentLogicalPx,
                         static_cast<int>(std::lround(img.height * scale / dpr))) +
                2;
            ok &= expect(logical.width == expectedW && logical.height == expectedH,
                         "computePinWindowLogicalSize must equal round(phys * scale / dpr) + 2*border");

            const auto phys = computePinWindowPhysicalSize(img, scale, dpr, 1);
            const int expectedPhysW = static_cast<int>(std::lround(logical.width * dpr));
            const int expectedPhysH = static_cast<int>(std::lround(logical.height * dpr));
            ok &= expect(phys.width == expectedPhysW && phys.height == expectedPhysH,
                         "computePinWindowPhysicalSize must equal round(logicalSize * dpr)");
        }
    }

    return ok;
}

bool testPinMixedDpiSeamOscillationStress() {
    bool ok = true;

    const PhysicalSize img{600, 400};
    constexpr int kBorder = 1;

    // Scenario A: Primary 4K @ 150% [0, 3840) + Right 1080p @ 100% [3840, 5760)
    const std::vector<MonitorDescriptor> rightSeamMonitors = {
        MonitorDescriptor{
            .id = R"(\\.\DISPLAY1)",
            .physicalBounds = {0, 0, 3840, 2160},
            .logicalBounds = {0, 0, 2560, 1440},
            .devicePixelRatio = 1.5,
            .isPrimary = true,
        },
        MonitorDescriptor{
            .id = R"(\\.\DISPLAY2)",
            .physicalBounds = {3840, 0, 1920, 1080},
            .logicalBounds = {3840, 0, 1920, 1080},
            .devicePixelRatio = 1.0,
            .isPrimary = false,
        },
    };

    constexpr std::array<double, 5> kGrabRatios = {0.0, 0.2, 0.5, 0.8, 1.0};
    constexpr std::array<double, 3> kScales = {0.75, 1.0, 1.5};

    for (const double scale : kScales) {
        const double immutableScale = scale;
        const auto expLog150 = computePinWindowLogicalSize(img, immutableScale, 1.5, kBorder);
        const auto expLog100 = computePinWindowLogicalSize(img, immutableScale, 1.0, kBorder);
        const auto expPhys150 = computePinWindowPhysicalSize(img, immutableScale, 1.5, kBorder);
        const auto expPhys100 = computePinWindowPhysicalSize(img, immutableScale, 1.0, kBorder);
        const int minPhysW = std::min(expPhys150.width, expPhys100.width);
        const int maxPhysW = std::max(expPhys150.width, expPhys100.width);
        const int minPhysH = std::min(expPhys150.height, expPhys100.height);
        const int maxPhysH = std::max(expPhys150.height, expPhys100.height);

        for (const double rx : kGrabRatios) {
            std::vector<int> cursorPathX;
            cursorPathX.reserve(300);
            // 100 slow 1-px steps forward across seam (3790 -> 3889)
            for (int x = 3790; x < 3890; ++x) {
                cursorPathX.push_back(x);
            }
            // 100 slow 1-px steps backward across seam (3889 -> 3790)
            for (int x = 3889; x >= 3790; --x) {
                cursorPathX.push_back(x);
            }
            // 100 rapid 1-px back-and-forth oscillations directly straddling 3839 <-> 3840
            for (int i = 0; i < 100; ++i) {
                cursorPathX.push_back((i % 2 == 0) ? 3839 : 3840);
            }

            std::optional<int> prevPhysX;
            std::optional<int> prevCursorX;
            for (const int cx : cursorPathX) {
                const PinDragPlacement p = computePinDragPlacement(
                    img, immutableScale, {cx, 500}, rx, 0.5, rightSeamMonitors, kBorder);

                const bool onPrimary150 = (cx < 3840);
                const double expectedDpr = onPrimary150 ? 1.5 : 1.0;
                const auto expectedLog = onPrimary150 ? expLog150 : expLog100;
                const auto expectedPhys = onPrimary150 ? expPhys150 : expPhys100;

                ok &= expect(nearEq(immutableScale, scale), "scale must remain strictly invariant");
                ok &= expect(nearEq(p.targetDpr, expectedDpr),
                             "targetDpr must strictly track cursor-owned monitor DPR");
                ok &= expect(p.logicalBounds.width == expectedLog.width &&
                                 p.logicalBounds.height == expectedLog.height,
                             "logicalBounds size must strictly equal first-principles formula at every step");
                ok &= expect(p.physicalBounds.width == expectedPhys.width &&
                                 p.physicalBounds.height == expectedPhys.height,
                             "physicalBounds size must strictly match expected physical size");
                ok &= expect(p.physicalBounds.width >= minPhysW &&
                                 p.physicalBounds.width <= maxPhysW &&
                                 p.physicalBounds.height >= minPhysH &&
                                 p.physicalBounds.height <= maxPhysH,
                             "Zero runaway enlargement or drift allowed across 300 seam steps");

                if (prevPhysX.has_value() && prevCursorX.has_value() &&
                    std::abs(cx - *prevCursorX) <= 1) {
                    const int stepDeltaX = std::abs(p.physicalBounds.x - *prevPhysX);
                    ok &= expect(stepDeltaX <= 3,
                                 "1-px seam crossing must stay smooth without coordinate jump");
                }
                prevPhysX = p.physicalBounds.x;
                prevCursorX = cx;
            }
        }
    }

    // Scenario B: Negative-offset Left 1080p @ 100% [-1920, 0) <-> Primary 4K @ 150% [0, 3840)
    const std::vector<MonitorDescriptor> negativeLeftMonitors = {
        MonitorDescriptor{
            .id = R"(\\.\DISPLAY_LEFT)",
            .physicalBounds = {-1920, 0, 1920, 1080},
            .logicalBounds = {-1920, 0, 1920, 1080},
            .devicePixelRatio = 1.0,
            .isPrimary = false,
        },
        MonitorDescriptor{
            .id = R"(\\.\DISPLAY_PRIMARY)",
            .physicalBounds = {0, 0, 3840, 2160},
            .logicalBounds = {0, 0, 2560, 1440},
            .devicePixelRatio = 1.5,
            .isPrimary = true,
        },
    };
    const auto negLog100 = computePinWindowLogicalSize(img, 1.0, 1.0, kBorder);
    const auto negLog150 = computePinWindowLogicalSize(img, 1.0, 1.5, kBorder);
    for (int pass = 0; pass < 2; ++pass) {
        for (int step = 0; step < 100; ++step) {
            const int cx = (pass == 0) ? (-50 + step) : (49 - step);
            const PinDragPlacement p = computePinDragPlacement(
                img, 1.0, {cx, 400}, 0.5, 0.5, negativeLeftMonitors, kBorder);
            const bool onLeft100 = (cx < 0);
            const auto expectedLog = onLeft100 ? negLog100 : negLog150;
            ok &= expect(nearEq(p.targetDpr, onLeft100 ? 1.0 : 1.5),
                         "Negative-offset seam must select exact cursor monitor DPR");
            ok &= expect(p.logicalBounds.width == expectedLog.width &&
                             p.logicalBounds.height == expectedLog.height,
                         "Negative-offset seam must keep exact first-principles logical size");
        }
    }

    // Scenario C: Vertical negative-Y fractional seam (Top 125% [-1440, 0) <-> Bottom 175% [0, 2160))
    const std::vector<MonitorDescriptor> verticalFractionalMonitors = {
        MonitorDescriptor{
            .id = R"(\\.\DISPLAY_TOP)",
            .physicalBounds = {0, -1440, 2560, 1440},
            .logicalBounds = {0, -1152, 2048, 1152},
            .devicePixelRatio = 1.25,
            .isPrimary = false,
        },
        MonitorDescriptor{
            .id = R"(\\.\DISPLAY_BOTTOM)",
            .physicalBounds = {0, 0, 3840, 2160},
            .logicalBounds = {0, 0, 2194, 1234},
            .devicePixelRatio = 1.75,
            .isPrimary = true,
        },
    };
    const auto vLog125 = computePinWindowLogicalSize(img, 1.0, 1.25, kBorder);
    const auto vLog175 = computePinWindowLogicalSize(img, 1.0, 1.75, kBorder);
    for (int step = 0; step < 100; ++step) {
        const int cy = -50 + step;
        const PinDragPlacement p = computePinDragPlacement(
            img, 1.0, {800, cy}, 0.5, 0.5, verticalFractionalMonitors, kBorder);
        const bool onTop125 = (cy < 0);
        const auto expectedLog = onTop125 ? vLog125 : vLog175;
        ok &= expect(nearEq(p.targetDpr, onTop125 ? 1.25 : 1.75),
                     "Vertical fractional mixed-DPI seam must track cursor monitor DPR");
        ok &= expect(p.logicalBounds.width == expectedLog.width &&
                         p.logicalBounds.height == expectedLog.height,
                     "Vertical fractional mixed-DPI seam must keep exact logical size");
    }

    return ok;
}

bool testPinAdversarialDpiChangeAndSeamZoom() {
    bool ok = true;

    const PhysicalSize img{600, 400};
    constexpr double kScale = 1.0;
    constexpr int kBorder = 1;

    // Adversarial WM_DPICHANGED stress: repeatedly feed 1.5x-compounded OS suggested rects
    // across 100 alternating 96 <-> 144 DPI transitions; verify zero size amplification.
    PhysicalRect current{3500, 300, 602, 402};
    PhysicalRect poisonedSuggested = current;
    for (int i = 0; i < 100; ++i) {
        const double newDpr = (i % 2 == 0) ? 1.5 : 1.0;
        // Simulate Windows scaling lParam rect by 1.5x every iteration (worst-case runaway).
        poisonedSuggested = {
            poisonedSuggested.x,
            poisonedSuggested.y,
            std::min(50000, static_cast<int>(std::lround(poisonedSuggested.width * 1.5))),
            std::min(50000, static_cast<int>(std::lround(poisonedSuggested.height * 1.5))),
        };
        const PhysicalRect corrected = computePinDpiChangeRect(
            img, kScale, newDpr, current, poisonedSuggested, kBorder);
        const PhysicalSize expected = computePinWindowPhysicalSize(img, kScale, newDpr, kBorder);
        ok &= expect(corrected.width == expected.width && corrected.height == expected.height,
                     "computePinDpiChangeRect must ignore compounded suggestedRect dimensions");
        current = corrected;
    }

    // Physical wheel zoom anchored at cursor point & Reset 100% centered on current rect
    const PhysicalRect baseRect{3500, 300, 602, 402};
    const PhysicalPoint cursorAnchor{3650, 400}; // ~25% across
    const PhysicalRect zoomed =
        computePinScalePhysicalRect(img, 2.0, 1.0, baseRect, cursorAnchor, 0.25, 0.25, kBorder);
    const PhysicalSize expectedZoom = computePinWindowPhysicalSize(img, 2.0, 1.0, kBorder);
    ok &= expect(zoomed.width == expectedZoom.width && zoomed.height == expectedZoom.height,
                 "computePinScalePhysicalRect must match exact physical size at 200%");
    const int expectedZoomX =
        cursorAnchor.x - static_cast<int>(std::lround(0.25 * expectedZoom.width));
    const int expectedZoomY =
        cursorAnchor.y - static_cast<int>(std::lround(0.25 * expectedZoom.height));
    ok &= expect(zoomed.x == expectedZoomX && zoomed.y == expectedZoomY,
                 "Wheel zoom must keep cursor anchor pinned in physical coordinates");

    const PhysicalRect reset =
        computePinScalePhysicalRect(img, 1.0, 1.5, zoomed, std::nullopt, 0.5, 0.5, kBorder);
    const PhysicalSize expectedReset = computePinWindowPhysicalSize(img, 1.0, 1.5, kBorder);
    ok &= expect(reset.width == expectedReset.width && reset.height == expectedReset.height,
                 "Reset 100% must restore exact physical size on 150% monitor");
    const int zoomedCenterX = zoomed.x + zoomed.width / 2;
    const int resetCenterX = reset.x + reset.width / 2;
    ok &= expect(std::abs(zoomedCenterX - resetCenterX) <= 1,
                 "Reset 100% must preserve physical center within 1 px");

    return ok;
}

bool testHotkeyParsingAndValidation() {
    bool ok = true;

    // Canonical modifier normalization
    const auto p1 = parseAndNormalizeHotkey("shift+ctrl+a");
    ok &= expect(p1.valid && !p1.empty && p1.canonicalText == "Ctrl+Shift+A",
                 "shift+ctrl+a must normalize to Ctrl+Shift+A");

    // PrintScreen aliases
    const auto p2 = parseAndNormalizeHotkey("alt+prtsc");
    ok &= expect(p2.valid && p2.canonicalText == "Alt+PrintScreen",
                 "alt+prtsc must normalize to Alt+PrintScreen");

    // Delete key must remain valid & bindable
    const auto p3 = parseAndNormalizeHotkey("Ctrl+Delete");
    ok &= expect(p3.valid && p3.primaryKey == "Delete" && p3.canonicalText == "Ctrl+Delete",
                 "Ctrl+Delete must be valid and canonical");

    const auto p3Bare = parseAndNormalizeHotkey("Delete");
    ok &= expect(p3Bare.valid && p3Bare.primaryKey == "Delete" && p3Bare.canonicalText == "Delete",
                 "Bare Delete key must be valid and bindable");

    // Function keys F1-F24
    const auto p4 = parseAndNormalizeHotkey("shift+f12");
    ok &= expect(p4.valid && p4.canonicalText == "Shift+F12", "shift+f12 must normalize to Shift+F12");

    // Empty is valid (unbound)
    const auto pEmpty = parseAndNormalizeHotkey("   ");
    ok &= expect(pEmpty.valid && pEmpty.empty && pEmpty.canonicalText.empty(),
                 "Whitespace-only hotkey must parse as valid empty");

    // Invalid forms
    ok &= expect(!parseAndNormalizeHotkey("Ctrl+Shift").valid, "Modifier-only hotkey must be rejected");
    ok &= expect(!parseAndNormalizeHotkey("Ctrl+A+B").valid, "Multiple primary keys must be rejected");
    ok &= expect(!parseAndNormalizeHotkey("Ctrl+UnknownKey").valid, "Unsupported key token must be rejected");

    // Set validation: valid distinct defaults
    const auto validSet = validateHotkeySet(HotkeyBindingSet{
        .capture = "f1",
        .pinClipboard = "f3",
        .togglePins = "shift+f3",
    });
    ok &= expect(validSet.ok &&
                     validSet.normalized.capture == "F1" &&
                     validSet.normalized.pinClipboard == "F3" &&
                     validSet.normalized.togglePins == "Shift+F3",
                 "Distinct valid hotkeys must pass set validation with canonical text");

    // Set validation: modifier-order-independent duplicate detection
    const auto dupSet = validateHotkeySet(HotkeyBindingSet{
        .capture = "Ctrl+Shift+A",
        .pinClipboard = "shift+ctrl+a",
        .togglePins = "Shift+F3",
    });
    ok &= expect(!dupSet.ok && !dupSet.errorMessage.empty(),
                 "Duplicate hotkey across actions (even with different modifier order) must fail validation");

    // Set validation: multiple empty (cleared) slots must NOT conflict with each other
    const auto emptySet = validateHotkeySet(HotkeyBindingSet{
        .capture = "F1",
        .pinClipboard = "",
        .togglePins = "",
        .delayedCapture = "",
    });
    ok &= expect(emptySet.ok &&
                     emptySet.normalized.pinClipboard.empty() &&
                     emptySet.normalized.togglePins.empty() &&
                     emptySet.normalized.delayedCapture.empty(),
                 "Multiple cleared empty hotkeys (including delayedCapture) must be allowed");

    // Set validation: optional delayedCapture normalizes cleanly when non-empty
    const auto delayedValid = validateHotkeySet(HotkeyBindingSet{
        .capture = "f1",
        .pinClipboard = "f3",
        .togglePins = "shift+f3",
        .delayedCapture = "shift+ctrl+d",
    });
    ok &= expect(delayedValid.ok && delayedValid.normalized.delayedCapture == "Ctrl+Shift+D",
                 "Non-empty delayedCapture hotkey must normalize canonically");

    // Set validation: delayedCapture must conflict against capture, pinClipboard, and togglePins
    const auto dupDelayCapture = validateHotkeySet(HotkeyBindingSet{
        .capture = "Ctrl+Shift+D",
        .pinClipboard = "F3",
        .togglePins = "Shift+F3",
        .delayedCapture = "shift+ctrl+d",
    });
    ok &= expect(!dupDelayCapture.ok && !dupDelayCapture.errorMessage.empty(),
                 "delayedCapture conflicting with capture must fail validation");

    const auto dupDelayPin = validateHotkeySet(HotkeyBindingSet{
        .capture = "F1",
        .pinClipboard = "F3",
        .togglePins = "Shift+F3",
        .delayedCapture = "f3",
    });
    ok &= expect(!dupDelayPin.ok && !dupDelayPin.errorMessage.empty(),
                 "delayedCapture conflicting with pinClipboard must fail validation");

    const auto dupDelayToggle = validateHotkeySet(HotkeyBindingSet{
        .capture = "F1",
        .pinClipboard = "F3",
        .togglePins = "Shift+F3",
        .delayedCapture = "SHIFT+F3",
    });
    ok &= expect(!dupDelayToggle.ok && !dupDelayToggle.errorMessage.empty(),
                 "delayedCapture conflicting with togglePins must fail validation");

    return ok;
}

bool testAppSettingsThreeHotkeyPersistence() {
    const auto uniqueSuffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto tempRoot = std::filesystem::temp_directory_path() /
                          ("aidiediepaste_m4_test_" + uniqueSuffix);

    bool ok = true;
    try {
        std::filesystem::create_directories(tempRoot);
        const auto exeDir = tempRoot / "app";
        const auto fallbackRoot = tempRoot / "fallback";
        std::filesystem::create_directories(exeDir);

        const auto loc = resolveConfigLocation(exeDir, fallbackRoot);
        {
            AppSettings settings(loc);
            ok &= expect(settings.captureHotkey() == QStringLiteral("F1"),
                         "Default capture hotkey must be F1");
            ok &= expect(settings.pinClipboardHotkey() == QStringLiteral("F3"),
                         "Default pin clipboard hotkey must be F3");
            ok &= expect(settings.togglePinsHotkey() == QStringLiteral("Shift+F3"),
                         "Default toggle pins hotkey must be Shift+F3");
            ok &= expect(!settings.hasExplicitCaptureHotkey(),
                         "Default F1 must not be marked as explicit user override");

            // Save custom 3-hotkey set including one explicitly cleared slot
            settings.setHotkeyBindings(HotkeyBindingSet{
                .capture = "Ctrl+Alt+S",
                .pinClipboard = "Delete",
                .togglePins = "",
            });
            settings.sync();
        }

        // Re-open from disk and verify exact round-trip including empty cleared slot
        {
            AppSettings reloaded(loc);
            const auto bindings = reloaded.hotkeyBindings();
            ok &= expect(bindings.capture == "Ctrl+Alt+S",
                         "Reloaded capture hotkey must match Ctrl+Alt+S");
            ok &= expect(reloaded.hasExplicitCaptureHotkey(),
                         "Custom capture hotkey must be treated as explicit");
            ok &= expect(bindings.pinClipboard == "Delete",
                         "Reloaded pinClipboard hotkey must match Delete");
            ok &= expect(bindings.togglePins.empty(),
                         "Explicitly cleared togglePins hotkey must remain empty on reload");
        }
    } catch (const std::exception& ex) {
        std::cerr << "Exception during testAppSettingsThreeHotkeyPersistence: " << ex.what() << '\n';
        ok = false;
    }

    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    return ok;
}

bool testCaptureShortcutParsingAndValidation() {
    bool ok = true;

    // Punctuation & aliases
    const auto comma = parseAndNormalizeCaptureShortcut(",");
    ok &= expect(comma.valid && !comma.empty && comma.primaryKey == "," && comma.canonicalText == ",",
                 "',' must parse cleanly");
    const auto commaAlias = parseAndNormalizeCaptureShortcut("comma");
    ok &= expect(commaAlias.valid && commaAlias.canonicalText == ",",
                 "'comma' alias must normalize to ','");
    const auto periodAlias = parseAndNormalizeCaptureShortcut("Period");
    ok &= expect(periodAlias.valid && periodAlias.canonicalText == ".",
                 "'Period' alias must normalize to '.'");
    const auto bracketL = parseAndNormalizeCaptureShortcut("BracketLeft");
    ok &= expect(bracketL.valid && bracketL.canonicalText == "[",
                 "'BracketLeft' alias must normalize to '['");
    const auto bracketR = parseAndNormalizeCaptureShortcut("]");
    ok &= expect(bracketR.valid && bracketR.canonicalText == "]", "']' must parse cleanly");

    for (const char* punct : {"-", "=", ";", "'", "/", "`"}) {
        const auto p = parseAndNormalizeCaptureShortcut(punct);
        ok &= expect(p.valid && !p.empty && p.canonicalText == punct,
                     "Supported punctuation key must parse and round-trip cleanly");
    }
    ok &= expect(parseAndNormalizeCaptureShortcut("QuoteLeft").canonicalText == "`",
                 "'QuoteLeft' alias must normalize to '`'");

    // Navigation, arrows, function keys, alphanumerics & modifiers
    const auto ctrlLeft = parseAndNormalizeCaptureShortcut("ctrl+left");
    ok &= expect(ctrlLeft.valid && ctrlLeft.ctrl && !ctrlLeft.alt && !ctrlLeft.shift &&
                     ctrlLeft.primaryKey == "Left" && ctrlLeft.canonicalText == "Ctrl+Left",
                 "'ctrl+left' must normalize to 'Ctrl+Left'");
    const auto shiftPgUp = parseAndNormalizeCaptureShortcut("shift+pgup");
    ok &= expect(shiftPgUp.valid && shiftPgUp.shift && shiftPgUp.canonicalText == "Shift+PageUp",
                 "'shift+pgup' must normalize to 'Shift+PageUp'");
    const auto reordered = parseAndNormalizeCaptureShortcut("shift+ctrl+comma");
    ok &= expect(reordered.valid && reordered.canonicalText == "Ctrl+Shift+,",
                 "'shift+ctrl+comma' must normalize to 'Ctrl+Shift+,'");
    ok &= expect(parseAndNormalizeCaptureShortcut("Right").canonicalText == "Right", "Right valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("Up").canonicalText == "Up", "Up valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("Down").canonicalText == "Down", "Down valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("Home").canonicalText == "Home", "Home valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("End").canonicalText == "End", "End valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("PageDown").canonicalText == "PageDown",
                 "PageDown valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("f24").canonicalText == "F24", "F24 valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("a").canonicalText == "A", "A valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("9").canonicalText == "9", "9 valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("space").canonicalText == "Space", "Space valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("ins").canonicalText == "Insert", "Insert valid");
    ok &= expect(parseAndNormalizeCaptureShortcut("pause").canonicalText == "Pause", "Pause valid");

    // Empty allowed (disabled)
    const auto emptyShortcut = parseAndNormalizeCaptureShortcut("   ");
    ok &= expect(emptyShortcut.valid && emptyShortcut.empty && emptyShortcut.canonicalText.empty(),
                 "Whitespace-only capture shortcut must parse as valid empty");

    // Invalid syntax & unsupported modifiers/keys
    ok &= expect(!parseAndNormalizeCaptureShortcut("+").valid, "'+' alone must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("Ctrl+").valid, "Trailing '+' must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("+Left").valid, "Leading '+' must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("Ctrl++Left").valid,
                 "Consecutive '++' must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("Ctrl+Shift").valid,
                 "Modifier-only capture shortcut must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("Win+Left").valid,
                 "Win modifier must be rejected for in-capture shortcuts");
    ok &= expect(!parseAndNormalizeCaptureShortcut("Meta+,").valid,
                 "Meta modifier must be rejected for in-capture shortcuts");
    ok &= expect(!parseAndNormalizeCaptureShortcut("Ctrl+A+B").valid,
                 "Multiple primary keys must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("F0").valid, "F0 must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("F01").valid, "F01 must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("F25").valid, "F25 must be rejected");
    ok &= expect(!parseAndNormalizeCaptureShortcut("Ctrl+Unknown").valid,
                 "Unknown capture key token must be rejected");

    // Set validation: defaults and custom pairs
    const auto defaultSet = validateCaptureShortcutSet(CaptureShortcutSet{});
    ok &= expect(defaultSet.ok && defaultSet.normalized.historyPrev == "," &&
                     defaultSet.normalized.historyNext == ".",
                 "Default CaptureShortcutSet (',' / '.') must pass validation");

    const auto emptyBoth = validateCaptureShortcutSet(CaptureShortcutSet{"", ""});
    ok &= expect(emptyBoth.ok && emptyBoth.normalized.historyPrev.empty() &&
                     emptyBoth.normalized.historyNext.empty(),
                 "Both capture shortcuts empty must be allowed without duplicate conflict");

    const auto oneEmpty = validateCaptureShortcutSet(CaptureShortcutSet{"Left", ""});
    ok &= expect(oneEmpty.ok && oneEmpty.normalized.historyPrev == "Left" &&
                     oneEmpty.normalized.historyNext.empty(),
                 "Single bound capture shortcut with other cleared must be allowed");

    // Duplicate detection (alias + modifier-order independent)
    ok &= expect(!validateCaptureShortcutSet(CaptureShortcutSet{"Left", "left"}).ok,
                 "Duplicate capture shortcuts must be rejected");
    ok &= expect(!validateCaptureShortcutSet(CaptureShortcutSet{",", "Comma"}).ok,
                 "Alias-equivalent duplicate capture shortcuts must be rejected");
    ok &= expect(!validateCaptureShortcutSet(
                      CaptureShortcutSet{"Ctrl+Shift+Left", "shift+ctrl+left"})
                      .ok,
                 "Modifier-reordered duplicate capture shortcuts must be rejected");

    // All reserved in-capture shortcuts must be rejected (including Shift+Tab / Backtab / Ctrl+O)
    const char* reservedList[] = {
        "Esc",
        "Escape",
        "Enter",
        "Return",
        "Shift+Enter",
        "Tab",
        "Shift+Tab",
        "Backtab",
        "Ctrl+Tab",
        "Backspace",
        "Ctrl+Backspace",
        "Delete",
        "Del",
        "Ctrl+Delete",
        "Ctrl+C",
        "Ctrl+Shift+C",
        "Shift+Ctrl+C",
        "Ctrl+S",
        "Ctrl+T",
        "Ctrl+Z",
        "Ctrl+Y",
        "Ctrl+Shift+Z",
        "Shift+Ctrl+Z",
        "Ctrl+O",
        "Ctrl+L",
    };
    for (const char* reserved : reservedList) {
        const auto resPrev = validateCaptureShortcutSet(CaptureShortcutSet{reserved, "."});
        ok &= expect(!resPrev.ok && !resPrev.errorMessage.empty(),
                     "Reserved in-capture shortcut in historyPrev must be rejected");
        const auto resNext = validateCaptureShortcutSet(CaptureShortcutSet{",", reserved});
        ok &= expect(!resNext.ok && !resNext.errorMessage.empty(),
                     "Reserved in-capture shortcut in historyNext must be rejected");
    }

    // Non-reserved combos with similar letters remain valid
    ok &= expect(validateCaptureShortcutSet(CaptureShortcutSet{"Alt+O", "Shift+C"}).ok,
                 "Non-reserved combos like Alt+O and Shift+C must be allowed");

    // Dynamic History Pill Badge hint formatting
    ok &= expect(formatHistoryBadgeHint(",", ".") == "(, / .)",
                 "formatHistoryBadgeHint(',', '.') must return '(, / .)'");
    ok &= expect(formatHistoryBadgeHint("Left", "Right") == "(Left / Right)",
                 "formatHistoryBadgeHint('Left', 'Right') must return '(Left / Right)'");
    ok &= expect(formatHistoryBadgeHint("shift+ctrl+left", "period") == "(Ctrl+Shift+Left / .)",
                 "formatHistoryBadgeHint must canonicalize aliases and modifiers");
    ok &= expect(formatHistoryBadgeHint(",", "") == "(Prev: ,)",
                 "formatHistoryBadgeHint(',', '') must return '(Prev: ,)'");
    ok &= expect(formatHistoryBadgeHint("", "Right") == "(Next: Right)",
                 "formatHistoryBadgeHint('', 'Right') must return '(Next: Right)'");
    ok &= expect(formatHistoryBadgeHint("", "").empty(),
                 "formatHistoryBadgeHint('', '') must return empty string");
    ok &= expect(formatHistoryBadgeHint("   ", "  ").empty(),
                 "formatHistoryBadgeHint with whitespace must return empty string");

    return ok;
}

bool testAppSettingsCaptureShortcutPersistence() {
    const auto uniqueSuffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto tempRoot = std::filesystem::temp_directory_path() /
                          ("aidiediepaste_p1_capture_shortcuts_" + uniqueSuffix);

    bool ok = true;
    try {
        std::filesystem::create_directories(tempRoot);
        const auto exeDir = tempRoot / "app";
        const auto fallbackRoot = tempRoot / "fallback";
        std::filesystem::create_directories(exeDir);

        const auto loc = resolveConfigLocation(exeDir, fallbackRoot);

        // 1. Fresh settings initialize defaults ',' and '.' and survive disk reload
        {
            AppSettings settings(loc);
            ok &= expect(settings.historyPrevShortcut() == QStringLiteral(","),
                         "Default history_prev shortcut must be ','");
            ok &= expect(settings.historyNextShortcut() == QStringLiteral("."),
                         "Default history_next shortcut must be '.'");
        }
        {
            AppSettings reloadedDefaults(loc);
            const auto sc = reloadedDefaults.captureShortcuts();
            ok &= expect(sc.historyPrev == ",",
                         "Reloaded default history_prev ',' must survive QSettings INI round-trip");
            ok &= expect(sc.historyNext == ".",
                         "Reloaded default history_next '.' must survive QSettings INI round-trip");
        }

        // 2. Custom combos including Shift+, and explicitly cleared empty ""
        {
            AppSettings settings(loc);
            settings.setCaptureShortcuts(CaptureShortcutSet{
                .historyPrev = "Shift+,",
                .historyNext = "",
            });
        }
        {
            AppSettings reloadedCustom(loc);
            const auto sc = reloadedCustom.captureShortcuts();
            ok &= expect(sc.historyPrev == "Shift+,",
                         "Custom 'Shift+,' must persist across INI reload");
            ok &= expect(sc.historyNext.empty(),
                         "Explicitly cleared history_next must stay empty across INI reload");
        }

        // 3. Both explicitly cleared remain empty across reload (never revert to ',' / '.')
        {
            AppSettings settings(loc);
            settings.setCaptureShortcuts(CaptureShortcutSet{"", ""});
        }
        {
            AppSettings reloadedEmpty(loc);
            const auto sc = reloadedEmpty.captureShortcuts();
            ok &= expect(sc.historyPrev.empty() && sc.historyNext.empty(),
                         "Both explicitly cleared capture shortcuts must stay empty across reload");
        }

        // 4. Hand-edited unquoted comma in settings.ini (`history_prev=,`) must still read as ','
        {
            std::ofstream rawIni(loc.settingsFile, std::ios::binary | std::ios::trunc);
            rawIni << "[General]\nschema_version=1\n"
                   << "[Hotkeys]\n"
                   << "capture=F1\n"
                   << "pin_clipboard=F3\n"
                   << "toggle_pins=Shift+F3\n"
                   << "history_prev=,\n"
                   << "history_next=Ctrl+,\n";
        }
        {
            AppSettings reloadedHandEdited(loc);
            const auto sc = reloadedHandEdited.captureShortcuts();
            ok &= expect(sc.historyPrev == ",",
                         "Hand-edited unquoted 'history_prev=,' must read back as ','");
            ok &= expect(sc.historyNext == "Ctrl+,",
                         "Hand-edited unquoted 'history_next=Ctrl+,' must read back as 'Ctrl+,'");
        }
    } catch (const std::exception& ex) {
        std::cerr << "Exception during testAppSettingsCaptureShortcutPersistence: " << ex.what()
                  << '\n';
        ok = false;
    }

    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    return ok;
}

bool testCaptureDelayConfigAndDelayedHotkeyPersistence() {
    bool ok = true;

    // 1. Pure C++20 clamp helper boundary coverage
    ok &= expect(clampCaptureDelaySeconds(-5) == 1, "Delay < 1 must clamp to 1");
    ok &= expect(clampCaptureDelaySeconds(0) == 1, "Delay 0 must clamp to 1");
    ok &= expect(clampCaptureDelaySeconds(1) == 1, "Delay 1 must remain 1");
    ok &= expect(clampCaptureDelaySeconds(3) == 3, "Delay 3 must remain 3");
    ok &= expect(clampCaptureDelaySeconds(30) == 30, "Delay 30 must remain 30");
    ok &= expect(clampCaptureDelaySeconds(31) == 30, "Delay 31 must clamp to 30");
    ok &= expect(clampCaptureDelaySeconds(999) == 30, "Delay 999 must clamp to 30");

    const auto uniqueSuffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto tempRoot = std::filesystem::temp_directory_path() /
                          ("aidiediepaste_p2_delay_cfg_" + uniqueSuffix);

    try {
        std::filesystem::create_directories(tempRoot);
        const auto exeDir = tempRoot / "app";
        const auto fallbackRoot = tempRoot / "fallback";
        std::filesystem::create_directories(exeDir);
        const auto loc = resolveConfigLocation(exeDir, fallbackRoot);

        // 2. Fresh defaults: delay_seconds=3, delayed_capture="" (unbound)
        {
            AppSettings settings(loc);
            ok &= expect(settings.captureDelaySeconds() == 3,
                         "Fresh AppSettings captureDelaySeconds must default to 3");
            ok &= expect(settings.delayedCaptureHotkey().isEmpty(),
                         "Fresh AppSettings delayedCaptureHotkey must default to empty/unbound");
            ok &= expect(settings.hotkeyBindings().delayedCapture.empty(),
                         "Fresh HotkeyBindingSet.delayedCapture must default to empty");

            settings.setCaptureDelaySeconds(7);
            settings.setDelayedCaptureHotkey(QStringLiteral("Ctrl+Shift+D"));
        }

        // 3. Reload custom delay + bound delayedCapture hotkey
        {
            AppSettings reloaded(loc);
            ok &= expect(reloaded.captureDelaySeconds() == 7,
                         "Reloaded captureDelaySeconds must match 7");
            ok &= expect(reloaded.delayedCaptureHotkey() == QStringLiteral("Ctrl+Shift+D"),
                         "Reloaded delayedCaptureHotkey must match Ctrl+Shift+D");
            ok &= expect(reloaded.hotkeyBindings().delayedCapture == "Ctrl+Shift+D",
                         "Reloaded HotkeyBindingSet.delayedCapture must match Ctrl+Shift+D");

            // Clamped writes + clearing delayedCapture back to empty ""
            reloaded.setCaptureDelaySeconds(99);
            reloaded.setHotkeyBindings(HotkeyBindingSet{
                .capture = "F1",
                .pinClipboard = "F3",
                .togglePins = "Shift+F3",
                .delayedCapture = "",
            });
        }
        {
            AppSettings reloadedClamped(loc);
            ok &= expect(reloadedClamped.captureDelaySeconds() == 30,
                         "Out-of-range delay write (99) must clamp and persist as 30");
            ok &= expect(reloadedClamped.delayedCaptureHotkey().isEmpty(),
                         "Cleared delayedCapture hotkey must remain empty on reload");

            reloadedClamped.setCaptureDelaySeconds(0);
        }
        {
            AppSettings reloadedMin(loc);
            ok &= expect(reloadedMin.captureDelaySeconds() == 1,
                         "Out-of-range delay write (0) must clamp and persist as 1");
        }

        // 4. Hand-edited invalid / out-of-range INI values degrade safely
        {
            std::ofstream rawIni(loc.settingsFile, std::ios::binary | std::ios::trunc);
            rawIni << "[General]\nschema_version=1\n"
                   << "[Capture]\ndelay_seconds=not_a_number\n";
        }
        {
            AppSettings reloadedBad(loc);
            ok &= expect(reloadedBad.captureDelaySeconds() == 3,
                         "Non-numeric hand-edited delay_seconds must fall back cleanly to 3");
        }
        {
            std::ofstream rawIni(loc.settingsFile, std::ios::binary | std::ios::trunc);
            rawIni << "[General]\nschema_version=1\n"
                   << "[Capture]\ndelay_seconds=120\n";
        }
        {
            AppSettings reloadedHigh(loc);
            ok &= expect(reloadedHigh.captureDelaySeconds() == 30,
                         "Hand-edited delay_seconds=120 must clamp cleanly to 30");
        }
    } catch (const std::exception& ex) {
        std::cerr << "Exception during testCaptureDelayConfigAndDelayedHotkeyPersistence: "
                  << ex.what() << '\n';
        ok = false;
    }

    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    return ok;
}

bool testTrayTooltipWithHotkeyBindingSet() {
    bool ok = true;

    const HotkeyBindingSet defaults{
        .capture = "F1",
        .pinClipboard = "F3",
        .togglePins = "Shift+F3",
        .delayedCapture = "",
    };
    const std::string enDefault =
        formatTrayTooltip(defaults.capture, defaults.pinClipboard, ResolvedLanguage::English);
    ok &= expect(enDefault == "Aidiediepaste\nCapture: F1\nPin: F3",
                 "Default HotkeyBindingSet must format EN tray tooltip cleanly");

    const HotkeyBindingSet cleared{
        .capture = "",
        .pinClipboard = "",
        .togglePins = "",
        .delayedCapture = "",
    };
    const std::string zhCleared = formatTrayTooltip(
        cleared.capture, cleared.pinClipboard, ResolvedLanguage::SimplifiedChinese);
    ok &= expect(QString::fromUtf8(zhCleared.data(), static_cast<qsizetype>(zhCleared.size())).size() <
                     128,
                 "Cleared HotkeyBindingSet ZH tray tooltip must be < 128 UTF-16 code units");
    ok &= expect(zhCleared.find(lookupText(TextKey::HotkeyInputPlaceholder,
                                           ResolvedLanguage::SimplifiedChinese)) !=
                     std::string::npos,
                 "Cleared HotkeyBindingSet ZH tray tooltip must show localized placeholder");

    return ok;
}

bool testColorPickerReservedBareCShortcut() {
    bool ok = true;

    // Bare 'C' and lowercase 'c' must be rejected as reserved for Color Picker (both EN and ZH)
    const auto bareCEn = validateCaptureShortcutSet(
        CaptureShortcutSet{.historyPrev = "C", .historyNext = "."}, ResolvedLanguage::English);
    ok &= expect(!bareCEn.ok && bareCEn.errorMessage.find("Color Picker") != std::string::npos,
                 "Bare 'C' must be rejected as reserved for Color Picker (EN)");

    const auto lowerCZh = validateCaptureShortcutSet(
        CaptureShortcutSet{.historyPrev = ",", .historyNext = "c"},
        ResolvedLanguage::SimplifiedChinese);
    ok &= expect(!lowerCZh.ok &&
                     lowerCZh.errorMessage.find(
                         lookupText(TextKey::CaptureReservedColorPicker,
                                    ResolvedLanguage::SimplifiedChinese)) != std::string::npos,
                 "Lowercase 'c' must be rejected as reserved for Color Picker (ZH)");

    // Modified Shift+C and Alt+C remain bindable; Ctrl+C and Ctrl+Shift+C keep their reasons
    const auto modifiedValid = validateCaptureShortcutSet(
        CaptureShortcutSet{.historyPrev = "Shift+C", .historyNext = "Alt+C"},
        ResolvedLanguage::English);
    ok &= expect(modifiedValid.ok && modifiedValid.normalized.historyPrev == "Shift+C" &&
                     modifiedValid.normalized.historyNext == "Alt+C",
                 "Shift+C and Alt+C must remain valid capture history shortcuts");

    const auto ctrlC = validateCaptureShortcutSet(
        CaptureShortcutSet{.historyPrev = "Ctrl+C", .historyNext = "."}, ResolvedLanguage::English);
    ok &= expect(!ctrlC.ok && ctrlC.errorMessage.find("Copy to Clipboard") != std::string::npos,
                 "Ctrl+C must keep its Copy to Clipboard reserved reason");

    const auto ctrlShiftC = validateCaptureShortcutSet(
        CaptureShortcutSet{.historyPrev = "Ctrl+Shift+C", .historyNext = "."},
        ResolvedLanguage::English);
    ok &= expect(!ctrlShiftC.ok && ctrlShiftC.errorMessage.find("Copy as File") != std::string::npos,
                 "Ctrl+Shift+C must keep its Copy as File reserved reason");

    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool ok = true;
    ok &= testPinScaleOpacityAndFilters();
    ok &= testPinInitialPlacement();
    ok &= testPinWindowFirstPrinciplesSizing();
    ok &= testPinMixedDpiSeamOscillationStress();
    ok &= testPinAdversarialDpiChangeAndSeamZoom();
    ok &= testHotkeyParsingAndValidation();
    ok &= testAppSettingsThreeHotkeyPersistence();
    ok &= testCaptureShortcutParsingAndValidation();
    ok &= testAppSettingsCaptureShortcutPersistence();
    ok &= testCaptureDelayConfigAndDelayedHotkeyPersistence();
    ok &= testTrayTooltipWithHotkeyBindingSet();
    ok &= testColorPickerReservedBareCShortcut();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All pin and hotkey tests passed.\n";
    return EXIT_SUCCESS;
}
