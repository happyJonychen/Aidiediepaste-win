#include "core/annotation/AnnotationEditing.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace aidiediepaste::core {
namespace {

constexpr int kMinBoxSizePx = 2;

struct Point2D {
    double x = 0.0;
    double y = 0.0;
};

bool hitCircle(PhysicalPoint pt, PhysicalPoint center, int radiusPx) noexcept {
    const std::int64_t dx =
        static_cast<std::int64_t>(pt.x) - static_cast<std::int64_t>(center.x);
    const std::int64_t dy =
        static_cast<std::int64_t>(pt.y) - static_cast<std::int64_t>(center.y);
    const std::int64_t r = static_cast<std::int64_t>(std::max(1, radiusPx));
    return dx * dx + dy * dy <= r * r;
}

double distanceToSegment(Point2D p, Point2D a, Point2D b) noexcept {
    const double vx = b.x - a.x;
    const double vy = b.y - a.y;
    const double lenSq = vx * vx + vy * vy;
    if (lenSq <= 1e-9) {
        return std::hypot(p.x - a.x, p.y - a.y);
    }
    const double t = std::clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / lenSq, 0.0, 1.0);
    const double projX = a.x + t * vx;
    const double projY = a.y + t * vy;
    return std::hypot(p.x - projX, p.y - projY);
}

double cross2D(Point2D a, Point2D b, Point2D c) noexcept {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool pointNearTriangle(Point2D p, Point2D a, Point2D b, Point2D c, double marginPx) noexcept {
    const double d1 = cross2D(a, b, p);
    const double d2 = cross2D(b, c, p);
    const double d3 = cross2D(c, a, p);
    const bool hasNeg = (d1 < 0.0) || (d2 < 0.0) || (d3 < 0.0);
    const bool hasPos = (d1 > 0.0) || (d2 > 0.0) || (d3 > 0.0);
    if (!(hasNeg && hasPos)) {
        return true;
    }

    return distanceToSegment(p, a, b) <= marginPx || distanceToSegment(p, b, c) <= marginPx ||
           distanceToSegment(p, c, a) <= marginPx;
}

int clampAxisOrigin(int proposed, int extent, int boundMin, int boundMax) noexcept {
    const int maxOrigin = boundMax - extent;
    if (maxOrigin >= boundMin) {
        return std::clamp(proposed, boundMin, maxOrigin);
    }
    // Item is larger than clampBounds along this axis: never squash extent, keep overlapping.
    return std::clamp(proposed, maxOrigin, boundMin);
}

} // namespace

PhysicalPoint boxHandleCenter(const BoxAnnotation& box, AnnotationHandle handle) noexcept {
    const int left = box.bounds.left();
    const int right = box.bounds.right();
    const int top = box.bounds.top();
    const int bottom = box.bounds.bottom();
    const int midX = left + box.bounds.width / 2;
    const int midY = top + box.bounds.height / 2;

    switch (handle) {
    case AnnotationHandle::BoxTopLeft:
        return {left, top};
    case AnnotationHandle::BoxTop:
        return {midX, top};
    case AnnotationHandle::BoxTopRight:
        return {right, top};
    case AnnotationHandle::BoxLeft:
        return {left, midY};
    case AnnotationHandle::BoxRight:
        return {right, midY};
    case AnnotationHandle::BoxBottomLeft:
        return {left, bottom};
    case AnnotationHandle::BoxBottom:
        return {midX, bottom};
    case AnnotationHandle::BoxBottomRight:
        return {right, bottom};
    default:
        return {midX, midY};
    }
}

PhysicalPoint textHandleCenter(const TextAnnotation& text, AnnotationHandle handle) noexcept {
    const PhysicalRect eff = textEffectiveBounds(text);
    const int midY = eff.top() + eff.height / 2;
    switch (handle) {
    case AnnotationHandle::TextLeft:
        return {eff.left(), midY};
    case AnnotationHandle::TextRight:
        return {eff.right(), midY};
    default:
        return {eff.left() + eff.width / 2, midY};
    }
}

