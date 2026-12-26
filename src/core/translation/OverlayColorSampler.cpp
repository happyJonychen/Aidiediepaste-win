#include "core/translation/OverlayColorSampler.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace aidiediepaste::core {
namespace {

constexpr int kRingInnerOffsetPx = 1;
constexpr int kRingOuterOffsetPx = 3;
constexpr int kMinInteriorInkSamples = 8;
constexpr int kInteriorInkL1Threshold = 110;
constexpr double kMinWcagContrastRatio = 4.5;

constexpr RgbaColor kDarkInkFallback{0x18, 0x18, 0x1B, 255};  // #18181B
constexpr RgbaColor kLightInkFallback{0xF8, 0xFA, 0xFC, 255}; // #F8FAFC

[[nodiscard]] double linearizeSrgbChannel(std::uint8_t channel) noexcept {
    const double s = static_cast<double>(channel) / 255.0;
    if (s <= 0.04045) {
        return s / 12.92;
    }
    return std::pow((s + 0.055) / 1.055, 2.4);
}

struct ChannelHistograms {
    std::array<int, 256> r{};
    std::array<int, 256> g{};
    std::array<int, 256> b{};
    int count = 0;

    void addBgra(const std::uint8_t* px) noexcept {
        ++b[px[0]];
        ++g[px[1]];
        ++r[px[2]];
        ++count;
    }

    [[nodiscard]] RgbaColor median() const noexcept {
        if (count <= 0) {
            return {255, 255, 255, 255};
        }
        const int half = count / 2;
        const auto pickMedian = [half](const std::array<int, 256>& hist) noexcept {
            int acc = 0;
            for (int v = 0; v < 256; ++v) {
                acc += hist[static_cast<std::size_t>(v)];
                if (acc > half) {
                    return static_cast<std::uint8_t>(v);
                }
            }
            return static_cast<std::uint8_t>(255);
        };
        return {pickMedian(r), pickMedian(g), pickMedian(b), 255};
    }
};

[[nodiscard]] const std::uint8_t* pixelPtr(const OverlayPixelView& img, int x, int y) noexcept {
    return img.bgraData + static_cast<std::size_t>(y) * static_cast<std::size_t>(img.strideBytes) +
           static_cast<std::size_t>(x) * 4U;
}

} // namespace

double relativeLuminance(RgbaColor color) noexcept {
    const double lr = linearizeSrgbChannel(color.r);
    const double lg = linearizeSrgbChannel(color.g);
    const double lb = linearizeSrgbChannel(color.b);
    return 0.2126 * lr + 0.7152 * lg + 0.0722 * lb;
}

double wcagContrastRatio(RgbaColor a, RgbaColor b) noexcept {
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    const double lighter = std::max(la, lb);
    const double darker = std::min(la, lb);
    return (lighter + 0.05) / (darker + 0.05);
}

OverlayPatchColors sampleOverlayPatchColors(const OverlayPixelView& image,
                                            PhysicalRect bounds) noexcept {
    OverlayPatchColors result;
    if (!image.isValid() || bounds.isEmpty()) {
        return result;
    }

    const int inX1 = std::clamp(bounds.left(), 0, image.width);
    const int inY1 = std::clamp(bounds.top(), 0, image.height);
    const int inX2 = std::clamp(bounds.right(), 0, image.width);
    const int inY2 = std::clamp(bounds.bottom(), 0, image.height);
    if (inX2 <= inX1 || inY2 <= inY1) {
        return result;
    }

    // 1. Sample 2-3 px perimeter ring strictly outside `bounds` (clamped inside image).
    const int outX1 = std::max(0, inX1 - kRingOuterOffsetPx);
    const int outY1 = std::max(0, inY1 - kRingOuterOffsetPx);
    const int outX2 = std::min(image.width, inX2 + kRingOuterOffsetPx);
    const int outY2 = std::min(image.height, inY2 + kRingOuterOffsetPx);

    const int skipX1 = std::max(0, inX1 - kRingInnerOffsetPx);
    const int skipY1 = std::max(0, inY1 - kRingInnerOffsetPx);
    const int skipX2 = std::min(image.width, inX2 + kRingInnerOffsetPx);
    const int skipY2 = std::min(image.height, inY2 + kRingInnerOffsetPx);

    ChannelHistograms bgHist;
    const auto collectRing = [&](int innerX1, int innerY1, int innerX2, int innerY2) noexcept {
        for (int y = outY1; y < outY2; ++y) {
            const bool insideY = (y >= innerY1 && y < innerY2);
            for (int x = outX1; x < outX2; ++x) {
                if (insideY && x >= innerX1 && x < innerX2) {
                    x = innerX2 - 1;
                    continue;
                }
                bgHist.addBgra(pixelPtr(image, x, y));
            }
        }
    };

    // Prefer the 1..3 px band outside bounds to avoid anti-aliased glyph descender bleed;
    // if too tight against image edges, include the immediate 0..3 px perimeter outside bounds.
    collectRing(skipX1, skipY1, skipX2, skipY2);
    if (bgHist.count < 8) {
        bgHist = {};
        collectRing(inX1, inY1, inX2, inY2);
    }

    // Fallback when `bounds` touches all 4 image edges (e.g. tight single-line crop):
    // sample the 1 px outer perimeter of the image itself.
    if (bgHist.count == 0) {
        for (int x = inX1; x < inX2; ++x) {
            bgHist.addBgra(pixelPtr(image, x, inY1));
            if (inY2 - 1 > inY1) {
                bgHist.addBgra(pixelPtr(image, x, inY2 - 1));
            }
        }
        for (int y = inY1 + 1; y < inY2 - 1; ++y) {
            bgHist.addBgra(pixelPtr(image, inX1, y));
            if (inX2 - 1 > inX1) {
                bgHist.addBgra(pixelPtr(image, inX2 - 1, y));
            }
        }
    }

    result.background = bgHist.median();

    // 2. Sample interior contrasting ink pixels; adopt median ink if it satisfies WCAG >= 4.5:1.
    const int boxW = inX2 - inX1;
    const int boxH = inY2 - inY1;
    const int stepX = std::max(1, boxW / 48);
    const int stepY = std::max(1, boxH / 24);

    ChannelHistograms inkHist;
    for (int y = inY1; y < inY2; y += stepY) {
        for (int x = inX1; x < inX2; x += stepX) {
            const std::uint8_t* px = pixelPtr(image, x, y);
            const int dB = std::abs(static_cast<int>(px[0]) - static_cast<int>(result.background.b));
            const int dG = std::abs(static_cast<int>(px[1]) - static_cast<int>(result.background.g));
            const int dR = std::abs(static_cast<int>(px[2]) - static_cast<int>(result.background.r));
            if (dR + dG + dB >= kInteriorInkL1Threshold) {
                inkHist.addBgra(px);
            }
        }
    }

    if (inkHist.count >= kMinInteriorInkSamples) {
        const RgbaColor candidateInk = inkHist.median();
        if (wcagContrastRatio(candidateInk, result.background) >= kMinWcagContrastRatio) {
            result.foreground = candidateInk;
            return result;
        }
    }

    // 3. Guaranteed WCAG >= 4.5:1 fallback: pick whichever of #18181B / #F8FAFC maximizes contrast.
    const double darkRatio = wcagContrastRatio(kDarkInkFallback, result.background);
    const double lightRatio = wcagContrastRatio(kLightInkFallback, result.background);
    result.foreground = (darkRatio >= lightRatio) ? kDarkInkFallback : kLightInkFallback;
    return result;
}

} // namespace aidiediepaste::core
