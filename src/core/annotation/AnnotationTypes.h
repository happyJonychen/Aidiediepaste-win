#pragma once

#include "core/capture/GeometryTypes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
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
    Brush,
    Text,
    Mosaic,
    Eraser,
};

enum class MosaicShape {
    Brush,
    Rect,
};

enum class LineHeadStyle {
    Arrow,
    None,
};

enum class LineStrokeStyle {
    Solid,
    Dashed,
};

enum class ArrowLinePreset {
    SolidArrow,
    DashedArrow,
    SolidLine,
    DashedLine,
};

[[nodiscard]] constexpr LineHeadStyle headStyleForPreset(ArrowLinePreset preset) noexcept {
    switch (preset) {
    case ArrowLinePreset::SolidArrow:
    case ArrowLinePreset::DashedArrow:
        return LineHeadStyle::Arrow;
    case ArrowLinePreset::SolidLine:
    case ArrowLinePreset::DashedLine:
        return LineHeadStyle::None;
    }
    return LineHeadStyle::Arrow;
}

[[nodiscard]] constexpr LineStrokeStyle strokeStyleForPreset(ArrowLinePreset preset) noexcept {
    switch (preset) {
    case ArrowLinePreset::SolidArrow:
    case ArrowLinePreset::SolidLine:
        return LineStrokeStyle::Solid;
    case ArrowLinePreset::DashedArrow:
    case ArrowLinePreset::DashedLine:
        return LineStrokeStyle::Dashed;
    }
    return LineStrokeStyle::Solid;
}

[[nodiscard]] constexpr ArrowLinePreset arrowLinePresetFromStyles(
    LineHeadStyle head,
    LineStrokeStyle stroke) noexcept {
    if (head == LineHeadStyle::None) {
        return stroke == LineStrokeStyle::Dashed ? ArrowLinePreset::DashedLine
                                                 : ArrowLinePreset::SolidLine;
    }
    return stroke == LineStrokeStyle::Dashed ? ArrowLinePreset::DashedArrow
                                             : ArrowLinePreset::SolidArrow;
}

[[nodiscard]] constexpr std::string_view arrowLinePresetToKey(ArrowLinePreset preset) noexcept {
    switch (preset) {
    case ArrowLinePreset::SolidArrow:
        return "solid_arrow";
    case ArrowLinePreset::DashedArrow:
        return "dashed_arrow";
    case ArrowLinePreset::SolidLine:
        return "solid_line";
    case ArrowLinePreset::DashedLine:
        return "dashed_line";
    }
    return "solid_arrow";
}

[[nodiscard]] constexpr std::string_view arrowLinePresetDisplayName(
    ArrowLinePreset preset) noexcept {
    switch (preset) {
    case ArrowLinePreset::SolidArrow:
        return "Solid Arrow";
    case ArrowLinePreset::DashedArrow:
        return "Dashed Arrow";
    case ArrowLinePreset::SolidLine:
        return "Solid Line";
    case ArrowLinePreset::DashedLine:
        return "Dashed Line";
    }
    return "Solid Arrow";
}