AnnotationHandle hitTestAnnotationHandles(const AnnotationItem& item,
                                          PhysicalPoint pt,
                                          int handleRadiusPx) noexcept {
    const int radius = std::max(4, handleRadiusPx);

    if (const auto* box = std::get_if<BoxAnnotation>(&item)) {
        if (box->bounds.isEmpty()) {
            return AnnotationHandle::None;
        }
        constexpr std::array<AnnotationHandle, 8> kHandles = {{
            AnnotationHandle::BoxTopLeft,
            AnnotationHandle::BoxTopRight,
            AnnotationHandle::BoxBottomLeft,
            AnnotationHandle::BoxBottomRight,
            AnnotationHandle::BoxTop,
            AnnotationHandle::BoxBottom,
            AnnotationHandle::BoxLeft,
            AnnotationHandle::BoxRight,
        }};
        for (const AnnotationHandle handle : kHandles) {
            if (hitCircle(pt, boxHandleCenter(*box, handle), radius)) {
                return handle;
            }
        }
        return AnnotationHandle::None;
    }

    if (const auto* arrow = std::get_if<ArrowAnnotation>(&item)) {
        if (arrow->start == arrow->end) {
            return AnnotationHandle::None;
        }
        if (hitCircle(pt, arrow->end, radius)) {
            return AnnotationHandle::ArrowEnd;
        }
        if (hitCircle(pt, arrow->start, radius)) {
            return AnnotationHandle::ArrowStart;
        }
        return AnnotationHandle::None;
    }

    if (const auto* text = std::get_if<TextAnnotation>(&item)) {
        const PhysicalRect eff = textEffectiveBounds(*text);
        if (eff.isEmpty()) {
            return AnnotationHandle::None;
        }
        if (hitCircle(pt, textHandleCenter(*text, AnnotationHandle::TextRight), radius)) {
            return AnnotationHandle::TextRight;
        }
        if (hitCircle(pt, textHandleCenter(*text, AnnotationHandle::TextLeft), radius)) {
            return AnnotationHandle::TextLeft;
        }
        return AnnotationHandle::None;
    }

    return AnnotationHandle::None;
}

