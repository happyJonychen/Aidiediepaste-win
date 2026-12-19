#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"
#include "core/hotkeys/HotkeyBinding.h"
#include "core/pin/PinTransform.h"

#include <QCoreApplication>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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
    });
    ok &= expect(emptySet.ok &&
                     emptySet.normalized.pinClipboard.empty() &&
                     emptySet.normalized.togglePins.empty(),
                 "Multiple cleared empty hotkeys must be allowed without duplicate error");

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

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool ok = true;
    ok &= testPinScaleOpacityAndFilters();
    ok &= testPinInitialPlacement();
    ok &= testHotkeyParsingAndValidation();
    ok &= testAppSettingsThreeHotkeyPersistence();
    ok &= testCaptureShortcutParsingAndValidation();
    ok &= testAppSettingsCaptureShortcutPersistence();

    if (!ok) {
        return EXIT_FAILURE;
    }

    std::cout << "All pin and hotkey tests passed.\n";
    return EXIT_SUCCESS;
}