[[nodiscard]] constexpr ArrowLinePreset arrowLinePresetFromKey(std::string_view key) noexcept {
    const auto isWs = [](char ch) noexcept {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (!key.empty() && isWs(key.front())) {
        key.remove_prefix(1);
    }
    while (!key.empty() && isWs(key.back())) {
        key.remove_suffix(1);
    }

    const auto eqAscii = [](std::string_view a, std::string_view b) noexcept {
        if (a.size() != b.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a.size(); ++i) {
            const char ca = (a[i] >= 'A' && a[i] <= 'Z') ? static_cast<char>(a[i] + ('a' - 'A')) : a[i];
            const char cb = (b[i] >= 'A' && b[i] <= 'Z') ? static_cast<char>(b[i] + ('a' - 'A')) : b[i];
            if (ca != cb) {
                return false;
            }
        }
        return true;
    };

    if (eqAscii(key, "dashed_arrow")) {
        return ArrowLinePreset::DashedArrow;
    }
    if (eqAscii(key, "solid_line")) {
        return ArrowLinePreset::SolidLine;
    }
    if (eqAscii(key, "dashed_line")) {
        return ArrowLinePreset::DashedLine;
    }
    return ArrowLinePreset::SolidArrow;
}

// All annotation coordinates and stroke/font/block sizes are stored in global physical pixels
// so preview and exported Copy/Save output are 100% pixel-locked across mixed-DPI monitors.

inline constexpr int kMinAnnotationStrokeWidthPx = 1;
inline constexpr int kMaxAnnotationStrokeWidthPx = 24;
inline constexpr int kDefaultAnnotationStrokeWidthPx = 4;

inline constexpr int kMinMosaicBlockSizePx = 4;
inline constexpr int kMaxMosaicBlockSizePx = 36;
inline constexpr int kDefaultMosaicBlockSizePx = 12;

inline constexpr int kMinMosaicBrushWidthPx = 8;
inline constexpr int kMaxMosaicBrushWidthPx = 64;
inline constexpr int kDefaultMosaicBrushWidthPx = 28;

inline constexpr int kMinEraserDiameterPx = 8;
inline constexpr int kMaxEraserDiameterPx = 64;
inline constexpr int kDefaultEraserDiameterPx = 20;

inline constexpr int kBrushPointDecimationMinDistPx = 2;

[[nodiscard]] constexpr int clampAnnotationStrokeWidth(int widthPx) noexcept {
    return std::clamp(widthPx, kMinAnnotationStrokeWidthPx, kMaxAnnotationStrokeWidthPx);
}

[[nodiscard]] constexpr int clampMosaicBlockSize(int blockSizePx) noexcept {
    return std::clamp(blockSizePx, kMinMosaicBlockSizePx, kMaxMosaicBlockSizePx);
}

[[nodiscard]] constexpr int clampMosaicBrushWidth(int brushWidthPx) noexcept {
    return std::clamp(brushWidthPx, kMinMosaicBrushWidthPx, kMaxMosaicBrushWidthPx);
}

[[nodiscard]] constexpr int clampEraserDiameter(int diameterPx) noexcept {
    return std::clamp(diameterPx, kMinEraserDiameterPx, kMaxEraserDiameterPx);
}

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
    LineHeadStyle headStyle = LineHeadStyle::Arrow;
    LineStrokeStyle strokeStyle = LineStrokeStyle::Solid;

    [[nodiscard]] constexpr bool operator==(const ArrowAnnotation&) const noexcept = default;
};

struct BrushAnnotation {
    std::vector<PhysicalPoint> points; // Global physical pixels
    RgbaColor color;
    int strokeWidthPx = kDefaultAnnotationStrokeWidthPx;
    // Inclusive physical point AABB {minX, minY, (maxX - minX) + 1, (maxY - minY) + 1}.
    // Derived cache: omitted from operator== so aggregate-initialized strokes compare cleanly.
    PhysicalRect cachedPointBounds;

    [[nodiscard]] bool operator==(const BrushAnnotation& other) const noexcept {
        return points == other.points && color == other.color &&
               strokeWidthPx == other.strokeWidthPx;
    }
};

// Computes inclusive physical AABB {minX, minY, spanX + 1, spanY + 1} for non-empty brush points.
[[nodiscard]] inline PhysicalRect computeBrushPointBounds(
    std::span<const PhysicalPoint> points) noexcept {
    if (points.empty()) {
        return {};
    }
    int minX = points.front().x;
    int maxX = minX;
    int minY = points.front().y;
    int maxY = minY;
    for (const PhysicalPoint& pt : points) {
        minX = std::min(minX, pt.x);
        maxX = std::max(maxX, pt.x);
        minY = std::min(minY, pt.y);
        maxY = std::max(maxY, pt.y);
    }
    return {minX, minY, (maxX - minX) + 1, (maxY - minY) + 1};
}

