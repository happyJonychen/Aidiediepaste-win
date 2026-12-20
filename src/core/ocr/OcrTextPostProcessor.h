#pragma once

#include <span>
#include <string>
#include <vector>

namespace aidiediepaste::core {

struct OcrTargetDimensions {
    int width = 0;
    int height = 0;
    bool scaled = false;

    [[nodiscard]] constexpr bool operator==(const OcrTargetDimensions&) const noexcept = default;
};

// Computes safe, readable target image dimensions for Windows.Media.Ocr:
// - Returns {0, 0, false} on non-positive inputs.
// - Downscales proportionally when width or height exceeds maxDimension (e.g. 4K > 2600 px).
// - Upscales 2x for tiny strips (min(w, h) < 64) when 2x still fits within maxDimension.
// - Otherwise preserves original 1:1 dimensions.
[[nodiscard]] OcrTargetDimensions computeOcrTargetSize(int width, int height, int maxDimension) noexcept;

// Joins OCR word tokens per line into clean UTF-8 text:
// - Removes Windows OCR's spurious inter-character spaces between adjacent CJK/fullwidth glyphs.
// - Prevents stray spaces before closing/clinging punctuation, after opening brackets/quotes,
//   and after CJK fullwidth punctuation.
// - Preserves a single space between Latin/ASCII words & numbers and at CJK <-> ASCII boundaries.
// - Skips empty lines and joins non-empty lines with '\n'.
[[nodiscard]] std::string joinOcrLines(std::span<const std::vector<std::string>> linesOfWords);

// Joins horizontally adjacent text boxes detected on the same visual line (e.g. PP-OCRv4 DBNet):
// - Uses the same CJK/punctuation-aware space insertion as joinOcrLines(), AND always inserts a
//   single space when horizontalGapsPx[i] > referenceLineHeightPx (preserving column/table separation).
[[nodiscard]] std::string joinOcrLineSegments(std::span<const std::string> segments,
                                              std::span<const int> horizontalGapsPx = {},
                                              int referenceLineHeightPx = 0);

} // namespace aidiediepaste::core