bool hitTestAnnotationBody(const AnnotationItem& item,
                           PhysicalPoint pt,
                           int hitMarginPx) noexcept {
    const int margin = std::max(1, hitMarginPx);

    if (const auto* box = std::get_if<BoxAnnotation>(&item)) {
        if (box->bounds.isEmpty()) {
            return false;
        }
        const int tol = std::max(margin, (std::max(1, box->strokeWidthPx) + 1) / 2 + margin);
        const int left = box->bounds.left();
        const int right = box->bounds.right();
        const int top = box->bounds.top();
        const int bottom = box->bounds.bottom();

        if (pt.x < left - tol || pt.x > right + tol || pt.y < top - tol || pt.y > bottom + tol) {
            return false;
        }

        // Hollow interior pass-through: strictly exclude interior when box is wider/taller than 2*tol.
        const int innerLeft = left + tol;
        const int innerRight = right - tol;
        const int innerTop = top + tol;
        const int innerBottom = bottom - tol;
        if (innerLeft < innerRight && innerTop < innerBottom && pt.x > innerLeft &&
            pt.x < innerRight && pt.y > innerTop && pt.y < innerBottom) {
            return false;
        }
        return true;
    }

    if (const auto* arrow = std::get_if<ArrowAnnotation>(&item)) {
        if (arrow->start == arrow->end) {
            return false;
        }

        const Point2D p{static_cast<double>(pt.x), static_cast<double>(pt.y)};
        const Point2D p1{static_cast<double>(arrow->start.x), static_cast<double>(arrow->start.y)};
        const Point2D p2{static_cast<double>(arrow->end.x), static_cast<double>(arrow->end.y)};

        const double tol =
            static_cast<double>(std::max(margin, (std::max(1, arrow->strokeWidthPx) + 1) / 2 + margin));
        if (distanceToSegment(p, p1, p2) <= tol) {
            return true;
        }
        if (arrow->headStyle == LineHeadStyle::None) {
            return false;
        }

        // Arrowhead proximity matching AnnotationRenderer::renderArrow geometry.
        const double dx = p2.x - p1.x;
        const double dy = p2.y - p1.y;
        const double len = std::hypot(dx, dy);
        if (len < 1.0) {
            return false;
        }
        const double ux = dx / len;
        const double uy = dy / len;
        const double nx = -uy;
        const double ny = ux;
        const double headLen =
            std::clamp(static_cast<double>(std::max(1, arrow->strokeWidthPx)) * 4.2, 12.0, len * 0.65);
        const double headHalfW = headLen * 0.44;
        const Point2D baseCenter{p2.x - ux * headLen, p2.y - uy * headLen};
        const Point2D leftWing{baseCenter.x + nx * headHalfW, baseCenter.y + ny * headHalfW};
        const Point2D rightWing{baseCenter.x - nx * headHalfW, baseCenter.y - ny * headHalfW};
        return pointNearTriangle(p, p2, leftWing, rightWing, static_cast<double>(margin));
    }

    if (const auto* brush = std::get_if<BrushAnnotation>(&item)) {
        if (brush->points.empty() || brush->strokeWidthPx <= 0) {
            return false;
        }
        const int tolInt =
            std::max(margin, (std::max(1, brush->strokeWidthPx) + 1) / 2 + margin);
        const PhysicalRect ptsBounds = brushPointsBounds(*brush);
        if (ptsBounds.isEmpty() || pt.x < ptsBounds.left() - tolInt ||
            pt.x > (ptsBounds.right() - 1) + tolInt || pt.y < ptsBounds.top() - tolInt ||
            pt.y > (ptsBounds.bottom() - 1) + tolInt) {
            return false;
        }

        const Point2D p{static_cast<double>(pt.x), static_cast<double>(pt.y)};
        const double tol = static_cast<double>(tolInt);
        if (brush->points.size() == 1U) {
            const auto& p0 = brush->points.front();
            return std::hypot(p.x - static_cast<double>(p0.x), p.y - static_cast<double>(p0.y)) <=
                   tol;
        }
        for (std::size_t i = 0; i + 1U < brush->points.size(); ++i) {
            const Point2D a{static_cast<double>(brush->points[i].x),
                            static_cast<double>(brush->points[i].y)};
            const Point2D b{static_cast<double>(brush->points[i + 1U].x),
                            static_cast<double>(brush->points[i + 1U].y)};
            if (distanceToSegment(p, a, b) <= tol) {
                return true;
            }
        }
        return false;
    }

    if (const auto* text = std::get_if<TextAnnotation>(&item)) {
        const PhysicalRect bounds = textEffectiveBounds(*text);
        if (bounds.isEmpty()) {
            return false;
        }
        const int pad = std::max(4, margin);
        return pt.x >= bounds.left() - pad && pt.x <= bounds.right() + pad &&
               pt.y >= bounds.top() - pad && pt.y <= bounds.bottom() + pad;
    }

    // MosaicAnnotation is strictly non-selectable in P3.
    return false;
}

AnnotationHitResult hitTestDocument(const AnnotationDocument& doc,
                                    PhysicalPoint pt,
                                    std::optional<std::size_t> selectedIndex,
                                    int handleRadiusPx,
                                    int hitMarginPx) noexcept {
    // 1. Test handles of the currently selected item first.
    if (selectedIndex.has_value()) {
        if (const AnnotationItem* selItem = doc.at(*selectedIndex)) {
            const AnnotationHandle handle =
                hitTestAnnotationHandles(*selItem, pt, handleRadiusPx);
            if (handle != AnnotationHandle::None) {
                return {*selectedIndex, handle};
            }
        }
    }

    // 2. Scan bodies topmost-first, skipping MosaicAnnotation.
    const auto& items = doc.items();
    for (std::size_t rev = items.size(); rev > 0; --rev) {
        const std::size_t idx = rev - 1;
        if (std::holds_alternative<MosaicAnnotation>(items[idx])) {
            continue;
        }
        if (hitTestAnnotationBody(items[idx], pt, hitMarginPx)) {
            return {idx, AnnotationHandle::Body};
        }
    }

    return {};
}

