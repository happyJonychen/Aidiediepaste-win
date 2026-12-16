#include "core/hotkeys/HotkeyBinding.h"

#include <array>
#include <cctype>
#include <unordered_map>
#include <vector>

namespace aidiediepaste::core {
namespace {

std::string trimAndUpper(std::string_view sv) {
    std::size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start])) != 0) {
        ++start;
    }
    std::size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1])) != 0) {
        --end;
    }
    std::string out;
    out.reserve(end - start);
    for (std::size_t i = start; i < end; ++i) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(sv[i]))));
    }
    return out;
}

std::string canonicalPrimaryKey(const std::string& upperToken) {
    if (upperToken.size() == 1 && upperToken[0] >= 'A' && upperToken[0] <= 'Z') {
        return upperToken;
    }
    if (upperToken.size() == 1 && upperToken[0] >= '0' && upperToken[0] <= '9') {
        return upperToken;
    }
    if (upperToken.size() >= 2 && upperToken[0] == 'F') {
        bool allDigits = true;
        for (std::size_t i = 1; i < upperToken.size(); ++i) {
            if (std::isdigit(static_cast<unsigned char>(upperToken[i])) == 0) {
                allDigits = false;
                break;
            }
        }
        if (allDigits) {
            const int fNum = std::stoi(upperToken.substr(1));
            if (fNum >= 1 && fNum <= 24) {
                return "F" + std::to_string(fNum);
            }
        }
    }
    if (upperToken == "PRINTSCREEN" || upperToken == "PRTSC" || upperToken == "SNAPSHOT" ||
        upperToken == "PRINT") {
        return "PrintScreen";
    }
    if (upperToken == "SPACE") {
        return "Space";
    }
    if (upperToken == "INSERT" || upperToken == "INS") {
        return "Insert";
    }
    if (upperToken == "DELETE" || upperToken == "DEL") {
        return "Delete";
    }
    if (upperToken == "HOME") {
        return "Home";
    }
    if (upperToken == "END") {
        return "End";
    }
    if (upperToken == "PAGEUP" || upperToken == "PGUP") {
        return "PageUp";
    }
    if (upperToken == "PAGEDOWN" || upperToken == "PGDN") {
        return "PageDown";
    }
    if (upperToken == "PAUSE") {
        return "Pause";
    }
    return {};
}

} // namespace

ParsedHotkey parseAndNormalizeHotkey(std::string_view shortcutText) {
    ParsedHotkey result;

    std::vector<std::string> tokens;
    std::size_t pos = 0;
    while (pos <= shortcutText.size()) {
        const std::size_t plus = shortcutText.find('+', pos);
        const std::string_view part =
            plus == std::string_view::npos ? shortcutText.substr(pos)
                                           : shortcutText.substr(pos, plus - pos);
        const std::string token = trimAndUpper(part);
        if (!token.empty()) {
            tokens.push_back(token);
        }
        if (plus == std::string_view::npos) {
            break;
        }
        pos = plus + 1;
    }

    if (tokens.empty()) {
        result.valid = true;
        result.empty = true;
        return result;
    }

    for (const auto& token : tokens) {
        if (token == "CTRL" || token == "CONTROL") {
            result.ctrl = true;
            continue;
        }
        if (token == "ALT") {
            result.alt = true;
            continue;
        }
        if (token == "SHIFT") {
            result.shift = true;
            continue;
        }
        if (token == "WIN" || token == "META" || token == "SUPER") {
            result.win = true;
            continue;
        }

        if (!result.primaryKey.empty()) {
            result.errorMessage = "Shortcut specifies more than one primary key.";
            return result;
        }

        const std::string canonical = canonicalPrimaryKey(token);
        if (canonical.empty()) {
            result.errorMessage = "Unsupported hotkey token: " + token;
            return result;
        }
        result.primaryKey = canonical;
    }

    if (result.primaryKey.empty()) {
        result.errorMessage = "Shortcut must include a primary key (not modifiers only).";
        return result;
    }

    std::string out;
    if (result.ctrl) {
        out += "Ctrl+";
    }
    if (result.alt) {
        out += "Alt+";
    }
    if (result.shift) {
        out += "Shift+";
    }
    if (result.win) {
        out += "Win+";
    }
    out += result.primaryKey;

    result.canonicalText = std::move(out);
    result.valid = true;
    result.empty = false;
    return result;
}

HotkeySetValidationResult validateHotkeySet(const HotkeyBindingSet& bindings) {
    HotkeySetValidationResult out;

    const std::array<std::pair<HotkeyAction, const std::string*>, 3> entries = {{
        {HotkeyAction::CaptureScreen, &bindings.capture},
        {HotkeyAction::PinClipboard, &bindings.pinClipboard},
        {HotkeyAction::ToggleAllPins, &bindings.togglePins},
    }};

    std::unordered_map<std::string, HotkeyAction> seen;

    for (const auto& [action, rawPtr] : entries) {
        const ParsedHotkey parsed = parseAndNormalizeHotkey(*rawPtr);
        if (!parsed.valid) {
            out.errorMessage = std::string(hotkeyActionDisplayName(action)) + ": " +
                               parsed.errorMessage;
            return out;
        }

        if (!parsed.empty) {
            const auto it = seen.find(parsed.canonicalText);
            if (it != seen.end()) {
                out.errorMessage = "Duplicate hotkey '" + parsed.canonicalText +
                                   "' assigned to both '" +
                                   std::string(hotkeyActionDisplayName(it->second)) +
                                   "' and '" +
                                   std::string(hotkeyActionDisplayName(action)) + "'.";
                return out;
            }
            seen.emplace(parsed.canonicalText, action);
        }

        switch (action) {
        case HotkeyAction::CaptureScreen:
            out.normalized.capture = parsed.canonicalText;
            break;
        case HotkeyAction::PinClipboard:
            out.normalized.pinClipboard = parsed.canonicalText;
            break;
        case HotkeyAction::ToggleAllPins:
            out.normalized.togglePins = parsed.canonicalText;
            break;
        }
    }

    out.ok = true;
    return out;
}

std::string_view hotkeyActionDisplayName(HotkeyAction action) noexcept {
    switch (action) {
    case HotkeyAction::CaptureScreen:
        return "Capture Screen";
    case HotkeyAction::PinClipboard:
        return "Pin from Clipboard";
    case HotkeyAction::ToggleAllPins:
        return "Show / Hide All Pins";
    }
    return "Unknown Action";
}

} // namespace aidiediepaste::core
