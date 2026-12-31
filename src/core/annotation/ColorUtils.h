#pragma once

#include "core/annotation/AnnotationTypes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aidiediepaste::core {

inline constexpr std::size_t kMaxRecentCustomColors = 6;

// Built-in AnnotationStyleBar preset swatches (canonical RGB values shared by UI, settings,
// and recent-custom-color filtering so presets are never duplicated into the recent row).
inline constexpr std::array<RgbaColor, 7> kAnnotationPresetColors = {{
    {0xEF, 0x44, 0x44, 255}, // Red
    {0xF5, 0x9E, 0x0B, 255}, // Orange
    {0xEA, 0xB3, 0x08, 255}, // Yellow
    {0x22, 0xC5, 0x5E, 255}, // Green
    {0x3B, 0x82, 0xF6, 255}, // Blue
    {0xFF, 0xFF, 0xFF, 255}, // White
    {0x0F, 0x17, 0x2A, 255}, // Black
}};

struct HsvColor {
    double hue = 0.0;        // Degrees in [0.0, 360.0)
    double saturation = 1.0; // Normalized [0.0, 1.0]
    double value = 1.0;      // Normalized [0.0, 1.0]
};

[[nodiscard]] constexpr bool sameRgb(RgbaColor a, RgbaColor b) noexcept {
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

[[nodiscard]] constexpr bool isPresetAnnotationColor(
    RgbaColor color,
    std::span<const RgbaColor> presetColors = kAnnotationPresetColors) noexcept {
    for (const RgbaColor& preset : presetColors) {
        if (sameRgb(color, preset)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline double normalizeHueDegrees(double hue) noexcept {
    if (!std::isfinite(hue)) {
        return 0.0;
    }
    double h = std::fmod(hue, 360.0);
    if (h < 0.0) {
        h += 360.0;
    }
    if (h >= 360.0 || h == 0.0) {
        h = 0.0;
    }
    return h;
}

[[nodiscard]] inline HsvColor rgbToHsv(RgbaColor rgb) noexcept {
    const double r = static_cast<double>(rgb.r) / 255.0;
    const double g = static_cast<double>(rgb.g) / 255.0;
    const double b = static_cast<double>(rgb.b) / 255.0;

    const double cMax = std::max({r, g, b});
    const double cMin = std::min({r, g, b});
    const double delta = cMax - cMin;

    double h = 0.0;
    if (delta > 0.0) {
        if (cMax == r) {
            h = 60.0 * ((g - b) / delta);
        } else if (cMax == g) {
            h = 60.0 * (((b - r) / delta) + 2.0);
        } else {
            h = 60.0 * (((r - g) / delta) + 4.0);
        }
        h = normalizeHueDegrees(h);
    }

    const double s = (cMax > 0.0) ? (delta / cMax) : 0.0;
    const double v = cMax;
    return {h, s, v};
}

// Preserves `fallbackHue` on achromatic colors (gray/white/black where S == 0 or V == 0)
// so UI sliders never unexpectedly snap hue back to 0 degrees red.
[[nodiscard]] inline HsvColor rgbToHsvPreservingHue(RgbaColor rgb, double fallbackHue) noexcept {
    HsvColor hsv = rgbToHsv(rgb);
    if (hsv.saturation <= 1e-6 || hsv.value <= 1e-6) {
        hsv.hue = normalizeHueDegrees(fallbackHue);
    }
    return hsv;
}

[[nodiscard]] inline RgbaColor hsvToRgb(HsvColor hsv) noexcept {
    const double h = normalizeHueDegrees(hsv.hue);
    const double s = std::isfinite(hsv.saturation) ? std::clamp(hsv.saturation, 0.0, 1.0) : 0.0;
    const double v = std::isfinite(hsv.value) ? std::clamp(hsv.value, 0.0, 1.0) : 0.0;

    const double c = v * s;
    const double sectorPos = h / 60.0;
    const double x = c * (1.0 - std::abs(std::fmod(sectorPos, 2.0) - 1.0));
    const double m = v - c;

    double rf = 0.0;
    double gf = 0.0;
    double bf = 0.0;
    const int sector = static_cast<int>(std::floor(sectorPos)) % 6;
    switch (sector) {
    case 0:
        rf = c;
        gf = x;
        bf = 0.0;
        break;
    case 1:
        rf = x;
        gf = c;
        bf = 0.0;
        break;
    case 2:
        rf = 0.0;
        gf = c;
        bf = x;
        break;
    case 3:
        rf = 0.0;
        gf = x;
        bf = c;
        break;
    case 4:
        rf = x;
        gf = 0.0;
        bf = c;
        break;
    default:
        rf = c;
        gf = 0.0;
        bf = x;
        break;
    }

    const auto toByte = [](double ch) noexcept -> std::uint8_t {
        const long rounded = std::lround(std::clamp(ch, 0.0, 1.0) * 255.0);
        return static_cast<std::uint8_t>(std::clamp<long>(rounded, 0L, 255L));
    };

    return RgbaColor{
        toByte(rf + m),
        toByte(gf + m),
        toByte(bf + m),
        255U,
    };
}

// Formats canonical uppercase "#RRGGBB" (always opaque annotation palette color).
[[nodiscard]] inline std::string formatHexColor(RgbaColor color) {
    constexpr char kHexDigits[] = "0123456789ABCDEF";
    std::string out(7U, '#');
    out[1] = kHexDigits[(color.r >> 4U) & 0x0FU];
    out[2] = kHexDigits[color.r & 0x0FU];
    out[3] = kHexDigits[(color.g >> 4U) & 0x0FU];
    out[4] = kHexDigits[color.g & 0x0FU];
    out[5] = kHexDigits[(color.b >> 4U) & 0x0FU];
    out[6] = kHexDigits[color.b & 0x0FU];
    return out;
}

// Parses trimmed `#RRGGBB`, `RRGGBB`, `#RGB`, or `RGB` (case-insensitive) into opaque RgbaColor.
[[nodiscard]] constexpr std::optional<RgbaColor> parseHexColor(std::string_view text) noexcept {
    const auto isWs = [](char ch) noexcept {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (!text.empty() && isWs(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && isWs(text.back())) {
        text.remove_suffix(1);
    }
    if (!text.empty() && text.front() == '#') {
        text.remove_prefix(1);
    }

    const auto hexNibble = [](char ch) noexcept -> int {
        if (ch >= '0' && ch <= '9') {
            return ch - '0';
        }
        if (ch >= 'a' && ch <= 'f') {
            return 10 + (ch - 'a');
        }
        if (ch >= 'A' && ch <= 'F') {
            return 10 + (ch - 'A');
        }
        return -1;
    };

    if (text.size() == 3U) {
        const int r = hexNibble(text[0]);
        const int g = hexNibble(text[1]);
        const int b = hexNibble(text[2]);
        if (r < 0 || g < 0 || b < 0) {
            return std::nullopt;
        }
        return RgbaColor{
            static_cast<std::uint8_t>((r << 4) | r),
            static_cast<std::uint8_t>((g << 4) | g),
            static_cast<std::uint8_t>((b << 4) | b),
            255U,
        };
    }

    if (text.size() == 6U) {
        const int r1 = hexNibble(text[0]);
        const int r2 = hexNibble(text[1]);
        const int g1 = hexNibble(text[2]);
        const int g2 = hexNibble(text[3]);
        const int b1 = hexNibble(text[4]);
        const int b2 = hexNibble(text[5]);
        if (r1 < 0 || r2 < 0 || g1 < 0 || g2 < 0 || b1 < 0 || b2 < 0) {
            return std::nullopt;
        }
        return RgbaColor{
            static_cast<std::uint8_t>((r1 << 4) | r2),
            static_cast<std::uint8_t>((g1 << 4) | g2),
            static_cast<std::uint8_t>((b1 << 4) | b2),
            255U,
        };
    }

    return std::nullopt;
}

// Formats decimal RGB triplet "R, G, B" (reusable by Color Picker).
[[nodiscard]] inline std::string formatRgbColor(RgbaColor color) {
    return std::to_string(static_cast<unsigned int>(color.r)) + ", " +
           std::to_string(static_cast<unsigned int>(color.g)) + ", " +
           std::to_string(static_cast<unsigned int>(color.b));
}

enum class ColorCopyFormat {
    Hex,
    Rgb,
};

[[nodiscard]] constexpr ColorCopyFormat toggleColorCopyFormat(ColorCopyFormat format) noexcept {
    return (format == ColorCopyFormat::Hex) ? ColorCopyFormat::Rgb : ColorCopyFormat::Hex;
}

[[nodiscard]] inline std::string formatColorForCopy(RgbaColor color, ColorCopyFormat format) {
    return (format == ColorCopyFormat::Rgb) ? formatRgbColor(color) : formatHexColor(color);
}

[[nodiscard]] constexpr std::string_view colorCopyFormatToKey(ColorCopyFormat format) noexcept {
    return (format == ColorCopyFormat::Rgb) ? "rgb" : "hex";
}

[[nodiscard]] constexpr ColorCopyFormat colorCopyFormatFromKey(std::string_view key) noexcept {
    const auto isWs = [](char ch) noexcept {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (!key.empty() && isWs(key.front())) {
        key.remove_prefix(1);
    }
    while (!key.empty() && isWs(key.back())) {
        key.remove_suffix(1);
    }
    const auto toLower = [](char ch) noexcept -> char {
        return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch + ('a' - 'A')) : ch;
    };
    if (key.size() == 3U && toLower(key[0]) == 'r' && toLower(key[1]) == 'g' &&
        toLower(key[2]) == 'b') {
        return ColorCopyFormat::Rgb;
    }
    return ColorCopyFormat::Hex;
}

// Records a custom annotation color in MRU order (skips built-in preset swatches, deduplicates by
// RGB, promotes to front, and caps at kMaxRecentCustomColors). Returns true iff `recent` changed.
inline bool recordRecentCustomColor(
    std::vector<RgbaColor>& recent,
    RgbaColor color,
    std::span<const RgbaColor> presetColors = kAnnotationPresetColors) {
    color.a = 255U;
    if (isPresetAnnotationColor(color, presetColors)) {
        return false;
    }

    if (!recent.empty() && sameRgb(recent.front(), color) && recent.front().a == 255U &&
        recent.size() <= kMaxRecentCustomColors) {
        return false;
    }

    const std::vector<RgbaColor> previous = recent;

    recent.erase(std::remove_if(recent.begin(),
                                recent.end(),
                                [color](const RgbaColor& existing) {
                                    return sameRgb(existing, color);
                                }),
                 recent.end());
    recent.insert(recent.begin(), color);
    if (recent.size() > kMaxRecentCustomColors) {
        recent.resize(kMaxRecentCustomColors);
    }
    return recent != previous;
}

// Serializes recent custom colors as semicolon-delimited canonical "#RRGGBB" tokens
// (avoids QSettings::IniFormat's unquoted comma-list splitting quirk).
[[nodiscard]] inline std::string serializeRecentCustomColors(std::span<const RgbaColor> colors) {
    std::string out;
    std::vector<RgbaColor> emitted;
    emitted.reserve(kMaxRecentCustomColors);

    for (RgbaColor c : colors) {
        if (emitted.size() >= kMaxRecentCustomColors) {
            break;
        }
        c.a = 255U;
        const bool dup = std::any_of(
            emitted.begin(), emitted.end(), [c](const RgbaColor& e) { return sameRgb(e, c); });
        if (dup) {
            continue;
        }
        emitted.push_back(c);
        if (!out.empty()) {
            out.push_back(';');
        }
        out += formatHexColor(c);
    }
    return out;
}

// Parses semicolon-delimited recent custom colors, ignoring malformed tokens, skipping presets,
// deduplicating by RGB while preserving order, and capping at kMaxRecentCustomColors.
[[nodiscard]] inline std::vector<RgbaColor> parseRecentCustomColors(
    std::string_view encoded,
    std::span<const RgbaColor> presetColors = {}) {
    std::vector<RgbaColor> out;
    out.reserve(kMaxRecentCustomColors);

    std::size_t pos = 0;
    while (pos <= encoded.size() && out.size() < kMaxRecentCustomColors) {
        const std::size_t sep = encoded.find(';', pos);
        const std::string_view token =
            (sep == std::string_view::npos) ? encoded.substr(pos)
                                            : encoded.substr(pos, sep - pos);
        if (const auto parsed = parseHexColor(token)) {
            if (!isPresetAnnotationColor(*parsed, presetColors)) {
                const bool dup = std::any_of(
                    out.begin(), out.end(), [c = *parsed](const RgbaColor& e) {
                        return sameRgb(e, c);
                    });
                if (!dup) {
                    out.push_back(*parsed);
                }
            }
        }
        if (sep == std::string_view::npos) {
            break;
        }
        pos = sep + 1U;
    }

    return out;
}

} // namespace aidiediepaste::core
