#pragma once

#include "core/capture/GeometryTypes.h"

#include <optional>

namespace aidiediepaste::core {

inline constexpr double kMinPinScale = 0.10;
inline constexpr double kMaxPinScale = 8.00;
inline constexpr double kMinPinOpacity = 0.15;
inline constexpr double kMaxPinOpacity = 1.00;

enum class PinScaleFilter {
    ExactOneToOne,
    SmoothDownscale,
    NearestUpscale,
};

struct PinPlacement {
    LogicalRect bounds;
    double initialScale = 1.0;
};

[[nodiscard]] double clampPinScale(double scale) noexcept;
[[nodiscard]] double stepPinScale(double currentScale, int wheelSteps) noexcept;

[[nodiscard]] double clampPinOpacity(double opacity) noexcept;
[[nodiscard]] double stepPinOpacity(double currentOpacity, int wheelSteps) noexcept;

[[nodiscard]] PinScaleFilter selectPinScaleFilter(double scale) noexcept;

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

} // namespace aidiediepaste::core
