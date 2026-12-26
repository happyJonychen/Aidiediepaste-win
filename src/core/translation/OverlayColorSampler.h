#pragma once

#include "core/annotation/AnnotationTypes.h"
#include "core/capture/GeometryTypes.h"

#include <cstdint>

namespace aidiediepaste::core {

// Read-only view over a 32-bit little-endian BGRA/RGB32 pixel buffer (matching QImage::Format_RGB32
// and Format_ARGB32 without pulling Qt6::Gui into aidiediepaste_core).
struct OverlayPixelView {
    const std::uint8_t* bgraData = nullptr;
    int width = 0;
    int height = 0;
    int strideBytes = 0;

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return bgraData != nullptr && width > 0 && height > 0 && strideBytes >= width * 4;
    }
};

struct OverlayPatchColors {
    RgbaColor background{255, 255, 255, 255};
    RgbaColor foreground{24, 24, 27, 255};

    [[nodiscard]] constexpr bool operator==(const OverlayPatchColors&) const noexcept = default;
};

// Pure C++20 WCAG 2.1 relative luminance [0.0, 1.0] and contrast ratio [1.0, 21.0].
[[nodiscard]] double relativeLuminance(RgbaColor color) noexcept;
[[nodiscard]] double wcagContrastRatio(RgbaColor a, RgbaColor b) noexcept;

// Samples a 2-3 px perimeter ring around `bounds` (clamped inside image bounds, falling back to
// the 1 px outer image border when `bounds` touches all 4 edges) to compute noise-immune
// per-channel median `background`, plus WCAG-verified high-contrast `foreground` (>= 4.5:1).
[[nodiscard]] OverlayPatchColors sampleOverlayPatchColors(const OverlayPixelView& image,
                                                          PhysicalRect bounds) noexcept;

} // namespace aidiediepaste::core
