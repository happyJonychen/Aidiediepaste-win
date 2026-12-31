#include "core/hotkeys/HotkeyBinding.h"

#include "core/i18n/TranslationCatalog.h"

#include <array>
#include <cctype>
#include <optional>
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

std::string_view reservedCaptureKeyDisplayName(const std::string& upperToken) noexcept {
    if (upperToken == "ESC" || upperToken == "ESCAPE") {
        return "Esc";
    }
    if (upperToken == "ENTER" || upperToken == "RETURN") {
        return "Enter";
    }
    if (upperToken == "TAB" || upperToken == "BACKTAB") {
        return "Tab";
    }
    if (upperToken == "BACKSPACE" || upperToken == "BKSP") {
        return "Backspace";
    }
    if (upperToken == "DELETE" || upperToken == "DEL") {
        return "Delete";
    }
    return {};
}

std::string canonicalCapturePrimaryKey(const std::string& upperToken) {
    // Punctuation keys & aliases
    if (upperToken == "," || upperToken == "COMMA") {
        return ",";
    }
    if (upperToken == "." || upperToken == "PERIOD") {
        return ".";
    }
    if (upperToken == "[" || upperToken == "BRACKETLEFT") {
        return "[";
    }
    if (upperToken == "]" || upperToken == "BRACKETRIGHT") {
        return "]";
    }
    if (upperToken == "-" || upperToken == "MINUS") {
        return "-";
    }
    if (upperToken == "=" || upperToken == "EQUAL") {
        return "=";
    }
    if (upperToken == ";" || upperToken == "SEMICOLON") {
        return ";";
    }
    if (upperToken == "'" || upperToken == "APOSTROPHE") {
        return "'";
    }
    if (upperToken == "/" || upperToken == "SLASH") {
        return "/";
    }
    if (upperToken == "`" || upperToken == "QUOTELEFT" || upperToken == "BACKQUOTE" ||
        upperToken == "GRAVE") {
        return "`";
    }

    // Navigation & arrow keys
    if (upperToken == "LEFT") {
        return "Left";
    }
    if (upperToken == "RIGHT") {
        return "Right";
    }
    if (upperToken == "UP") {
        return "Up";
    }
    if (upperToken == "DOWN") {
        return "Down";
    }
    if (upperToken == "PAGEUP" || upperToken == "PGUP") {
        return "PageUp";
    }
    if (upperToken == "PAGEDOWN" || upperToken == "PGDN") {
        return "PageDown";
    }
    if (upperToken == "HOME") {
        return "Home";
    }
    if (upperToken == "END") {
        return "End";
    }

    // Alphanumeric keys
    if (upperToken.size() == 1 && upperToken[0] >= 'A' && upperToken[0] <= 'Z') {
        return upperToken;
    }
    if (upperToken.size() == 1 && upperToken[0] >= '0' && upperToken[0] <= '9') {
        return upperToken;
    }

    // Function keys F1-F24
    if (upperToken.size() >= 2 && upperToken.size() <= 3 && upperToken[0] == 'F' &&
        upperToken[1] != '0') {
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

    // Standard keys
    if (upperToken == "SPACE") {
        return "Space";
    }
    if (upperToken == "INSERT" || upperToken == "INS") {
        return "Insert";
    }
    if (upperToken == "PAUSE") {
        return "Pause";
    }

    return {};
}

std::optional<TextKey> reservedCaptureComboReasonKey(const ParsedHotkey& parsed) noexcept {
    if (!parsed.valid || parsed.empty) {
        return std::nullopt;
    }
    if (!parsed.ctrl && !parsed.alt && !parsed.shift && parsed.primaryKey == "C") {
        return TextKey::CaptureReservedColorPicker;
    }
    if (parsed.ctrl && !parsed.alt && !parsed.shift) {
        if (parsed.primaryKey == "C") {
            return TextKey::CaptureReservedCopyToClipboard;
        }
        if (parsed.primaryKey == "S") {
            return TextKey::CaptureReservedSaveToFile;
        }
        if (parsed.primaryKey == "T") {
            return TextKey::CaptureReservedPinToScreen;
        }
        if (parsed.primaryKey == "Z") {
            return TextKey::CaptureReservedUndo;
        }
        if (parsed.primaryKey == "Y") {
            return TextKey::CaptureReservedRedo;
        }
        if (parsed.primaryKey == "O") {
            return TextKey::CaptureReservedOcr;
        }
        if (parsed.primaryKey == "L") {
            return TextKey::CaptureReservedScrollCapture;
        }
    }
    if (parsed.ctrl && !parsed.alt && parsed.shift) {
        if (parsed.primaryKey == "C") {
            return TextKey::CaptureReservedCopyAsFile;
        }
        if (parsed.primaryKey == "Z") {
            return TextKey::CaptureReservedRedo;
        }
    }
    return std::nullopt;
}

std::string trimView(std::string_view sv) {
    std::size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start])) != 0) {
        ++start;
    }
    std::size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1])) != 0) {
        --end;
    }
    return std::string(sv.substr(start, end - start));
}

} // namespace

