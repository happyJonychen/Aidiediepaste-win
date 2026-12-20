#include "core/pin/PinTransform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace aidiediepaste::core {
namespace {

constexpr std::array<double, 20> kZoomLadder = {
    0.10, 0.20, 0.25, 0.33, 0.50, 0.67, 0.75, 0.85, 1.00, 1.15,
    1.25, 1.50, 1.75, 2.00, 2.50, 3.00, 4.00, 5.00, 6.00, 8.00,
};

constexpr double kOpacityStep = 0.10;
constexpr double kClipboardMaxCoverage = 0.85;

[[nodiscard]] double sanitizeDpr(double dpr) noexcept {
    return (std::isfinite(dpr) && dpr > 0.1) ? dpr : 1.0;
}

[[nodiscard]] double sanitizeRatio(double ratio) noexcept {
    return std::isfinite(ratio) ? std::clamp(ratio, 0.0, 1.0) : 0.5;
}

[[nodiscard]] int findMonitorIndexForPhysicalPoint(
    PhysicalPoint pt,
    std::span<const MonitorDescriptor> monitors) noexcept {
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        if (!monitors[i].physicalBounds.isEmpty() && monitors[i].physicalBounds.contains(pt)) {
            return static_cast<int>(i);
        }
    }

    int bestIdx = -1;
    std::int64_t bestDistSq = std::numeric_limits<std::int64_t>::max();
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        const PhysicalRect& b = monitors[i].physicalBounds;
        if (b.isEmpty()) {
            continue;
        }
        const int clampedX = std::clamp(pt.x, b.left(), b.right() - 1);
        const int clampedY = std::clamp(pt.y, b.top(), b.bottom() - 1);
        const std::int64_t dx = static_cast<std::int64_t>(pt.x) - static_cast<std::int64_t>(clampedX);
        const std::int64_t dy = static_cast<std::int64_t>(pt.y) - static_cast<std::int64_t>(clampedY);
        const std::int64_t distSq = dx * dx + dy * dy;
        if (distSq < bestDistSq) {
            bestDistSq = distSq;
            bestIdx = static_cast<int>(i);
        }
    }
    return bestIdx;
}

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

PinWindowLogicalSize computePinWindowLogicalSize(
    PhysicalSize imagePhysSize,
    double scale,
    double targetDpr,
    int borderLogicalPx) noexcept {
    const double safeScale = clampPinScale(scale);
    const double safeDpr = sanitizeDpr(targetDpr);
    const int safeBorder = std::max(0, borderLogicalPx);
    const int safeImgW = std::max(1, imagePhysSize.width);
    const int safeImgH = std::max(1, imagePhysSize.height);

    const int contentW = std::max(
        kMinPinContentLogicalPx,
        static_cast<int>(std::lround(static_cast<double>(safeImgW) * safeScale / safeDpr)));
    const int contentH = std::max(
        kMinPinContentLogicalPx,
        static_cast<int>(std::lround(static_cast<double>(safeImgH) * safeScale / safeDpr)));
    return {contentW + safeBorder * 2, contentH + safeBorder * 2};
}

