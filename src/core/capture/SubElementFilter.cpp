#include "core/capture/SubElementFilter.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace aidiediepaste::core {

std::vector<PhysicalRect> sanitizeSubElementRects(std::span<const RawSubElementRect> rawRects,
                                                  PhysicalRect windowBounds,
                                                  int minExtentPx) {
    if (windowBounds.isEmpty() || rawRects.empty()) {
        return {};
    }

    const int effectiveMinExtent = std::max(1, minExtentPx);
    std::vector<PhysicalRect> sanitized;
    sanitized.reserve(rawRects.size());

    for (const RawSubElementRect& raw : rawRects) {
        if (!std::isfinite(raw.left) || !std::isfinite(raw.top) ||
            !std::isfinite(raw.right) || !std::isfinite(raw.bottom)) {
            continue;
        }
        if (std::abs(raw.left) > kMaxReasonableSubElementCoord ||
            std::abs(raw.top) > kMaxReasonableSubElementCoord ||
            std::abs(raw.right) > kMaxReasonableSubElementCoord ||
            std::abs(raw.bottom) > kMaxReasonableSubElementCoord) {
            continue;
        }
        if (raw.right <= raw.left || raw.bottom <= raw.top) {
            continue;
        }

        const int left = static_cast<int>(std::llround(raw.left));
        const int top = static_cast<int>(std::llround(raw.top));
        const int right = static_cast<int>(std::llround(raw.right));
        const int bottom = static_cast<int>(std::llround(raw.bottom));
        if (right <= left || bottom <= top) {
            continue;
        }

        const PhysicalRect candidate{left, top, right - left, bottom - top};
        const PhysicalRect clipped = candidate.intersected(windowBounds);
        if (clipped.width < effectiveMinExtent || clipped.height < effectiveMinExtent) {
            continue;
        }
        if (clipped == windowBounds) {
            continue;
        }

        sanitized.push_back(clipped);
    }

    std::sort(sanitized.begin(), sanitized.end(), [](const PhysicalRect& a, const PhysicalRect& b) {
        const std::int64_t areaA = static_cast<std::int64_t>(a.area());
        const std::int64_t areaB = static_cast<std::int64_t>(b.area());
        if (areaA != areaB) {
            return areaA < areaB;
        }
        if (a.x != b.x) {
            return a.x < b.x;
        }
        if (a.y != b.y) {
            return a.y < b.y;
        }
        if (a.width != b.width) {
            return a.width < b.width;
        }
        return a.height < b.height;
    });
    sanitized.erase(std::unique(sanitized.begin(), sanitized.end()), sanitized.end());
    return sanitized;
}

} // namespace aidiediepaste::core