AnnotationItem moveAnnotationClamped(const AnnotationItem& original,
                                     int dx,
                                     int dy,
                                     const PhysicalRect& clampBounds) {
    if (clampBounds.isEmpty()) {
        return translatedAnnotation(original, dx, dy);
    }

    return std::visit(
        [dx, dy, &clampBounds](const auto& shape) -> AnnotationItem {
            using T = std::decay_t<decltype(shape)>;
            T copy = shape;
            if constexpr (std::is_same_v<T, BoxAnnotation>) {
                copy.bounds.x = clampAxisOrigin(
                    shape.bounds.x + dx, shape.bounds.width, clampBounds.left(), clampBounds.right());
                copy.bounds.y = clampAxisOrigin(
                    shape.bounds.y + dy, shape.bounds.height, clampBounds.top(), clampBounds.bottom());
            } else if constexpr (std::is_same_v<T, ArrowAnnotation>) {
                const int minX = std::min(shape.start.x, shape.end.x);
                const int maxX = std::max(shape.start.x, shape.end.x);
                const int minY = std::min(shape.start.y, shape.end.y);
                const int maxY = std::max(shape.start.y, shape.end.y);

                const int newMinX = clampAxisOrigin(
                    minX + dx, maxX - minX, clampBounds.left(), clampBounds.right());
                const int newMinY = clampAxisOrigin(
                    minY + dy, maxY - minY, clampBounds.top(), clampBounds.bottom());
                const int clampedDx = newMinX - minX;
                const int clampedDy = newMinY - minY;

                copy.start.x = shape.start.x + clampedDx;
                copy.start.y = shape.start.y + clampedDy;
                copy.end.x = shape.end.x + clampedDx;
                copy.end.y = shape.end.y + clampedDy;
            } else if constexpr (std::is_same_v<T, BrushAnnotation>) {
                const PhysicalRect pts = brushPointsBounds(shape);
                if (!pts.isEmpty()) {
                    const int minX = pts.left();
                    const int maxX = pts.right() - 1;
                    const int minY = pts.top();
                    const int maxY = pts.bottom() - 1;

                    const int newMinX = clampAxisOrigin(
                        minX + dx, maxX - minX, clampBounds.left(), clampBounds.right());
                    const int newMinY = clampAxisOrigin(
                        minY + dy, maxY - minY, clampBounds.top(), clampBounds.bottom());
                    const int clampedDx = newMinX - minX;
                    const int clampedDy = newMinY - minY;

                    for (auto& pt : copy.points) {
                        pt.x += clampedDx;
                        pt.y += clampedDy;
                    }
                    copy.cachedPointBounds = {minX + clampedDx, minY + clampedDy, pts.width, pts.height};
                }
            } else if constexpr (std::is_same_v<T, TextAnnotation>) {
                const PhysicalRect eff = textEffectiveBounds(shape);
                copy.anchor.x = clampAxisOrigin(
                    shape.anchor.x + dx, eff.width, clampBounds.left(), clampBounds.right());
                copy.anchor.y = clampAxisOrigin(
                    shape.anchor.y + dy, eff.height, clampBounds.top(), clampBounds.bottom());
            } else if constexpr (std::is_same_v<T, MosaicAnnotation>) {
                copy.rect.x += dx;
                copy.rect.y += dy;
                for (auto& pt : copy.points) {
                    pt.x += dx;
                    pt.y += dy;
                }
            }
            return copy;
        },
        original);
}

