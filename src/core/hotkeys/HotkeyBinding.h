#pragma once

#include <string>
#include <string_view>

namespace aidiediepaste::core {

enum class HotkeyAction : int {
    CaptureScreen = 1,
    PinClipboard = 2,
    ToggleAllPins = 3,
};

struct ParsedHotkey {
    bool valid = false;
    bool empty = false;
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
    bool win = false;
    std::string primaryKey;    // Canonical primary key name: "F1", "A", "0", "PrintScreen", "Delete", ...
    std::string canonicalText; // Canonical display/storage string: e.g. "Ctrl+Shift+A"
    std::string errorMessage;
};

struct HotkeyBindingSet {
    std::string capture;
    std::string pinClipboard;
    std::string togglePins;

    [[nodiscard]] bool operator==(const HotkeyBindingSet&) const noexcept = default;
};

struct HotkeySetValidationResult {
    bool ok = false;
    HotkeyBindingSet normalized;
    std::string errorMessage;
};

[[nodiscard]] ParsedHotkey parseAndNormalizeHotkey(std::string_view shortcutText);
[[nodiscard]] HotkeySetValidationResult validateHotkeySet(const HotkeyBindingSet& bindings);
[[nodiscard]] std::string_view hotkeyActionDisplayName(HotkeyAction action) noexcept;

} // namespace aidiediepaste::core
