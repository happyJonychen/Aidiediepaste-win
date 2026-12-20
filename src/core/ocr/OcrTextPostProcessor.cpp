#include "core/ocr/OcrTextPostProcessor.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <string_view>

namespace aidiediepaste::core {
namespace {

std::string_view trimAsciiWhitespace(std::string_view sv) noexcept {
    std::size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start])) != 0) {
        ++start;
    }
    std::size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1U])) != 0) {
        --end;
    }
    return sv.substr(start, end - start);
}

// Decodes one UTF-8 codepoint starting at pos, advancing pos by 1..4 bytes.
char32_t decodeNextUtf8(std::string_view sv, std::size_t& pos) noexcept {
    if (pos >= sv.size()) {
        return 0;
    }
    const auto b0 = static_cast<unsigned char>(sv[pos]);
    if (b0 <= 0x7FU) {
        ++pos;
        return static_cast<char32_t>(b0);
    }
    if ((b0 & 0xE0U) == 0xC0U && pos + 1U < sv.size()) {
        const auto b1 = static_cast<unsigned char>(sv[pos + 1U]);
        if ((b1 & 0xC0U) == 0x80U) {
            pos += 2U;
            return (static_cast<char32_t>(b0 & 0x1FU) << 6U) |
                   static_cast<char32_t>(b1 & 0x3FU);
        }
    }
    if ((b0 & 0xF0U) == 0xE0U && pos + 2U < sv.size()) {
        const auto b1 = static_cast<unsigned char>(sv[pos + 1U]);
        const auto b2 = static_cast<unsigned char>(sv[pos + 2U]);
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U) {
            pos += 3U;
            return (static_cast<char32_t>(b0 & 0x0FU) << 12U) |
                   (static_cast<char32_t>(b1 & 0x3FU) << 6U) |
                   static_cast<char32_t>(b2 & 0x3FU);
        }
    }
    if ((b0 & 0xF8U) == 0xF0U && pos + 3U < sv.size()) {
        const auto b1 = static_cast<unsigned char>(sv[pos + 1U]);
        const auto b2 = static_cast<unsigned char>(sv[pos + 2U]);
        const auto b3 = static_cast<unsigned char>(sv[pos + 3U]);
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U && (b3 & 0xC0U) == 0x80U) {
            pos += 4U;
            return (static_cast<char32_t>(b0 & 0x07U) << 18U) |
                   (static_cast<char32_t>(b1 & 0x3FU) << 12U) |
                   (static_cast<char32_t>(b2 & 0x3FU) << 6U) |
                   static_cast<char32_t>(b3 & 0x3FU);
        }
    }
    ++pos;
    return 0xFFFD;
}

char32_t firstCodepoint(std::string_view sv) noexcept {
    std::size_t pos = 0;
    return decodeNextUtf8(sv, pos);
}

char32_t lastCodepoint(std::string_view sv) noexcept {
    std::size_t pos = 0;
    char32_t last = 0;
    while (pos < sv.size()) {
        last = decodeNextUtf8(sv, pos);
    }
    return last;
}

constexpr bool isCjkFullwidthPunct(char32_t cp) noexcept {
    return (cp >= 0x3000 && cp <= 0x303F) || // CJK Symbols & Punctuation
           (cp >= 0xFE10 && cp <= 0xFE1F) || // Vertical Forms
           (cp >= 0xFE30 && cp <= 0xFE4F) || // CJK Compatibility Forms
           (cp >= 0xFF01 && cp <= 0xFF0F) || // Fullwidth ASCII punctuation
           (cp >= 0xFF1A && cp <= 0xFF20) ||
           (cp >= 0xFF3B && cp <= 0xFF40) ||
           (cp >= 0xFF5B && cp <= 0xFF65) ||
           cp == 0x2018 || cp == 0x2019 ||   // Curly single quotes
           cp == 0x201C || cp == 0x201D ||   // Curly double quotes
           cp == 0x2014 || cp == 0x2026 ||   // Em dash / ellipsis
           cp == 0x00B7;                     // Middle dot
}

constexpr bool isCjkOrFullwidth(char32_t cp) noexcept {
    return (cp >= 0x4E00 && cp <= 0x9FFF) ||   // CJK Unified Ideographs
           (cp >= 0x3400 && cp <= 0x4DBF) ||   // CJK Extension A
           (cp >= 0xF900 && cp <= 0xFAFF) ||   // CJK Compatibility Ideographs
           (cp >= 0x20000 && cp <= 0x2FA1F) || // CJK Extensions B-F & Compat Supplement
           (cp >= 0x3040 && cp <= 0x309F) ||   // Hiragana
           (cp >= 0x30A0 && cp <= 0x30FF) ||   // Katakana
           (cp >= 0xAC00 && cp <= 0xD7AF) ||   // Hangul Syllables
           (cp >= 0xFF00 && cp <= 0xFFEF) ||   // Halfwidth & Fullwidth Forms
           isCjkFullwidthPunct(cp);
}

