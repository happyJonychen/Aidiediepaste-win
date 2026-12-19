#pragma once

#include "core/capture/GeometryTypes.h"

#include <span>
#include <vector>

namespace aidiediepaste::core {

struct RawSubElementRect {
    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
};

inline constexpr int kMinSubElementExtentPx = 8;
inline constexpr double kMaxReasonableSubElementCoord = 1'000'000.0;

// Sanitizes raw UIA / Win32 child bounding rects into clean, clipped physical-pixel rects:
// - Rejects non-finite (NaN/Inf), extreme (> 1e6), or inverted coordinates.
// - Rounds to physical pixels and clips strictly to parent windowBounds.
// - Rejects tiny (< minExtentPx) and parent-identical rects.
// - Sorts strictly ascending by 64-bit area with deterministic tie-breakers and deduplicates.
[[nodiscard]] std::vector<PhysicalRect> sanitizeSubElementRects(
    std::span<const RawSubElementRect> rawRects,
    PhysicalRect windowBounds,
    int minExtentPx = kMinSubElementExtentPx);

} // namespace aidiediepaste::core