[[nodiscard]] inline PhysicalRect brushPointsBounds(const BrushAnnotation& brush) noexcept {
    if (brush.points.empty()) {
        return {};
    }
    if (!brush.cachedPointBounds.isEmpty()) {
        return brush.cachedPointBounds;
    }
    return computeBrushPointBounds(brush.points);
}

// Appends `pt` to `brush.points` if it is the first point or at least `minDistPx` away from the
// previous point, keeping `brush.cachedPointBounds` updated in O(1). Returns true iff appended.
inline bool appendBrushPointDecimated(BrushAnnotation& brush,
                                      PhysicalPoint pt,
                                      int minDistPx = kBrushPointDecimationMinDistPx) {
    if (brush.points.empty()) {
        brush.points.push_back(pt);
        brush.cachedPointBounds = {pt.x, pt.y, 1, 1};
        return true;
    }
    const PhysicalPoint& last = brush.points.back();
    const std::int64_t dx = static_cast<std::int64_t>(pt.x) - static_cast<std::int64_t>(last.x);
    const std::int64_t dy = static_cast<std::int64_t>(pt.y) - static_cast<std::int64_t>(last.y);
    const std::int64_t minDist = static_cast<std::int64_t>(std::max(0, minDistPx));
    if (dx * dx + dy * dy < minDist * minDist) {
        return false;
    }
    brush.points.push_back(pt);
    if (brush.cachedPointBounds.isEmpty()) {
        brush.cachedPointBounds = computeBrushPointBounds(brush.points);
    } else {
        brush.cachedPointBounds = brush.cachedPointBounds.united({pt.x, pt.y, 1, 1});
    }
    return true;
}

inline constexpr int kMinAnnotationFontSizePx = 8;
inline constexpr int kMaxAnnotationFontSizePx = 144;
inline constexpr int kDefaultAnnotationFontSizePx = 18;
inline constexpr int kMinTextWrapWidthLogicalPx = 48;

[[nodiscard]] constexpr int clampAnnotationFontSize(int sizePx) noexcept {
    return std::clamp(sizePx, kMinAnnotationFontSizePx, kMaxAnnotationFontSizePx);
}