constexpr bool isClingingClosingPunct(char32_t cp) noexcept {
    switch (cp) {
    case U',':
    case U'.':
    case U':':
    case U';':
    case U'!':
    case U'?':
    case U')':
    case U']':
    case U'}':
    case 0x3001: // ideographic comma
    case 0x3002: // ideographic full stop
    case 0xFF0C: // fullwidth comma
    case 0xFF1A: // fullwidth colon
    case 0xFF1B: // fullwidth semicolon
    case 0xFF01: // fullwidth exclamation
    case 0xFF1F: // fullwidth question
    case 0xFF09: // fullwidth right paren
    case 0x3011: // right black lenticular bracket
    case 0x300B: // right double angle bracket
    case 0x300D: // right corner bracket
    case 0x300F: // right white corner bracket
    case 0x201D: // right double quotation mark
    case 0x2019: // right single quotation mark
        return true;
    default:
        return false;
    }
}

constexpr bool isOpeningPunct(char32_t cp) noexcept {
    switch (cp) {
    case U'(':
    case U'[':
    case U'{':
    case 0xFF08: // fullwidth left paren
    case 0x3010: // left black lenticular bracket
    case 0x300A: // left double angle bracket
    case 0x300C: // left corner bracket
    case 0x300E: // left white corner bracket
    case 0x201C: // left double quotation mark
    case 0x2018: // left single quotation mark
        return true;
    default:
        return false;
    }
}

constexpr bool needsSpaceBetween(char32_t prevLast, char32_t nextFirst) noexcept {
    if (isClingingClosingPunct(nextFirst)) {
        return false;
    }
    if (isOpeningPunct(prevLast)) {
        return false;
    }
    if (isCjkFullwidthPunct(prevLast) || isCjkFullwidthPunct(nextFirst)) {
        return false;
    }
    if (isCjkOrFullwidth(prevLast) && isCjkOrFullwidth(nextFirst)) {
        return false;
    }
    return true;
}

} // namespace

OcrTargetDimensions computeOcrTargetSize(int width, int height, int maxDimension) noexcept {
    if (width <= 0 || height <= 0 || maxDimension <= 0) {
        return {};
    }

    const int longest = std::max(width, height);
    if (longest > maxDimension) {
        const double scale = static_cast<double>(maxDimension) / static_cast<double>(longest);
        const int scaledW = std::clamp(static_cast<int>(std::lround(width * scale)), 1, maxDimension);
        const int scaledH =
            std::clamp(static_cast<int>(std::lround(height * scale)), 1, maxDimension);
        return {.width = scaledW, .height = scaledH, .scaled = true};
    }

    constexpr int kSmallCropThresholdPx = 64;
    if (std::min(width, height) < kSmallCropThresholdPx && longest * 2 <= maxDimension) {
        return {.width = width * 2, .height = height * 2, .scaled = true};
    }

    return {.width = width, .height = height, .scaled = false};
}

std::string joinOcrLines(std::span<const std::vector<std::string>> linesOfWords) {
    std::string result;

    for (const auto& words : linesOfWords) {
        std::string lineOut;
        char32_t prevLastCp = 0;
        bool hasPrev = false;

        for (const auto& rawWord : words) {
            const std::string_view word = trimAsciiWhitespace(rawWord);
            if (word.empty()) {
                continue;
            }
            const char32_t nextFirstCp = firstCodepoint(word);
            if (hasPrev && needsSpaceBetween(prevLastCp, nextFirstCp)) {
                lineOut.push_back(' ');
            }
            lineOut.append(word);
            prevLastCp = lastCodepoint(word);
            hasPrev = true;
        }

        if (!lineOut.empty()) {
            if (!result.empty()) {
                result.push_back('\n');
            }
            result.append(lineOut);
        }
    }

    return result;
}

std::string joinOcrLineSegments(std::span<const std::string> segments,
                                std::span<const int> horizontalGapsPx,
                                int referenceLineHeightPx) {
    std::string lineOut;
    char32_t prevLastCp = 0;
    bool hasPrev = false;

    for (std::size_t i = 0; i < segments.size(); ++i) {
        const std::string_view seg = trimAsciiWhitespace(segments[i]);
        if (seg.empty()) {
            continue;
        }
        const char32_t nextFirstCp = firstCodepoint(seg);
        if (hasPrev) {
            const bool wideGap =
                referenceLineHeightPx > 0 &&
                i > 0 &&
                (i - 1U) < horizontalGapsPx.size() &&
                horizontalGapsPx[i - 1U] > referenceLineHeightPx;
            if (wideGap || needsSpaceBetween(prevLastCp, nextFirstCp)) {
                lineOut.push_back(' ');
            }
        }
        lineOut.append(seg);
        prevLastCp = lastCodepoint(seg);
        hasPrev = true;
    }

    return lineOut;
}

} // namespace aidiediepaste::core
