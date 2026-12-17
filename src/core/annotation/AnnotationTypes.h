#pragma once

#include "core/capture/GeometryTypes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace aidiediepaste::core {

struct RgbaColor {
    std::uint8_t r = 239;
    std::uint8_t g = 68;
    std::uint8_t b = 68;
    std::uint8_t a = 255;

    [[nodiscard]] constexpr std::uint32_t toArgb32() const noexcept {
        return (static_cast<std::uint32_t>(a) << 24u) |
               (static_cast<std::uint32_t>(r) << 16u) |
               (static_cast<std::uint32_t>(g) << 8u) |
               static_cast<std::uint32_t>(b);
    }

    [[nodiscard]] static constexpr RgbaColor fromArgb32(std::uint32_t argb) noexcept {
        return {
            static_cast<std::uint8_t>((argb >> 16u) & 0xFFu),
            static_cast<std::uint8_t>((argb >> 8u) & 0xFFu),
            static_cast<std::uint8_t>(argb & 0xFFu),
            static_cast<std::uint8_t>((argb >> 24u) & 0xFFu),
        };
    }

    [[nodiscard]] constexpr bool operator==(const RgbaColor&) const noexcept = default;
};

enum class AnnotationTool {
    None,
    Box,
    Arrow,
    Text,
    Mosaic,
};

enum class MosaicShape {
    Brush,
    Rect,
};

// All annotation coordinates and stroke/font/block sizes are stored in global physical pixels
// so preview and exported Copy/Save output are 100% pixel-locked across mixed-DPI monitors.

struct BoxAnnotation {
    PhysicalRect bounds;
    RgbaColor color;
    int strokeWidthPx = 3;

    [[nodiscard]] constexpr bool operator==(const BoxAnnotation&) const noexcept = default;
};

struct ArrowAnnotation {
    PhysicalPoint start;
    PhysicalPoint end;
    RgbaColor color;
    int strokeWidthPx = 3;

    [[nodiscard]] constexpr bool operator==(const ArrowAnnotation&) const noexcept = default;
};

struct TextAnnotation {
    PhysicalPoint anchor; // Top-left in global physical pixels
    std::string utf8Text;
    RgbaColor color;
    int fontPixelSize = 24; // Physical pixel font height
    std::string fontFamily = "Segoe UI";
    PhysicalSize measuredSize{0, 0}; // Exact physical text box size populated by UI renderer

    [[nodiscard]] bool operator==(const TextAnnotation&) const noexcept = default;
};

struct MosaicAnnotation {
    MosaicShape shape = MosaicShape::Brush;
    std::vector<PhysicalPoint> points; // Used when shape == MosaicShape::Brush
    PhysicalRect rect;                 // Used when shape == MosaicShape::Rect
    int brushWidthPx = 28;             // Physical pixels
    int blockSizePx = 12;              // Physical pixels

    [[nodiscard]] bool operator==(const MosaicAnnotation&) const noexcept = default;
};

using AnnotationItem =
    std::variant<BoxAnnotation, ArrowAnnotation, TextAnnotation, MosaicAnnotation>;

// True Euclidean floor division (avoids C++ truncating-toward-zero seam at coordinate 0
// when aligning global mosaic blocks across monitors with negative coordinates).
[[nodiscard]] constexpr int floorDiv(int value, int divisor) noexcept {
    if (divisor == 0) {
        return 0;
    }
    int q = value / divisor;
    const int r = value % divisor;
    if (r != 0 && ((r < 0) != (divisor < 0))) {
        --q;
    }
    return q;
}

[[nodiscard]] inline bool isAnnotationValid(const AnnotationItem& item) noexcept {
    return std::visit(
        [](const auto& shape) -> bool {
            using T = std::decay_t<decltype(shape)>;
            if constexpr (std::is_same_v<T, BoxAnnotation>) {
                return !shape.bounds.isEmpty() && shape.strokeWidthPx > 0;
            } else if constexpr (std::is_same_v<T, ArrowAnnotation>) {
                return shape.start != shape.end && shape.strokeWidthPx > 0;
            } else if constexpr (std::is_same_v<T, TextAnnotation>) {
                if (shape.fontPixelSize <= 0) {
                    return false;
                }
                for (const char ch : shape.utf8Text) {
                    if (std::isspace(static_cast<unsigned char>(ch)) == 0) {
                        return true;
                    }
                }
                return false;
            } else if constexpr (std::is_same_v<T, MosaicAnnotation>) {
                if (shape.blockSizePx <= 0) {
                    return false;
                }
                if (shape.shape == MosaicShape::Rect) {
                    return !shape.rect.isEmpty();
                }
                return !shape.points.empty() && shape.brushWidthPx > 0;
            }
        },
        item);
}

