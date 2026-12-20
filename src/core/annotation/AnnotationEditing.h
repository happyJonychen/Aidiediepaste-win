#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/capture/GeometryTypes.h"

#include <cstddef>
#include <optional>

namespace aidiediepaste::core {

enum class AnnotationHandle {
    None,
    Body,
    BoxTopLeft,
    BoxTop,
    BoxTopRight,
    BoxLeft,
    BoxRight,
    BoxBottomLeft,
    BoxBottom,
    BoxBottomRight,
    ArrowStart,
    ArrowEnd,
    TextLeft,
    TextRight,
};

struct AnnotationHitResult {
    std::size_t index = 0;
    AnnotationHandle handle = AnnotationHandle::None;

    [[nodiscard]] constexpr bool hit() const noexcept { return handle != AnnotationHandle::None; }
};

[[nodiscard]] constexpr bool isBoxResizeHandle(AnnotationHandle handle) noexcept {
    switch (handle) {
    case AnnotationHandle::BoxTopLeft:
    case AnnotationHandle::BoxTop:
    case AnnotationHandle::BoxTopRight:
    case AnnotationHandle::BoxLeft:
    case AnnotationHandle::BoxRight:
    case AnnotationHandle::BoxBottomLeft:
    case AnnotationHandle::BoxBottom:
    case AnnotationHandle::BoxBottomRight:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool isArrowEndpointHandle(AnnotationHandle handle) noexcept {
    return handle == AnnotationHandle::ArrowStart || handle == AnnotationHandle::ArrowEnd;
}

[[nodiscard]] constexpr bool isTextResizeHandle(AnnotationHandle handle) noexcept {
    return handle == AnnotationHandle::TextLeft || handle == AnnotationHandle::TextRight;
}

[[nodiscard]] PhysicalPoint boxHandleCenter(const BoxAnnotation& box,
                                            AnnotationHandle handle) noexcept;

[[nodiscard]] PhysicalPoint textHandleCenter(const TextAnnotation& text,
                                             AnnotationHandle handle) noexcept;

[[nodiscard]] AnnotationHandle hitTestAnnotationHandles(const AnnotationItem& item,
                                                        PhysicalPoint pt,
                                                        int handleRadiusPx) noexcept;

[[nodiscard]] bool hitTestAnnotationBody(const AnnotationItem& item,
                                         PhysicalPoint pt,
                                         int hitMarginPx) noexcept;

// Scans selected item's handles first, then committed items topmost-first (skipping Mosaic).
[[nodiscard]] AnnotationHitResult hitTestDocument(const AnnotationDocument& doc,
                                                  PhysicalPoint pt,
                                                  std::optional<std::size_t> selectedIndex,
                                                  int handleRadiusPx,
                                                  int hitMarginPx) noexcept;

// Clamped move preserving exact Box width/height, Arrow vector, or Text measuredSize.
[[nodiscard]] AnnotationItem moveAnnotationClamped(const AnnotationItem& original,
                                                   int dx,
                                                   int dy,
                                                   const PhysicalRect& clampBounds);

// 8-way Box resize with edge-flip normalization and minimum valid size >= 2 px.
[[nodiscard]] BoxAnnotation resizeBoxByHandle(const BoxAnnotation& original,
                                              AnnotationHandle handle,
                                              PhysicalPoint targetPt,
                                              const PhysicalRect& clampBounds) noexcept;

// Independent Arrow start/end endpoint drag clamped within clampBounds.
[[nodiscard]] ArrowAnnotation moveArrowEndpoint(const ArrowAnnotation& original,
                                                AnnotationHandle handle,
                                                PhysicalPoint targetPt,
                                                const PhysicalRect& clampBounds) noexcept;

// Resizes committed TextAnnotation wrapWidthPx via TextLeft (pins right edge) or TextRight
// (pins left edge), clamped within clampBounds and enforcing minWidthPx.
[[nodiscard]] TextAnnotation resizeTextWidthByHandle(const TextAnnotation& original,
                                                     AnnotationHandle handle,
                                                     PhysicalPoint targetPt,
                                                     const PhysicalRect& clampBounds,
                                                     int minWidthPx) noexcept;

} // namespace aidiediepaste::core
