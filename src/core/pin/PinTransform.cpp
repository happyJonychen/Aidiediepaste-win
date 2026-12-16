#include "core/pin/PinTransform.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace aidiediepaste::core {
namespace {

constexpr std::array<double, 20> kZoomLadder = {
    0.10, 0.20, 0.25, 0.33, 0.50, 0.67, 0.75, 0.85, 1.00, 1.15,
    1.25, 1.50, 1.75, 2.00, 2.50, 3.00, 4.00, 5.00, 6.00, 8.00,
};

constexpr double kOpacityStep = 0.10;
constexpr double kClipboardMaxCoverage = 0.85;

} // namespace

double clampPinScale(double scale) noexcept {
    if (!std::isfinite(scale)) {
        return 1.0;
    }
    return std::clamp(scale, kMinPinScale, kMaxPinScale);
}

double stepPinScale(double currentScale, int wheelSteps) noexcept {
    const double clamped = clampPinScale(currentScale);
    if (wheelSteps == 0) {
        return clamped;
    }

    // Find closest ladder index.
    std::size_t closestIdx = 0;
    double bestDist = std::abs(kZoomLadder[0] - clamped);
    for (std::size_t i = 1; i < kZoomLadder.size(); ++i) {
        const double dist = std::abs(kZoomLadder[i] - clamped);
        if (dist < bestDist) {
            bestDist = dist;
            closestIdx = i;
        }
    }

    // If currentScale sits strictly between two ladder steps, step smoothly in direction.
    int targetIdx = static_cast<int>(closestIdx);
    if (wheelSteps > 0) {
        if (kZoomLadder[closestIdx] > clamped + 0.005) {
            targetIdx += wheelSteps - 1;
        } else {
            targetIdx += wheelSteps;
        }
    } else {
        if (kZoomLadder[closestIdx] < clamped - 0.005) {
            targetIdx += wheelSteps + 1;
        } else {
            targetIdx += wheelSteps;
        }
    }

    const int clampedIdx =
        std::clamp(targetIdx, 0, static_cast<int>(kZoomLadder.size()) - 1);
    return kZoomLadder[static_cast<std::size_t>(clampedIdx)];
}

double clampPinOpacity(double opacity) noexcept {
    if (!std::isfinite(opacity)) {
        return 1.0;
    }
    return std::clamp(opacity, kMinPinOpacity, kMaxPinOpacity);
}

double stepPinOpacity(double currentOpacity, int wheelSteps) noexcept {
    if (wheelSteps == 0) {
        return clampPinOpacity(currentOpacity);
    }
    const double raw = currentOpacity + static_cast<double>(wheelSteps) * kOpacityStep;
    const double snapped = std::round(raw * 20.0) / 20.0; // Clean 5% increments
    return clampPinOpacity(snapped);
}

PinScaleFilter selectPinScaleFilter(double scale) noexcept {
    if (scale < 0.999) {
        return PinScaleFilter::SmoothDownscale;
    }
    if (scale > 1.001) {
        return PinScaleFilter::NearestUpscale;
    }
    return PinScaleFilter::ExactOneToOne;
}

PinPlacement computeInitialPinPlacement(
    PhysicalSize imagePhysSize,
    double targetDpr,
    LogicalRect monitorAvailableLogical,
    std::optional<LogicalRect> preferredLogicalRect) noexcept {
    const double safeDpr = targetDpr > 0.1 ? targetDpr : 1.0;

    if (preferredLogicalRect.has_value() && !preferredLogicalRect->isEmpty()) {
        LogicalRect rect = *preferredLogicalRect;
        if (!monitorAvailableLogical.isEmpty()) {
            const int maxX = std::max(monitorAvailableLogical.left(),
                                      monitorAvailableLogical.right() - rect.width);
            const int maxY = std::max(monitorAvailableLogical.top(),
                                      monitorAvailableLogical.bottom() - rect.height);
            rect.x = std::clamp(rect.x, monitorAvailableLogical.left(), maxX);
            rect.y = std::clamp(rect.y, monitorAvailableLogical.top(), maxY);
        }
        return {.bounds = rect, .initialScale = 1.0};
    }

    if (imagePhysSize.isEmpty()) {
        return {.bounds = {monitorAvailableLogical.left(), monitorAvailableLogical.top(), 1, 1},
                .initialScale = 1.0};
    }

    const double baseW = static_cast<double>(imagePhysSize.width) / safeDpr;
    const double baseH = static_cast<double>(imagePhysSize.height) / safeDpr;

    double scale = 1.0;
    if (!monitorAvailableLogical.isEmpty()) {
        const double maxW = static_cast<double>(monitorAvailableLogical.width) *
                            kClipboardMaxCoverage;
        const double maxH = static_cast<double>(monitorAvailableLogical.height) *
                            kClipboardMaxCoverage;
        if (baseW > maxW || baseH > maxH) {
            scale = clampPinScale(std::min(maxW / baseW, maxH / baseH));
        }
    }

    const int finalW = std::max(1, static_cast<int>(std::lround(baseW * scale)));
    const int finalH = std::max(1, static_cast<int>(std::lround(baseH * scale)));

    int x = monitorAvailableLogical.left();
    int y = monitorAvailableLogical.top();
    if (!monitorAvailableLogical.isEmpty()) {
        x = monitorAvailableLogical.left() + (monitorAvailableLogical.width - finalW) / 2;
        y = monitorAvailableLogical.top() + (monitorAvailableLogical.height - finalH) / 2;
        const int maxX = std::max(monitorAvailableLogical.left(),
                                  monitorAvailableLogical.right() - finalW);
        const int maxY = std::max(monitorAvailableLogical.top(),
                                  monitorAvailableLogical.bottom() - finalH);
        x = std::clamp(x, monitorAvailableLogical.left(), maxX);
        y = std::clamp(y, monitorAvailableLogical.top(), maxY);
    }

    return {
        .bounds = {x, y, finalW, finalH},
        .initialScale = scale,
    };
}

} // namespace aidiediepaste::core
