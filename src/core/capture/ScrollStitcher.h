#pragma once

#include <cstdint>
#include <vector>

namespace aidiediepaste::core {

struct BgraFrameView {
    const std::uint8_t* data = nullptr; // 32bpp BGRA (QImage::Format_RGB32 / Format_ARGB32)
    int width = 0;
    int height = 0;
    int strideBytes = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return data != nullptr && width > 0 && height > 0 && strideBytes >= width * 4;
    }
};

enum class StitchOutcome {
    FirstFrame,
    Stitched,
    Identical,
    NoOverlap,
    HeightCapReached,
    InvalidInput,
};

struct StitchStepResult {
    StitchOutcome outcome = StitchOutcome::InvalidInput;
    int shiftDyPx = 0;
    int totalHeightPx = 0;
    int stickyTopPx = 0;
    int stickyBottomPx = 0;
};

struct ScrollStitcherConfig {
    int maxStitchedHeightPx = 20000;
    float identicalMeanDiffThreshold = 1.0f;
    float identicalChangedRatioThreshold = 0.002f;
    float stickyRowMeanDiffThreshold = 1.5f;
    float maxMatchSadPerChannel = 12.0f;
    float minOverlapTextureEnergy = 1.5f;
};

struct StitchedBgraImage {
    std::vector<std::uint8_t> bgra; // Tightly packed width * height * 4 bytes (alpha = 0xFF)
    int width = 0;
    int height = 0;

    [[nodiscard]] bool isEmpty() const noexcept {
        return width <= 0 || height <= 0 || bgra.empty();
    }
};

// Pure C++20 vertical image stitcher (zero OpenCV / Win32 / Qt Widgets):
// - Excludes moving right-edge scrollbars and thin left borders from matching.
// - Detects sticky top headers and sticky bottom footers without duplicating them in the body,
//   symmetrically adjusting the body/pending-footer split across every frame k >= 1.
// - Recovers exact 1-px vertical shift across the full surviving overlap [scrollTop + dy, scrollBottom)
//   using 64-sample horizontal row signatures, textured-overlap gating (rejecting flat all-blank
//   false-zero-SAD overlaps), top-K local-minima 1-px full-pixel refinement, and wide validation.
class ScrollStitcher {
public:
    explicit ScrollStitcher(ScrollStitcherConfig config = {}) noexcept;

    [[nodiscard]] StitchStepResult appendFrame(BgraFrameView frame);

    // Composes stitchedBody_ + pendingFooter_ into a tight BGRA buffer (alpha normalized to 0xFF).
    [[nodiscard]] StitchedBgraImage finalize() const;

    // Builds a lightweight subsampled vertical preview directly from stitchedBody_ + pendingFooter_
    // without allocating a full-resolution copy of the stitched canvas.
    [[nodiscard]] StitchedBgraImage buildDownsampledPreview(int maxThumbWidth,
                                                            int maxThumbHeight) const;

    [[nodiscard]] int width() const noexcept { return width_; }
    [[nodiscard]] int frameHeight() const noexcept { return frameHeight_; }
    [[nodiscard]] int totalHeight() const noexcept {
        return stitchedBodyHeight_ + activeStickyBottomPx_;
    }
    [[nodiscard]] int stitchedFrameCount() const noexcept { return stitchedFrameCount_; }
    [[nodiscard]] bool hasFrames() const noexcept { return stitchedFrameCount_ > 0; }

    void reset() noexcept;

private:
    ScrollStitcherConfig config_;

    int width_ = 0;
    int frameHeight_ = 0;
    int stitchedBodyHeight_ = 0;
    int activeStickyBottomPx_ = 0;
    int stitchedFrameCount_ = 0;

    std::vector<std::uint8_t> stitchedBody_;  // Tight width_ * stitchedBodyHeight_ * 4
    std::vector<std::uint8_t> pendingFooter_; // Tight width_ * activeStickyBottomPx_ * 4
    std::vector<std::uint8_t> prevFrame_;     // Tight width_ * frameHeight_ * 4
};

} // namespace aidiediepaste::core