// Returns exact measured physical bounds for a TextAnnotation when measuredSize is populated,
// or a conservative pure-C++ fallback estimate when unmeasured.
[[nodiscard]] inline PhysicalRect textEffectiveBounds(const TextAnnotation& text) noexcept {
    if (text.utf8Text.empty()) {
        return {};
    }
    if (!text.measuredSize.isEmpty()) {
        return {text.anchor.x, text.anchor.y, text.measuredSize.width, text.measuredSize.height};
    }

    int lines = 1;
    int maxLineChars = 0;
    int currentLineChars = 0;
    for (const char ch : text.utf8Text) {
        if (ch == '\n') {
            maxLineChars = std::max(maxLineChars, currentLineChars);
            currentLineChars = 0;
            ++lines;
        } else {
            ++currentLineChars;
        }
    }
    maxLineChars = std::max(maxLineChars, currentLineChars);
    const int px = std::max(8, text.fontPixelSize);
    const int estW = std::max(px * 2, maxLineChars * px + px);
    const int estH = static_cast<int>(std::ceil(lines * px * 1.45));
    return {text.anchor.x, text.anchor.y, estW, estH};
}

// Returns a conservative physical bounding rectangle covering full visual extent
// (including stroke widths, arrowhead wings, brush radius, mosaic block alignment, and AA margin)
// so minimal dirty-rect repaints never leave pixel trails during fast dragging.
[[nodiscard]] inline PhysicalRect annotationBounds(const AnnotationItem& item) noexcept {
    return std::visit(
        [](const auto& shape) -> PhysicalRect {
            using T = std::decay_t<decltype(shape)>;
            if constexpr (std::is_same_v<T, BoxAnnotation>) {
                if (shape.bounds.isEmpty()) {
                    return {};
                }
                const int pad = (std::max(1, shape.strokeWidthPx) + 1) / 2 + 4;
                return {
                    shape.bounds.x - pad,
                    shape.bounds.y - pad,
                    shape.bounds.width + pad * 2,
                    shape.bounds.height + pad * 2,
                };
            } else if constexpr (std::is_same_v<T, ArrowAnnotation>) {
                const PhysicalRect base = PhysicalRect::fromPoints(shape.start, shape.end);
                const double dx = static_cast<double>(shape.end.x - shape.start.x);
                const double dy = static_cast<double>(shape.end.y - shape.start.y);
                const double len = std::hypot(dx, dy);
                const double headLen = std::clamp(
                    static_cast<double>(std::max(1, shape.strokeWidthPx)) * 4.2,
                    12.0,
                    std::max(12.0, len * 0.65));
                const int pad =
                    static_cast<int>(std::ceil(headLen * 0.6)) + std::max(1, shape.strokeWidthPx) + 6;
                return {
                    base.x - pad,
                    base.y - pad,
                    base.width + pad * 2,
                    base.height + pad * 2,
                };
            } else if constexpr (std::is_same_v<T, TextAnnotation>) {
                const PhysicalRect eff = textEffectiveBounds(shape);
                if (eff.isEmpty()) {
                    return {};
                }
                const int pad = 8;
                return {
                    eff.x - pad,
                    eff.y - pad,
                    eff.width + pad * 2,
                    eff.height + pad * 2,
                };
            } else if constexpr (std::is_same_v<T, MosaicAnnotation>) {
                const int blockPad = std::max(1, shape.blockSizePx) + 4;
                if (shape.shape == MosaicShape::Rect) {
                    if (shape.rect.isEmpty()) {
                        return {};
                    }
                    return {
                        shape.rect.x - blockPad,
                        shape.rect.y - blockPad,
                        shape.rect.width + blockPad * 2,
                        shape.rect.height + blockPad * 2,
                    };
                }
                if (shape.points.empty()) {
                    return {};
                }
                int minX = shape.points.front().x;
                int maxX = minX;
                int minY = shape.points.front().y;
                int maxY = minY;
                for (const auto& pt : shape.points) {
                    minX = std::min(minX, pt.x);
                    maxX = std::max(maxX, pt.x);
                    minY = std::min(minY, pt.y);
                    maxY = std::max(maxY, pt.y);
                }
                const int pad = (std::max(1, shape.brushWidthPx) + 1) / 2 + blockPad;
                return {
                    minX - pad,
                    minY - pad,
                    (maxX - minX) + pad * 2,
                    (maxY - minY) + pad * 2,
                };
            }
        },
        item);
}

[[nodiscard]] inline AnnotationItem translatedAnnotation(const AnnotationItem& item,
                                                         int dx,
                                                         int dy) {
    return std::visit(
        [dx, dy](const auto& shape) -> AnnotationItem {
            using T = std::decay_t<decltype(shape)>;
            T copy = shape;
            if constexpr (std::is_same_v<T, BoxAnnotation>) {
                copy.bounds.x += dx;
                copy.bounds.y += dy;
            } else if constexpr (std::is_same_v<T, ArrowAnnotation>) {
                copy.start.x += dx;
                copy.start.y += dy;
                copy.end.x += dx;
                copy.end.y += dy;
            } else if constexpr (std::is_same_v<T, TextAnnotation>) {
                copy.anchor.x += dx;
                copy.anchor.y += dy;
            } else if constexpr (std::is_same_v<T, MosaicAnnotation>) {
                copy.rect.x += dx;
                copy.rect.y += dy;
                for (auto& pt : copy.points) {
                    pt.x += dx;
                    pt.y += dy;
                }
            }
            return copy;
        },
        item);
}

} // namespace aidiediepaste::core