// Parses trimmed ASCII positive integer font size (optional trailing case-insensitive "px"),
// clamping valid positive integers to [8, 144]. Returns std::nullopt on empty, zero, negative,
// or non-numeric input.
[[nodiscard]] constexpr std::optional<int> parseCustomFontSize(std::string_view text) noexcept {
    const auto isWs = [](char ch) noexcept {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (!text.empty() && isWs(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && isWs(text.back())) {
        text.remove_suffix(1);
    }
    if (text.size() >= 2u) {
        const char c1 = text[text.size() - 2u];
        const char c2 = text[text.size() - 1u];
        if ((c1 == 'p' || c1 == 'P') && (c2 == 'x' || c2 == 'X')) {
            text.remove_suffix(2);
            while (!text.empty() && isWs(text.back())) {
                text.remove_suffix(1);
            }
        }
    }
    if (text.empty()) {
        return std::nullopt;
    }

    int value = 0;
    for (const char ch : text) {
        if (ch < '0' || ch > '9') {
            return std::nullopt;
        }
        const int digit = ch - '0';
        if (value <= kMaxAnnotationFontSizePx) {
            value = value * 10 + digit;
        }
    }
    if (value <= 0) {
        return std::nullopt;
    }
    return clampAnnotationFontSize(value);
}

struct TextFormatStyle {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;

    [[nodiscard]] constexpr bool anyActive() const noexcept {
        return bold || italic || underline || strikethrough;
    }

    [[nodiscard]] constexpr bool operator==(const TextFormatStyle&) const noexcept = default;
};

struct TextAnnotation {
    PhysicalPoint anchor; // Top-left in global physical pixels
    std::string utf8Text;
    RgbaColor color;
    int fontPixelSize = 24; // Physical pixel font height
    std::string fontFamily = "Segoe UI";
    PhysicalSize measuredSize{0, 0}; // Exact physical text box size populated by UI renderer
    int wrapWidthPx = 0;             // 0 = auto-expand width; > 0 = explicit wrapped width in physical px
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;

    [[nodiscard]] constexpr TextFormatStyle formatStyle() const noexcept {
        return {bold, italic, underline, strikethrough};
    }

    constexpr void setFormatStyle(TextFormatStyle fmt) noexcept {
        bold = fmt.bold;
        italic = fmt.italic;
        underline = fmt.underline;
        strikethrough = fmt.strikethrough;
    }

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
    std::variant<BoxAnnotation, ArrowAnnotation, BrushAnnotation, TextAnnotation, MosaicAnnotation>;

enum class AnnotationRenderFilter {
    All,
    RedactionsOnly, // MosaicAnnotation and BrushAnnotation only (occluding redactions)
};

[[nodiscard]] constexpr bool isOcrRedactingAnnotation(const AnnotationItem& item) noexcept {
    return std::holds_alternative<MosaicAnnotation>(item) ||
           std::holds_alternative<BrushAnnotation>(item);
}

[[nodiscard]] constexpr bool matchesAnnotationRenderFilter(
    const AnnotationItem& item,
    AnnotationRenderFilter filter) noexcept {
    switch (filter) {
    case AnnotationRenderFilter::All:
        return true;
    case AnnotationRenderFilter::RedactionsOnly:
        return isOcrRedactingAnnotation(item);
    }
    return true;
}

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
            } else if constexpr (std::is_same_v<T, BrushAnnotation>) {
                return !shape.points.empty() && shape.strokeWidthPx > 0;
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
        const int boxW = (text.wrapWidthPx > 0)
            ? std::max(text.wrapWidthPx, text.measuredSize.width)
            : text.measuredSize.width;
        return {text.anchor.x, text.anchor.y, boxW, text.measuredSize.height};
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
    const int px = std::max(kMinAnnotationFontSizePx, text.fontPixelSize);
    const int estW = (text.wrapWidthPx > 0)
        ? text.wrapWidthPx
        : std::max(px * 2, maxLineChars * px + px);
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
                const int stroke = std::max(1, shape.strokeWidthPx);
                int pad = (stroke + 1) / 2 + 6;
                if (shape.headStyle == LineHeadStyle::Arrow) {
                    const double dx = static_cast<double>(shape.end.x - shape.start.x);
                    const double dy = static_cast<double>(shape.end.y - shape.start.y);
                    const double len = std::hypot(dx, dy);
                    const double headLen = std::clamp(
                        static_cast<double>(stroke) * 4.2,
                        12.0,
                        std::max(12.0, len * 0.65));
                    pad = static_cast<int>(std::ceil(headLen * 0.6)) + stroke + 6;
                }
                return {
                    base.x - pad,
                    base.y - pad,
                    base.width + pad * 2,
                    base.height + pad * 2,
                };
            } else if constexpr (std::is_same_v<T, BrushAnnotation>) {
                const PhysicalRect pts = brushPointsBounds(shape);
                if (pts.isEmpty()) {
                    return {};
                }
                const int pad = (std::max(1, shape.strokeWidthPx) + 1) / 2 + 4;
                return {
                    pts.x - pad,
                    pts.y - pad,
                    pts.width + pad * 2,
                    pts.height + pad * 2,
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
            } else if constexpr (std::is_same_v<T, BrushAnnotation>) {
                for (auto& pt : copy.points) {
                    pt.x += dx;
                    pt.y += dy;
                }
                if (!copy.cachedPointBounds.isEmpty()) {
                    copy.cachedPointBounds.x += dx;
                    copy.cachedPointBounds.y += dy;
                }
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
