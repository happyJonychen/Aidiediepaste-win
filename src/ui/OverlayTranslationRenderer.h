#pragma once

#include "core/annotation/AnnotationTypes.h"
#include "core/capture/GeometryTypes.h"

#include <QImage>
#include <QPointF>
#include <QRect>

#include <optional>
#include <span>
#include <string>
#include <vector>

class QPainter;

namespace aidiediepaste::ui {

// Single positioned Form B in-image translated text patch in unscaled image pixel coordinates
// [0..imageWidth) x [0..imageHeight).
struct OverlayTranslatedPatch {
    core::PhysicalRect bounds;
    std::string translatedText;
    int averageLineHeightPx = 16;
    core::RgbaColor backgroundColor{255, 255, 255, 255};
    core::RgbaColor foregroundColor{24, 24, 27, 255};

    [[nodiscard]] bool operator==(const OverlayTranslatedPatch&) const noexcept = default;
};

// Shared pure-QPainter Form B in-image overlay renderer (zero Qt6Svg / Win32 dependencies).
// Ensures 1:1 visual parity between live CaptureOverlayWidget preview and baked exports
// (Copy, Copy as File, Save As, Pin, and OcrResultDialog preview).
class OverlayTranslationRenderer final {
public:
    struct PatchLayout {
        QRect drawRect; // Clamped in unscaled image pixel coordinates
        int fontPixelSize = 12;
        int textFlags = 0; // Qt::Alignment | Qt::TextFlag bitmask
    };

    // Precomputes padded rects, collision-free bounded expansions, and binary-searched
    // optimal font sizes once per translation batch for fast live dirty-rect repaints.
    [[nodiscard]] static std::vector<PatchLayout> computeLayouts(
        std::span<const OverlayTranslatedPatch> patches,
        int imageWidth,
        int imageHeight);

    // Draws precomputed patches using explicit originOffset + scaleX/scaleY wrapped in
    // painter.save()/restore() so painter transforms/hints never leak to subsequent layers.
    static void renderCachedOverlayPatches(
        QPainter& painter,
        QPointF originOffset,
        double scaleX,
        double scaleY,
        std::span<const OverlayTranslatedPatch> patches,
        std::span<const PatchLayout> layouts,
        std::optional<QRect> dirtyLogicalRect = std::nullopt);

    // Convenience helper computing layouts on the fly and rendering them in one pass.
    static void renderOverlayPatches(
        QPainter& painter,
        QPointF originOffset,
        double scaleX,
        double scaleY,
        std::span<const OverlayTranslatedPatch> patches,
        int imageWidth,
        int imageHeight,
        std::optional<QRect> dirtyLogicalRect = std::nullopt);

    // Produces a new QImage with all Form B translated patches baked over baseImage
    // (leaving pixels outside patch rects 100% untouched).
    [[nodiscard]] static QImage composeTranslatedImage(
        const QImage& baseImage,
        std::span<const OverlayTranslatedPatch> patches);
};

} // namespace aidiediepaste::ui
