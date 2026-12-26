#pragma once

#include "core/capture/GeometryTypes.h"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace aidiediepaste::core {

inline constexpr std::size_t kMaxOverlayBlocks = 60;

// Positioned OCR text box in original unscaled input image pixel coordinates [0..origW) x [0..origH).
struct OcrTextLineBox {
    PhysicalRect bounds;
    std::string text;

    [[nodiscard]] constexpr bool operator==(const OcrTextLineBox&) const noexcept = default;
};

// Natural paragraph/UI-region block grouped from OcrTextLineBox entries for Form B overlay translation.
struct OverlayParagraphBlock {
    PhysicalRect bounds;
    std::string sourceText;
    int lineCount = 1;
    int averageLineHeightPx = 16;

    [[nodiscard]] constexpr bool operator==(const OverlayParagraphBlock&) const noexcept = default;
};

// Merges horizontally adjacent OCR boxes on the same visual row ONLY when their horizontal
// gap is small: gapX <= max(round(2.0 * min(hA, hB)), 24).
// Keeps 2-column layouts, sidebars, icons, and adjacent buttons strictly separate.
[[nodiscard]] std::vector<OcrTextLineBox> mergeAdjacentRowBoxes(
    std::span<const OcrTextLineBox> rowBoxes);

// Groups positioned OCR lines into natural paragraph blocks for Form B in-image overlay translation:
// - Clamps all boxes cleanly into [0..imageWidth) x [0..imageHeight).
// - Merges vertically adjacent lines ONLY when line heights are compatible (ratio 0.65..1.55),
//   vertical gap is small (<= 0.65 * max(hA, hB)), horizontal column overlap & alignment match,
//   and the merged bounding box does not collide with unrelated blocks.
// - Joins multi-line text smartly (CJK without spurious spaces, Latin with single space).
// - Caps output cleanly at kMaxOverlayBlocks (60) in reading order.
[[nodiscard]] std::vector<OverlayParagraphBlock> groupOcrLinesForOverlay(
    std::span<const OcrTextLineBox> lines,
    int imageWidth,
    int imageHeight);

} // namespace aidiediepaste::core
