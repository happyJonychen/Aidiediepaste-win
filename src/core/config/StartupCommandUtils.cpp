#include "core/config/StartupCommandUtils.h"

#include <cstddef>

namespace aidiediepaste::core {
namespace {

[[nodiscard]] constexpr bool isAsciiWhitespace(char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

[[nodiscard]] constexpr char toLowerAscii(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch + ('a' - 'A'));
    }
    return ch;
}

[[nodiscard]] std::string_view trimAscii(std::string_view sv) noexcept {
    std::size_t start = 0;
    while (start < sv.size() && isAsciiWhitespace(sv[start])) {
        ++start;
    }
    std::size_t end = sv.size();
    while (end > start && isAsciiWhitespace(sv[end - 1])) {
        --end;
    }
    return sv.substr(start, end - start);
}

[[nodiscard]] bool startsWithCaseInsensitiveAscii(std::string_view text,
                                                  std::string_view prefix) noexcept {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (toLowerAscii(text[i]) != toLowerAscii(prefix[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::string normalizeWindowsPath(std::string_view raw) {
    const std::string_view trimmed = trimAscii(raw);
    if (trimmed.empty()) {
        return {};
    }

    std::string slashed;
    slashed.reserve(trimmed.size());
    for (const char ch : trimmed) {
        slashed.push_back(ch == '/' ? '\\' : ch);
    }

    std::string_view view(slashed);
    bool isUnc = false;
    if (startsWithCaseInsensitiveAscii(view, "\\\\?\\UNC\\")) {
        view.remove_prefix(8);
        isUnc = true;
    } else if (view.starts_with("\\\\?\\")) {
        view.remove_prefix(4);
    } else if (view.starts_with("\\\\")) {
        view.remove_prefix(2);
        isUnc = true;
    }

    std::string normalized;
    normalized.reserve(view.size() + (isUnc ? 2U : 0U));
    if (isUnc) {
        normalized.append("\\\\");
    }

    bool prevWasSlash = isUnc;
    for (const char ch : view) {
        if (ch == '\\') {
            if (!prevWasSlash) {
                normalized.push_back('\\');
                prevWasSlash = true;
            }
        } else {
            normalized.push_back(toLowerAscii(ch));
            prevWasSlash = false;
        }
    }

    while (normalized.size() > 1 && normalized.back() == '\\') {
        const bool isDriveRoot =
            (normalized.size() == 3 && normalized[1] == ':' && normalized[2] == '\\');
        const bool isUncPrefixOnly = (isUnc && normalized.size() == 2);
        if (isDriveRoot || isUncPrefixOnly) {
            break;
        }
        normalized.pop_back();
    }

    return normalized;
}

} // namespace

std::string formatStartupCommand(std::string_view exePath) {
    std::string_view trimmed = trimAscii(exePath);
    if (trimmed.size() >= 2 && trimmed.front() == '"' && trimmed.back() == '"') {
        trimmed = trimAscii(trimmed.substr(1, trimmed.size() - 2));
    }
    if (trimmed.empty()) {
        return {};
    }

    std::string formatted;
    formatted.reserve(trimmed.size() + 2U);
    formatted.push_back('"');
    formatted.append(trimmed);
    formatted.push_back('"');
    return formatted;
}

std::string extractStartupExecutablePath(std::string_view regCommand) {
    const std::string_view trimmed = trimAscii(regCommand);
    if (trimmed.empty()) {
        return {};
    }

    if (trimmed.front() == '"') {
        const std::size_t closeQuote = trimmed.find('"', 1);
        if (closeQuote != std::string_view::npos) {
            return std::string(trimAscii(trimmed.substr(1, closeQuote - 1)));
        }
        return std::string(trimAscii(trimmed.substr(1)));
    }

    // Unquoted command: handle Windows paths that contain spaces before ".exe"
    // (e.g. C:\My Tools\Aidiediepaste.exe --tray) by locating a ".exe" token boundary.
    if (trimmed.size() >= 4) {
        for (std::size_t i = 0; i + 4 <= trimmed.size(); ++i) {
            if (trimmed[i] == '.' &&
                toLowerAscii(trimmed[i + 1]) == 'e' &&
                toLowerAscii(trimmed[i + 2]) == 'x' &&
                toLowerAscii(trimmed[i + 3]) == 'e') {
                const std::size_t afterExt = i + 4;
                if (afterExt == trimmed.size() || isAsciiWhitespace(trimmed[afterExt])) {
                    return std::string(trimAscii(trimmed.substr(0, afterExt)));
                }
            }
        }
    }

    // Fallback for non-.exe unquoted commands: stop at first whitespace.
    for (std::size_t i = 0; i < trimmed.size(); ++i) {
        if (isAsciiWhitespace(trimmed[i])) {
            return std::string(trimmed.substr(0, i));
        }
    }

    return std::string(trimmed);
}

bool isSameWindowsExecutablePath(std::string_view lhs, std::string_view rhs) {
    const std::string normL = normalizeWindowsPath(lhs);
    const std::string normR = normalizeWindowsPath(rhs);
    if (normL.empty() || normR.empty()) {
        return false;
    }
    return normL == normR;
}

bool isStartupApprovedBinaryDisabled(std::span<const std::uint8_t> data) noexcept {
    if (data.empty()) {
        return false;
    }
    return (data[0] & 0x01U) != 0U;
}

} // namespace aidiediepaste::core
