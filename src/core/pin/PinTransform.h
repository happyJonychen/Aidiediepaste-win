#pragma once

#include "core/capture/GeometryTypes.h"

#include <optional>
#include <span>

namespace aidiediepaste::core {

inline constexpr double kMinPinScale = 0.10;
inline constexpr double kMaxPinScale = 8.00;
inline constexpr double kMinPinOpacity = 0.15;
inline constexpr double kMaxPinOpacity = 1.00;
inline constexpr int kDefaultPinBorderLogicalPx = 1;
inline constexpr int kMinPinContentLogicalPx = 16;

enum class PinScaleFilter {
    ExactOneToOne,
    SmoothDownscale,
    NearestUpscale,
};

struct PinPlacement {
    LogicalRect bounds;
    double initialScale = 1.0;
};

struct PinWindowLogicalSize {
    int width = 0;
    int height = 0;

    [[nodiscard]] constexpr bool operator==(const PinWindowLogicalSize&) const noexcept = default;
};

struct PinDragPlacement {
    LogicalRect logicalBounds;   // Logical DIP rect anchored in cursorMonitor's logical space
    PhysicalRect physicalBounds; // Exact physical pixel rect for atomic Win32 SetWindowPos
    double targetDpr = 1.0;      // Cursor-owned monitor DPR used for this step
    int monitorIndex = -1;       // Matched MonitorDescriptor index (-1 if monitors is empty)
};

[[nodiscard]] double clampPinScale(double scale) noexcept;
[[nodiscard]] double stepPinScale(double currentScale, int wheelSteps) noexcept;

[[nodiscard]] double clampPinOpacity(double opacity) noexcept;
[[nodiscard]] double stepPinOpacity(double currentOpacity, int wheelSteps) noexcept;

[[nodiscard]] PinScaleFilter selectPinScaleFilter(double scale) noexcept;

// First-principles logical window size strictly from (imagePhysSize, scale, targetDpr) + 2*border.
// Never derived from an existing QWidget::size().
[[nodiscard]] PinWindowLogicalSize computePinWindowLogicalSize(
    PhysicalSize imagePhysSize,
    double scale,
    double targetDpr,
    int borderLogicalPx = kDefaultPinBorderLogicalPx) noexcept;

// Matching physical pixel window size for computePinWindowLogicalSize at targetDpr.
[[nodiscard]] PhysicalSize computePinWindowPhysicalSize(
    PhysicalSize imagePhysSize,
    double scale,
    double targetDpr,
    int borderLogicalPx = kDefaultPinBorderLogicalPx) noexcept;

// Computes initial logical bounds (image content rect, excluding window border) and scale.
// - If preferredLogicalRect is provided (Pin from Capture), keeps exact capture placement
//   clamped inside monitorAvailableLogical if needed.
// - Otherwise (Pin from Clipboard), fits oversized images within 85% of monitorAvailableLogical
//   preserving aspect ratio and centers inside monitorAvailableLogical.
[[nodiscard]] PinPlacement computeInitialPinPlacement(
    PhysicalSize imagePhysSize,
    double targetDpr,
    LogicalRect monitorAvailableLogical,
    std::optional<LogicalRect> preferredLogicalRect = std::nullopt) noexcept;

// Pure, stateless, oscillation-free mixed-DPI drag placement.
// Resolves the cursor-owned monitor strictly from physical cursor coordinates (with nearest-monitor
// fallback), computes first-principles logical & physical window sizes from immutable
// (imagePhysSize, scale, cursorMonitorDpr), and anchors top-left via press-time grabRatioX/Y.
[[nodiscard]] PinDragPlacement computePinDragPlacement(
    PhysicalSize imagePhysSize,
    double scale,
    PhysicalPoint cursorPhys,
    double grabRatioX,
    double grabRatioY,
    std::span<const MonitorDescriptor> monitors,
    int borderLogicalPx = kDefaultPinBorderLogicalPx) noexcept;

// Computes exact replacement physical rect for non-drag WM_DPICHANGED (OS scale change or
// Win+Shift+Arrow). Never compounds suggestedPhysRect's scaled dimensions; preserves center.
[[nodiscard]] PhysicalRect computePinDpiChangeRect(
    PhysicalSize imagePhysSize,
    double scale,
    double newDpr,
    PhysicalRect currentPhysRect,
    PhysicalRect suggestedPhysRect,
    int borderLogicalPx = kDefaultPinBorderLogicalPx) noexcept;

// Computes exact physical rect for wheel zoom (anchored at cursorPhys + ratio) or Reset 100%
// (centered on currentPhysRect) without mixed-DPI seam compounding.
[[nodiscard]] PhysicalRect computePinScalePhysicalRect(
    PhysicalSize imagePhysSize,
    double newScale,
    double targetDpr,
    PhysicalRect currentPhysRect,
    std::optional<PhysicalPoint> anchorPhys = std::nullopt,
    double anchorRatioX = 0.5,
    double anchorRatioY = 0.5,
    int borderLogicalPx = kDefaultPinBorderLogicalPx) noexcept;

} // namespace aidiediepaste::core
