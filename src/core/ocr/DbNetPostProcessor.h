#pragma once

#include <span>
#include <vector>

namespace aidiediepaste::core {

struct DbNetInputSpec {
    int scaledWidth = 0;
    int scaledHeight = 0;
    int paddedWidth = 0;
    int paddedHeight = 0;
    float scale = 1.0f;

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return scaledWidth > 0 && scaledHeight > 0 && paddedWidth >= 32 && paddedHeight >= 32;
    }
};

struct DbNetParams {
    float binarizeThreshold = 0.30f;
    float boxScoreThreshold = 0.50f;
    float unclipRatio = 1.60f;
    int minBoxSidePx = 3;
    int maxCandidates = 1000;
};

struct DetectedTextBox {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    float score = 0.0f;

    [[nodiscard]] constexpr int left() const noexcept { return x; }
    [[nodiscard]] constexpr int top() const noexcept { return y; }
    [[nodiscard]] constexpr int right() const noexcept { return x + width; }
    [[nodiscard]] constexpr int bottom() const noexcept { return y + height; }
    [[nodiscard]] constexpr float centerY() const noexcept {
        return static_cast<float>(y) + 0.5f * static_cast<float>(height);
    }
    [[nodiscard]] constexpr bool isEmpty() const noexcept { return width <= 0 || height <= 0; }
};

// Scales (srcW, srcH) proportionally so max(w, h) <= maxSideLen and computes right/bottom-padded
// dimensions aligned up to multiples of 32 (>= 32) without aspect-ratio distortion.
[[nodiscard]] DbNetInputSpec computeDetInputDimensions(int srcW,
                                                       int srcH,
                                                       int maxSideLen = 1280) noexcept;

// Pure C++20 DBNet probability-map post-processor (zero OpenCV):
// - Thresholds probMap inside [0, validMapW) x [0, validMapH)
// - Extracts 8-connected components via flat-array BFS
// - Filters noise by minimum side length and mean bounding-box probability
// - Applies DBNet unclip expansion d = (area * unclipRatio) / perimeter
// - Maps boxes back into [0, origW] x [0, origH]
[[nodiscard]] std::vector<DetectedTextBox> extractDbNetTextBoxes(
    std::span<const float> probMap,
    int mapW,
    int mapH,
    int validMapW,
    int validMapH,
    int origW,
    int origH,
    const DbNetParams& params = {});

// Groups detected boxes into natural reading-order visual lines (top-to-bottom)
// and sorts boxes left-to-right within each line.
[[nodiscard]] std::vector<std::vector<DetectedTextBox>> groupAndSortTextBoxes(
    std::vector<DetectedTextBox> boxes);

} // namespace aidiediepaste::core
