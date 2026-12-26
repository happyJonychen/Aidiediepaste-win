#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/capture/GeometryTypes.h"

#include <cstddef>
#include <span>
#include <vector>

namespace aidiediepaste::core {

// Swept eraser capsule in global physical pixel coordinates (prevents tunneling on fast drags).
struct EraserCapsule {
    PhysicalPoint start;
    PhysicalPoint end;
    double radiusPx = 10.0; // Half of physical eraser diameter
};

struct EraseSweepResult {
    bool modified = false;
    // Conservative global physical union bounds covering all modified, removed, and emitted items.
    PhysicalRect dirtyBounds;
    // Complete updated annotation list preserving exact Z-order (populated only when modified).
    std::vector<AnnotationItem> updatedItems;
};

// Pure C++20 Smart Hybrid Vector Eraser:
// - Partially clips/splits BrushAnnotation and MosaicAnnotation (MosaicShape::Brush) polylines
//   in vector space (zero mask buffers), emitting 0, 1, or multiple valid replacement strokes
//   in-place at the original Z-order.
// - Whole-object removes BoxAnnotation (border-only, never hollow interior), ArrowAnnotation
//   (shaft + arrowhead triangle when present), TextAnnotation, and MosaicAnnotation (Rect).
// - Zero heap allocations when no annotation is touched.
[[nodiscard]] EraseSweepResult eraseWithCapsule(std::span<const AnnotationItem> items,
                                                const EraserCapsule& capsule);

// Returns true iff a whole-object annotation (Box border, Arrow/Line, Text, or Mosaic Rect)
// is intersected by `capsule`. Always returns false for splittable Brush / Mosaic Brush strokes.
[[nodiscard]] bool doesCapsuleHitWholeObject(const AnnotationItem& item,
                                             const EraserCapsule& capsule) noexcept;

// Lightweight hover-preview helper: returns document indices of all whole-object annotations
// that would be deleted by clicking at `pt` with eraser radius `radiusPx`.
[[nodiscard]] std::vector<std::size_t> findWholeObjectsHitByEraser(
    const AnnotationDocument& doc,
    PhysicalPoint pt,
    double radiusPx);

} // namespace aidiediepaste::core
