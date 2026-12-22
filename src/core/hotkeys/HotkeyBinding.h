#pragma once

#include "core/i18n/AppLanguage.h"

#include <string>
#include <string_view>

namespace aidiediepaste::core {

enum class HotkeyAction : int {
    CaptureScreen = 1,
    PinClipboard = 2,
    ToggleAllPins = 3,
    DelayedCapture = 4,
};

enum class CaptureShortcutAction : int {
    HistoryPrev = 1,
    HistoryNext = 2,
};

struct ParsedHotkey {
    bool valid = false;
    bool empty = false;
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
    bool win = false;
    std::string primaryKey;    // Canonical primary key name: "F1", "A", "0", "PrintScreen", ",", "Left", ...
    std::string canonicalText; // Canonical display/storage string: e.g. "Ctrl+Shift+A", ",", "Ctrl+Left"
    std::string errorMessage;
};

struct HotkeyBindingSet {
    std::string capture;
    std::string pinClipboard;
    std::string togglePins;
    std::string delayedCapture;

    [[nodiscard]] bool operator==(const HotkeyBindingSet&) const noexcept = default;
};

struct HotkeySetValidationResult {
    bool ok = false;
    HotkeyBindingSet normalized;
    std::string errorMessage;
};

struct CaptureShortcutSet {
    std::string historyPrev = ",";
    std::string historyNext = ".";

    [[nodiscard]] bool operator==(const CaptureShortcutSet&) const noexcept = default;
};

struct CaptureShortcutSetValidationResult {
    bool ok = false;
    CaptureShortcutSet normalized;
    std::string errorMessage;
};

[[nodiscard]] ParsedHotkey parseAndNormalizeHotkey(
    std::string_view shortcutText,
    ResolvedLanguage lang = ResolvedLanguage::English);
[[nodiscard]] HotkeySetValidationResult validateHotkeySet(
    const HotkeyBindingSet& bindings,
    ResolvedLanguage lang = ResolvedLanguage::English);
[[nodiscard]] std::string_view hotkeyActionDisplayName(
    HotkeyAction action,
    ResolvedLanguage lang = ResolvedLanguage::English) noexcept;

[[nodiscard]] ParsedHotkey parseAndNormalizeCaptureShortcut(
    std::string_view shortcutText,
    ResolvedLanguage lang = ResolvedLanguage::English);
[[nodiscard]] CaptureShortcutSetValidationResult validateCaptureShortcutSet(
    const CaptureShortcutSet& shortcuts,
    ResolvedLanguage lang = ResolvedLanguage::English);
[[nodiscard]] std::string_view captureShortcutActionDisplayName(
    CaptureShortcutAction action,
    ResolvedLanguage lang = ResolvedLanguage::English) noexcept;
[[nodiscard]] std::string formatHistoryBadgeHint(
    std::string_view prevText,
    std::string_view nextText,
    ResolvedLanguage lang = ResolvedLanguage::English);

} // namespace aidiediepaste::core