BoxAnnotation resizeBoxByHandle(const BoxAnnotation& original,
                                AnnotationHandle handle,
                                PhysicalPoint targetPt,
                                const PhysicalRect& clampBounds) noexcept {
    BoxAnnotation result = original;
    if (!isBoxResizeHandle(handle)) {
        return result;
    }

    int px = targetPt.x;
    int py = targetPt.y;
    if (!clampBounds.isEmpty()) {
        px = std::clamp(px, clampBounds.left(), clampBounds.right());
        py = std::clamp(py, clampBounds.top(), clampBounds.bottom());
    }

    int left = original.bounds.left();
    int top = original.bounds.top();
    int right = original.bounds.right();
    int bottom = original.bounds.bottom();

    switch (handle) {
    case AnnotationHandle::BoxTopLeft:
        left = px;
        top = py;
        break;
    case AnnotationHandle::BoxTop:
        top = py;
        break;
    case AnnotationHandle::BoxTopRight:
        right = px;
        top = py;
        break;
    case AnnotationHandle::BoxLeft:
        left = px;
        break;
    case AnnotationHandle::BoxRight:
        right = px;
        break;
    case AnnotationHandle::BoxBottomLeft:
        left = px;
        bottom = py;
        break;
    case AnnotationHandle::BoxBottom:
        bottom = py;
        break;
    case AnnotationHandle::BoxBottomRight:
        right = px;
        bottom = py;
        break;
    default:
        break;
    }

    if (left > right) {
        std::swap(left, right);
    }
    if (top > bottom) {
        std::swap(top, bottom);
    }

    if (!clampBounds.isEmpty()) {
        left = std::clamp(left, clampBounds.left(), clampBounds.right());
        right = std::clamp(right, clampBounds.left(), clampBounds.right());
        top = std::clamp(top, clampBounds.top(), clampBounds.bottom());
        bottom = std::clamp(bottom, clampBounds.top(), clampBounds.bottom());

        const int minW = std::min(kMinBoxSizePx, clampBounds.width);
        const int minH = std::min(kMinBoxSizePx, clampBounds.height);
        if (right - left < minW) {
            right = std::min(clampBounds.right(), left + minW);
            left = std::max(clampBounds.left(), right - minW);
        }
        if (bottom - top < minH) {
            bottom = std::min(clampBounds.bottom(), top + minH);
            top = std::max(clampBounds.top(), bottom - minH);
        }
    } else {
        if (right - left < kMinBoxSizePx) {
            right = left + kMinBoxSizePx;
        }
        if (bottom - top < kMinBoxSizePx) {
            bottom = top + kMinBoxSizePx;
        }
    }

    result.bounds = {left, top, right - left, bottom - top};
    return result;
}

ArrowAnnotation moveArrowEndpoint(const ArrowAnnotation& original,
                                  AnnotationHandle handle,
                                  PhysicalPoint targetPt,
                                  const PhysicalRect& clampBounds) noexcept {
    ArrowAnnotation result = original;
    if (!isArrowEndpointHandle(handle)) {
        return result;
    }

    PhysicalPoint pt = targetPt;
    if (!clampBounds.isEmpty()) {
        pt.x = std::clamp(pt.x, clampBounds.left(), clampBounds.right());
        pt.y = std::clamp(pt.y, clampBounds.top(), clampBounds.bottom());
    }

    if (handle == AnnotationHandle::ArrowStart) {
        result.start = pt;
    } else if (handle == AnnotationHandle::ArrowEnd) {
        result.end = pt;
    }
    return result;
}

TextAnnotation resizeTextWidthByHandle(const TextAnnotation& original,
                                       AnnotationHandle handle,
                                       PhysicalPoint targetPt,
                                       const PhysicalRect& clampBounds,
                                       int minWidthPx) noexcept {
    TextAnnotation result = original;
    if (!isTextResizeHandle(handle)) {
        return result;
    }

    const PhysicalRect eff = textEffectiveBounds(original);
    if (eff.isEmpty()) {
        return result;
    }

    const int oldLeft = eff.left();
    const int oldRight = eff.right();
    int safeMinW = std::max(16, minWidthPx);
    if (!clampBounds.isEmpty()) {
        safeMinW = std::min(safeMinW, std::max(1, clampBounds.width));
    }

    if (handle == AnnotationHandle::TextRight) {
        const int maxRight = clampBounds.isEmpty() ? targetPt.x : clampBounds.right();
        const int minRight =
            clampBounds.isEmpty() ? (oldLeft + safeMinW) : std::min(maxRight, oldLeft + safeMinW);
        const int newRight = std::clamp(targetPt.x, minRight, std::max(minRight, maxRight));
        result.wrapWidthPx = std::max(1, newRight - oldLeft);
        return result;
    }

    // TextLeft: pin right edge at oldRight and adjust both anchor.x and wrapWidthPx.
    const int minLeft = clampBounds.isEmpty() ? targetPt.x : clampBounds.left();
    const int maxLeft =
        clampBounds.isEmpty() ? (oldRight - safeMinW) : std::max(minLeft, oldRight - safeMinW);
    const int newLeft = std::clamp(targetPt.x, std::min(minLeft, maxLeft), maxLeft);
    result.anchor.x = newLeft;
    result.wrapWidthPx = std::max(1, oldRight - newLeft);
    return result;
}

} // namespace aidiediepaste::core