ParsedHotkey parseAndNormalizeHotkey(std::string_view shortcutText, ResolvedLanguage lang) {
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
            result.errorMessage = std::string(lookupText(TextKey::HotkeyErrMultiplePrimaryKeys, lang));
            return result;
        }

        const std::string canonical = canonicalPrimaryKey(token);
        if (canonical.empty()) {
            result.errorMessage =
                formatText(lookupText(TextKey::HotkeyErrUnsupportedToken, lang), {token});
            return result;
        }
        result.primaryKey = canonical;
    }

    if (result.primaryKey.empty()) {
        result.errorMessage = std::string(lookupText(TextKey::HotkeyErrPrimaryKeyRequired, lang));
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

HotkeySetValidationResult validateHotkeySet(const HotkeyBindingSet& bindings,
                                            ResolvedLanguage lang) {
    HotkeySetValidationResult out;

    const std::array<std::pair<HotkeyAction, const std::string*>, 4> entries = {{
        {HotkeyAction::CaptureScreen, &bindings.capture},
        {HotkeyAction::DelayedCapture, &bindings.delayedCapture},
        {HotkeyAction::PinClipboard, &bindings.pinClipboard},
        {HotkeyAction::ToggleAllPins, &bindings.togglePins},
    }};

    std::unordered_map<std::string, HotkeyAction> seen;

    for (const auto& [action, rawPtr] : entries) {
        const ParsedHotkey parsed = parseAndNormalizeHotkey(*rawPtr, lang);
        if (!parsed.valid) {
            out.errorMessage = std::string(hotkeyActionDisplayName(action, lang)) + ": " +
                               parsed.errorMessage;
            return out;
        }

        if (!parsed.empty) {
            const auto it = seen.find(parsed.canonicalText);
            if (it != seen.end()) {
                out.errorMessage = formatText(lookupText(TextKey::HotkeyErrDuplicate, lang),
                                              {parsed.canonicalText,
                                               hotkeyActionDisplayName(it->second, lang),
                                               hotkeyActionDisplayName(action, lang)});
                return out;
            }
            seen.emplace(parsed.canonicalText, action);
        }

        switch (action) {
        case HotkeyAction::CaptureScreen:
            out.normalized.capture = parsed.canonicalText;
            break;
        case HotkeyAction::DelayedCapture:
            out.normalized.delayedCapture = parsed.canonicalText;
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

std::string_view hotkeyActionDisplayName(HotkeyAction action, ResolvedLanguage lang) noexcept {
    switch (action) {
    case HotkeyAction::CaptureScreen:
        return lookupText(TextKey::ActionCaptureScreen, lang);
    case HotkeyAction::DelayedCapture:
        return lookupText(TextKey::ActionDelayedCapture, lang);
    case HotkeyAction::PinClipboard:
        return lookupText(TextKey::ActionPinClipboard, lang);
    case HotkeyAction::ToggleAllPins:
        return lookupText(TextKey::ActionToggleAllPins, lang);
    }
    return lookupText(TextKey::ActionUnknown, lang);
}

ParsedHotkey parseAndNormalizeCaptureShortcut(std::string_view shortcutText,
                                              ResolvedLanguage lang) {
    ParsedHotkey result;

    const std::string trimmed = trimView(shortcutText);
    if (trimmed.empty()) {
        result.valid = true;
        result.empty = true;
        return result;
    }

    std::vector<std::string> tokens;
    std::size_t pos = 0;
    while (pos <= trimmed.size()) {
        const std::size_t plus = trimmed.find('+', pos);
        const std::string_view part =
            plus == std::string_view::npos ? std::string_view(trimmed).substr(pos)
                                           : std::string_view(trimmed).substr(pos, plus - pos);
        const std::string token = trimAndUpper(part);
        if (token.empty()) {
            result.errorMessage =
                std::string(lookupText(TextKey::CaptureShortcutErrInvalidSyntax, lang));
            return result;
        }
        tokens.push_back(token);
        if (plus == std::string_view::npos) {
            break;
        }
        pos = plus + 1;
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
            result.errorMessage =
                std::string(lookupText(TextKey::CaptureShortcutErrWinUnsupported, lang));
            return result;
        }

        if (!result.primaryKey.empty()) {
            result.errorMessage =
                std::string(lookupText(TextKey::HotkeyErrMultiplePrimaryKeys, lang));
            return result;
        }

        if (const std::string_view reservedName = reservedCaptureKeyDisplayName(token);
            !reservedName.empty()) {
            result.errorMessage =
                formatText(lookupText(TextKey::CaptureShortcutErrReservedKey, lang),
                           {reservedName});
            return result;
        }

        const std::string canonical = canonicalCapturePrimaryKey(token);
        if (canonical.empty()) {
            result.errorMessage =
                formatText(lookupText(TextKey::CaptureShortcutErrUnsupportedKey, lang), {token});
            return result;
        }
        result.primaryKey = canonical;
    }

    if (result.primaryKey.empty()) {
        result.errorMessage = std::string(lookupText(TextKey::HotkeyErrPrimaryKeyRequired, lang));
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
    out += result.primaryKey;

    result.canonicalText = std::move(out);
    result.valid = true;
    result.empty = false;
    return result;
}

CaptureShortcutSetValidationResult validateCaptureShortcutSet(
    const CaptureShortcutSet& shortcuts,
    ResolvedLanguage lang) {
    CaptureShortcutSetValidationResult out;

    const std::array<std::pair<CaptureShortcutAction, const std::string*>, 2> entries = {{
        {CaptureShortcutAction::HistoryPrev, &shortcuts.historyPrev},
        {CaptureShortcutAction::HistoryNext, &shortcuts.historyNext},
    }};

    std::unordered_map<std::string, CaptureShortcutAction> seen;

    for (const auto& [action, rawPtr] : entries) {
        const ParsedHotkey parsed = parseAndNormalizeCaptureShortcut(*rawPtr, lang);
        if (!parsed.valid) {
            out.errorMessage = std::string(captureShortcutActionDisplayName(action, lang)) + ": " +
                               parsed.errorMessage;
            return out;
        }

        if (!parsed.empty) {
            if (const auto reasonKey = reservedCaptureComboReasonKey(parsed);
                reasonKey.has_value()) {
                out.errorMessage = formatText(
                    lookupText(TextKey::CaptureShortcutErrReservedCombo, lang),
                    {captureShortcutActionDisplayName(action, lang),
                     parsed.canonicalText,
                     lookupText(*reasonKey, lang)});
                return out;
            }

            const auto it = seen.find(parsed.canonicalText);
            if (it != seen.end()) {
                out.errorMessage = formatText(lookupText(TextKey::CaptureShortcutErrDuplicate, lang),
                                              {parsed.canonicalText,
                                               captureShortcutActionDisplayName(it->second, lang),
                                               captureShortcutActionDisplayName(action, lang)});
                return out;
            }
            seen.emplace(parsed.canonicalText, action);
        }

        switch (action) {
        case CaptureShortcutAction::HistoryPrev:
            out.normalized.historyPrev = parsed.canonicalText;
            break;
        case CaptureShortcutAction::HistoryNext:
            out.normalized.historyNext = parsed.canonicalText;
            break;
        }
    }

    out.ok = true;
    return out;
}

std::string_view captureShortcutActionDisplayName(CaptureShortcutAction action,
                                                  ResolvedLanguage lang) noexcept {
    switch (action) {
    case CaptureShortcutAction::HistoryPrev:
        return lookupText(TextKey::ActionHistoryPrev, lang);
    case CaptureShortcutAction::HistoryNext:
        return lookupText(TextKey::ActionHistoryNext, lang);
    }
    return lookupText(TextKey::ActionUnknown, lang);
}

std::string formatHistoryBadgeHint(std::string_view prevText,
                                   std::string_view nextText,
                                   ResolvedLanguage lang) {
    const auto normalizeSlot = [lang](std::string_view raw) -> std::string {
        const std::string trimmed = trimView(raw);
        if (trimmed.empty()) {
            return {};
        }
        const ParsedHotkey parsed = parseAndNormalizeCaptureShortcut(trimmed, lang);
        if (parsed.valid && !parsed.empty) {
            return parsed.canonicalText;
        }
        return trimmed;
    };

    const std::string prev = normalizeSlot(prevText);
    const std::string next = normalizeSlot(nextText);

    if (!prev.empty() && !next.empty()) {
        return "(" + prev + " / " + next + ")";
    }
    if (!prev.empty()) {
        return formatText(lookupText(TextKey::HistoryBadgeHintPrevOnly, lang), {prev});
    }
    if (!next.empty()) {
        return formatText(lookupText(TextKey::HistoryBadgeHintNextOnly, lang), {next});
    }
    return {};
}

} // namespace aidiediepaste::core