PhysicalSize computePinWindowPhysicalSize(
    PhysicalSize imagePhysSize,
    double scale,
    double targetDpr,
    int borderLogicalPx) noexcept {
    const double safeDpr = sanitizeDpr(targetDpr);
    const PinWindowLogicalSize logical =
        computePinWindowLogicalSize(imagePhysSize, scale, safeDpr, borderLogicalPx);
    const int physW =
        std::max(1, static_cast<int>(std::lround(static_cast<double>(logical.width) * safeDpr)));
    const int physH =
        std::max(1, static_cast<int>(std::lround(static_cast<double>(logical.height) * safeDpr)));
    return {physW, physH};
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

PinDragPlacement computePinDragPlacement(
    PhysicalSize imagePhysSize,
    double scale,
    PhysicalPoint cursorPhys,
    double grabRatioX,
    double grabRatioY,
    std::span<const MonitorDescriptor> monitors,
    int borderLogicalPx) noexcept {
    const double rx = sanitizeRatio(grabRatioX);
    const double ry = sanitizeRatio(grabRatioY);
    const int monIdx = findMonitorIndexForPhysicalPoint(cursorPhys, monitors);

    if (monIdx >= 0) {
        const MonitorDescriptor& mon = monitors[static_cast<std::size_t>(monIdx)];
        const double targetDpr = sanitizeDpr(mon.devicePixelRatio);
        const PinWindowLogicalSize logicalSize =
            computePinWindowLogicalSize(imagePhysSize, scale, targetDpr, borderLogicalPx);
        const PhysicalSize physSize =
            computePinWindowPhysicalSize(imagePhysSize, scale, targetDpr, borderLogicalPx);

        const double cursorLogicalX =
            static_cast<double>(mon.logicalBounds.x) +
            mon.globalPhysicalToLocalLogicalX(cursorPhys.x);
        const double cursorLogicalY =
            static_cast<double>(mon.logicalBounds.y) +
            mon.globalPhysicalToLocalLogicalY(cursorPhys.y);

        const int logicalX = static_cast<int>(
            std::lround(cursorLogicalX - rx * static_cast<double>(logicalSize.width)));
        const int logicalY = static_cast<int>(
            std::lround(cursorLogicalY - ry * static_cast<double>(logicalSize.height)));

        const int physX =
            cursorPhys.x - static_cast<int>(std::lround(rx * static_cast<double>(physSize.width)));
        const int physY =
            cursorPhys.y - static_cast<int>(std::lround(ry * static_cast<double>(physSize.height)));

        return {
            .logicalBounds = {logicalX, logicalY, logicalSize.width, logicalSize.height},
            .physicalBounds = {physX, physY, physSize.width, physSize.height},
            .targetDpr = targetDpr,
            .monitorIndex = monIdx,
        };
    }

    const PinWindowLogicalSize logicalSize =
        computePinWindowLogicalSize(imagePhysSize, scale, 1.0, borderLogicalPx);
    const int x =
        cursorPhys.x - static_cast<int>(std::lround(rx * static_cast<double>(logicalSize.width)));
    const int y =
        cursorPhys.y - static_cast<int>(std::lround(ry * static_cast<double>(logicalSize.height)));
    return {
        .logicalBounds = {x, y, logicalSize.width, logicalSize.height},
        .physicalBounds = {x, y, logicalSize.width, logicalSize.height},
        .targetDpr = 1.0,
        .monitorIndex = -1,
    };
}

PhysicalRect computePinDpiChangeRect(
    PhysicalSize imagePhysSize,
    double scale,
    double newDpr,
    PhysicalRect currentPhysRect,
    PhysicalRect suggestedPhysRect,
    int borderLogicalPx) noexcept {
    const PhysicalSize physSize =
        computePinWindowPhysicalSize(imagePhysSize, scale, newDpr, borderLogicalPx);
    const PhysicalRect& ref = !suggestedPhysRect.isEmpty() ? suggestedPhysRect : currentPhysRect;
    const double centerX = static_cast<double>(ref.x) + 0.5 * static_cast<double>(ref.width);
    const double centerY = static_cast<double>(ref.y) + 0.5 * static_cast<double>(ref.height);
    const int x = static_cast<int>(std::lround(centerX - 0.5 * static_cast<double>(physSize.width)));
    const int y =
        static_cast<int>(std::lround(centerY - 0.5 * static_cast<double>(physSize.height)));
    return {x, y, physSize.width, physSize.height};
}

PhysicalRect computePinScalePhysicalRect(
    PhysicalSize imagePhysSize,
    double newScale,
    double targetDpr,
    PhysicalRect currentPhysRect,
    std::optional<PhysicalPoint> anchorPhys,
    double anchorRatioX,
    double anchorRatioY,
    int borderLogicalPx) noexcept {
    const PhysicalSize physSize =
        computePinWindowPhysicalSize(imagePhysSize, newScale, targetDpr, borderLogicalPx);
    if (anchorPhys.has_value()) {
        const double rx = sanitizeRatio(anchorRatioX);
        const double ry = sanitizeRatio(anchorRatioY);
        const int x =
            anchorPhys->x - static_cast<int>(std::lround(rx * static_cast<double>(physSize.width)));
        const int y = anchorPhys->y -
                      static_cast<int>(std::lround(ry * static_cast<double>(physSize.height)));
        return {x, y, physSize.width, physSize.height};
    }

    const double centerX =
        static_cast<double>(currentPhysRect.x) + 0.5 * static_cast<double>(currentPhysRect.width);
    const double centerY =
        static_cast<double>(currentPhysRect.y) + 0.5 * static_cast<double>(currentPhysRect.height);
    const int x = static_cast<int>(std::lround(centerX - 0.5 * static_cast<double>(physSize.width)));
    const int y =
        static_cast<int>(std::lround(centerY - 0.5 * static_cast<double>(physSize.height)));
    return {x, y, physSize.width, physSize.height};
}

} // namespace aidiediepaste::core
