#pragma once

#include "core/annotation/AnnotationTypes.h"

#include <algorithm>

namespace aidiediepaste::core {

// Reversible smart stepping for Box / Arrow / Brush stroke widths in [1, 24] logical px:
// +1 px in 1..10, +2 px in 10..24 (exact mirror stepping back down).
[[nodiscard]] constexpr int stepAnnotationStrokeWidth(int currentPx, int notches) noexcept {
    int v = clampAnnotationStrokeWidth(currentPx);
    if (notches > 0) {
        for (int i = 0; i < notches; ++i) {
            if (v < 10) {
                v += 1;
            } else {
                v += 2;
            }
            if (v >= kMaxAnnotationStrokeWidthPx) {
                v = kMaxAnnotationStrokeWidthPx;
                break;
            }
        }
    } else if (notches < 0) {
        for (int i = 0; i < -notches; ++i) {
            if (v <= 10) {
                v -= 1;
            } else {
                v = std::max(10, v - 2);
            }
            if (v <= kMinAnnotationStrokeWidthPx) {
                v = kMinAnnotationStrokeWidthPx;
                break;
            }
        }
    }
    return clampAnnotationStrokeWidth(v);
}

// Uniform +/-4 px stepping for Mosaic Brush Width in [8, 64] logical px (hits 16/28/44 presets).
[[nodiscard]] constexpr int stepMosaicBrushWidth(int currentPx, int notches) noexcept {
    constexpr int kStepPx = 4;
    const int base = clampMosaicBrushWidth(currentPx);
    if (notches == 0) {
        return base;
    }
    return clampMosaicBrushWidth(base + notches * kStepPx);
}

// Uniform +/-4 px stepping for Eraser diameter in [8, 64] logical px (hits 12/20/36 presets).
[[nodiscard]] constexpr int stepEraserDiameter(int currentPx, int notches) noexcept {
    constexpr int kStepPx = 4;
    const int base = clampEraserDiameter(currentPx);
    if (notches == 0) {
        return base;
    }
    return clampEraserDiameter(base + notches * kStepPx);
}

// Uniform +/-2 px stepping for Mosaic Block Size in [4, 36] px (hits 8/12/18/24 presets).
[[nodiscard]] constexpr int stepMosaicBlockSize(int currentPx, int notches) noexcept {
    constexpr int kStepPx = 2;
    const int base = clampMosaicBlockSize(currentPx);
    if (notches == 0) {
        return base;
    }
    return clampMosaicBlockSize(base + notches * kStepPx);
}

// Reversible smart stepping for Text font sizes in [8, 144] logical px:
// +/-2 px below 36, +/-4 px above 36 (symmetric across the 36 px boundary).
[[nodiscard]] constexpr int stepAnnotationFontSize(int currentPx, int notches) noexcept {
    int v = clampAnnotationFontSize(currentPx);
    if (notches > 0) {
        for (int i = 0; i < notches; ++i) {
            if (v < 36) {
                v += 2;
            } else {
                v += 4;
            }
            if (v >= kMaxAnnotationFontSizePx) {
                v = kMaxAnnotationFontSizePx;
                break;
            }
        }
    } else if (notches < 0) {
        for (int i = 0; i < -notches; ++i) {
            if (v <= 36) {
                v -= 2;
            } else {
                v = std::max(36, v - 4);
            }
            if (v <= kMinAnnotationFontSizePx) {
                v = kMinAnnotationFontSizePx;
                break;
            }
        }
    }
    return clampAnnotationFontSize(v);
}

// Precision-touchpad safe wheel delta accumulator (120 units == 1 standard wheel detent).
// Resets opposite-direction residue on reversal so scroll direction changes respond immediately.
class WheelNotchAccumulator {
public:
    static constexpr int kUnitsPerNotch = 120;

    [[nodiscard]] constexpr int addDelta(int angleDeltaY) noexcept {
        if (angleDeltaY == 0) {
            return 0;
        }
        if ((remainder_ > 0 && angleDeltaY < 0) || (remainder_ < 0 && angleDeltaY > 0)) {
            remainder_ = 0;
        }
        remainder_ += angleDeltaY;
        const int notches = remainder_ / kUnitsPerNotch;
        remainder_ -= notches * kUnitsPerNotch;
        return notches;
    }

    constexpr void reset() noexcept { remainder_ = 0; }
    [[nodiscard]] constexpr int remainder() const noexcept { return remainder_; }

private:
    int remainder_ = 0;
};

struct AnnotationWheelGuardInput {
    bool isAdjustingWithSelection = false;
    bool isDraggingSelection = false;
    bool isDrawingAnnotation = false;
    bool isEditingAnnotation = false;
    bool isErasing = false;
    bool hasActiveInlineText = false;
    bool hasOpenStyleBarPopup = false;
    bool hasOpenStyleBarNumericInput = false;
    bool cursorOverFloatingUi = false;
    AnnotationTool effectiveTool = AnnotationTool::None;
};

// Pure non-interference guard for mouse-wheel thickness/size adjustments on CaptureOverlayWidget.
[[nodiscard]] constexpr bool shouldHandleAnnotationWheel(
    const AnnotationWheelGuardInput& in) noexcept {
    if (!in.isAdjustingWithSelection || in.isDraggingSelection || in.isDrawingAnnotation ||
        in.isEditingAnnotation || in.isErasing) {
        return false;
    }
    if (in.hasActiveInlineText || in.hasOpenStyleBarPopup || in.hasOpenStyleBarNumericInput ||
        in.cursorOverFloatingUi) {
        return false;
    }
    return in.effectiveTool != AnnotationTool::None;
}

} // namespace aidiediepaste::core
