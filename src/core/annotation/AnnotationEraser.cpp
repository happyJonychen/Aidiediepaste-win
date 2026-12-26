#include "core/annotation/AnnotationEraser.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace aidiediepaste::core {
namespace {

constexpr double kZeroEps = 1e-12;
constexpr double kParamEps = 1e-6;
constexpr double kTangentEps = 1e-9;

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

struct ClipInterval {
    bool hit = false;
    double t0 = 0.0;
    double t1 = 0.0;
};

struct PolylineSplitResult {
    bool modified = false;
    std::vector<std::vector<PhysicalPoint>> pieces;
};

[[nodiscard]] Vec2 toVec2(PhysicalPoint pt) noexcept {
    return {static_cast<double>(pt.x), static_cast<double>(pt.y)};
}

[[nodiscard]] PhysicalPoint roundPoint(Vec2 v) noexcept {
    return {static_cast<int>(std::lround(v.x)), static_cast<int>(std::lround(v.y))};
}

[[nodiscard]] double orient2D(Vec2 a, Vec2 b, Vec2 c) noexcept {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

[[nodiscard]] bool onSegmentBox(Vec2 a, Vec2 p, Vec2 b) noexcept {
    constexpr double kTol = 1e-9;
    return p.x >= std::min(a.x, b.x) - kTol && p.x <= std::max(a.x, b.x) + kTol &&
           p.y >= std::min(a.y, b.y) - kTol && p.y <= std::max(a.y, b.y) + kTol;
}

[[nodiscard]] bool segmentsIntersect(Vec2 a, Vec2 b, Vec2 c, Vec2 d) noexcept {
    const double o1 = orient2D(a, b, c);
    const double o2 = orient2D(a, b, d);
    const double o3 = orient2D(c, d, a);
    const double o4 = orient2D(c, d, b);

    const bool straddle1 = (o1 > 0.0 && o2 < 0.0) || (o1 < 0.0 && o2 > 0.0);
    const bool straddle2 = (o3 > 0.0 && o4 < 0.0) || (o3 < 0.0 && o4 > 0.0);
    if (straddle1 && straddle2) {
        return true;
    }

    if (std::abs(o1) <= 1e-9 && onSegmentBox(a, c, b)) {
        return true;
    }
    if (std::abs(o2) <= 1e-9 && onSegmentBox(a, d, b)) {
        return true;
    }
    if (std::abs(o3) <= 1e-9 && onSegmentBox(c, a, d)) {
        return true;
    }
    if (std::abs(o4) <= 1e-9 && onSegmentBox(c, b, d)) {
        return true;
    }
    return false;
}

[[nodiscard]] double pointToSegmentDistSq(Vec2 p, Vec2 a, Vec2 b) noexcept {
    const double vx = b.x - a.x;
    const double vy = b.y - a.y;
    const double lenSq = vx * vx + vy * vy;
    if (lenSq <= kZeroEps) {
        const double dx = p.x - a.x;
        const double dy = p.y - a.y;
        return dx * dx + dy * dy;
    }
    const double t = std::clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / lenSq, 0.0, 1.0);
    const double projX = a.x + t * vx;
    const double projY = a.y + t * vy;
    const double dx = p.x - projX;
    const double dy = p.y - projY;
    return dx * dx + dy * dy;
}

[[nodiscard]] double segmentToSegmentDistSq(Vec2 a, Vec2 b, Vec2 c, Vec2 d) noexcept {
    if (segmentsIntersect(a, b, c, d)) {
        return 0.0;
    }
    return std::min({
        pointToSegmentDistSq(a, c, d),
        pointToSegmentDistSq(b, c, d),
        pointToSegmentDistSq(c, a, b),
        pointToSegmentDistSq(d, a, b),
    });
}

[[nodiscard]] bool pointInTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c) noexcept {
    const double d1 = orient2D(a, b, p);
    const double d2 = orient2D(b, c, p);
    const double d3 = orient2D(c, a, p);
    const bool hasNeg = (d1 < 0.0) || (d2 < 0.0) || (d3 < 0.0);
    const bool hasPos = (d1 > 0.0) || (d2 > 0.0) || (d3 > 0.0);
    return !(hasNeg && hasPos);
}

[[nodiscard]] double segmentToRectDistSq(Vec2 c0, Vec2 c1, const PhysicalRect& rect) noexcept {
    if (rect.isEmpty()) {
        return std::numeric_limits<double>::infinity();
    }

    const double left = static_cast<double>(rect.left());
    const double right = static_cast<double>(rect.right());
    const double top = static_cast<double>(rect.top());
    const double bottom = static_cast<double>(rect.bottom());

    const auto containsPt = [left, right, top, bottom](Vec2 p) noexcept {
        return p.x >= left && p.x <= right && p.y >= top && p.y <= bottom;
    };
    if (containsPt(c0) || containsPt(c1)) {
        return 0.0;
    }

    const Vec2 tl{left, top};
    const Vec2 tr{right, top};
    const Vec2 br{right, bottom};
    const Vec2 bl{left, bottom};

    return std::min({
        segmentToSegmentDistSq(c0, c1, tl, tr),
        segmentToSegmentDistSq(c0, c1, tr, br),
        segmentToSegmentDistSq(c0, c1, br, bl),
        segmentToSegmentDistSq(c0, c1, bl, tl),
    });
}

[[nodiscard]] PhysicalRect expandedCapsuleBounds(const EraserCapsule& capsule,
                                                 double extraRadiusPx) noexcept {
    const int minX = std::min(capsule.start.x, capsule.end.x);
    const int maxX = std::max(capsule.start.x, capsule.end.x);
    const int minY = std::min(capsule.start.y, capsule.end.y);
    const int maxY = std::max(capsule.start.y, capsule.end.y);
    const int pad = static_cast<int>(std::ceil(std::max(0.0, capsule.radiusPx) + extraRadiusPx)) + 2;
    return {
        minX - pad,
        minY - pad,
        (maxX - minX) + 1 + pad * 2,
        (maxY - minY) + 1 + pad * 2,
    };
}

[[nodiscard]] bool clipLinearSlab(double p0,
                                  double dp,
                                  double lo,
                                  double hi,
                                  double& tMin,
                                  double& tMax) noexcept {
    if (std::abs(dp) <= kZeroEps) {
        return p0 >= lo && p0 <= hi;
    }
    const double inv = 1.0 / dp;
    double t1 = (lo - p0) * inv;
    double t2 = (hi - p0) * inv;
    if (t1 > t2) {
        std::swap(t1, t2);
    }
    tMin = std::max(tMin, t1);
    tMax = std::min(tMax, t2);
    return tMin <= tMax;
}

[[nodiscard]] ClipInterval clipSegmentAgainstDisk(Vec2 a,
                                                  Vec2 d,
                                                  Vec2 center,
                                                  double rSq) noexcept {
    const double fx = a.x - center.x;
    const double fy = a.y - center.y;
    const double qa = d.x * d.x + d.y * d.y;
    const double qc = fx * fx + fy * fy - rSq;

    if (qa <= kZeroEps) {
        return (qc <= 0.0) ? ClipInterval{true, 0.0, 1.0} : ClipInterval{};
    }

    const double qb = fx * d.x + fy * d.y;
    const double disc = qb * qb - qa * qc;
    if (disc < 0.0) {
        return {};
    }

    const double sqrtDisc = std::sqrt(std::max(0.0, disc));
    const double rawT0 = (-qb - sqrtDisc) / qa;
    const double rawT1 = (-qb + sqrtDisc) / qa;
    if (rawT1 < 0.0 || rawT0 > 1.0) {
        return {};
    }

    const double t0 = std::max(0.0, rawT0);
    const double t1 = std::min(1.0, rawT1);
    if (t0 > t1) {
        return {};
    }
    return {true, t0, t1};
}

// Exact closed-form intersection of line segment P(t) = a + t*(b - a), t in [0, 1],
// with convex Capsule(c0, c1, radius) = Disk(c0, radius) U Stadium(c0, c1, radius) U Disk(c1, radius).
[[nodiscard]] ClipInterval clipSegmentAgainstCapsule(Vec2 a,
                                                     Vec2 b,
                                                     Vec2 c0,
                                                     Vec2 c1,
                                                     double radius) noexcept {
    const Vec2 d{b.x - a.x, b.y - a.y};
    const double rSq = radius * radius;

    bool anyHit = false;
    double bestT0 = 1.0;
    double bestT1 = 0.0;
    const auto merge = [&](const ClipInterval& iv) noexcept {
        if (!iv.hit) {
            return;
        }
        if (!anyHit) {
            anyHit = true;
            bestT0 = iv.t0;
            bestT1 = iv.t1;
        } else {
            bestT0 = std::min(bestT0, iv.t0);
            bestT1 = std::max(bestT1, iv.t1);
        }
    };

    merge(clipSegmentAgainstDisk(a, d, c0, rSq));

    const double ux = c1.x - c0.x;
    const double uy = c1.y - c0.y;
    const double lenSq = ux * ux + uy * uy;
    if (lenSq > kZeroEps) {
        merge(clipSegmentAgainstDisk(a, d, c1, rSq));

        const double len = std::sqrt(lenSq);
        const double tx = ux / len;
        const double ty = uy / len;
        const double nx = -ty;
        const double ny = tx;

        const double fx = a.x - c0.x;
        const double fy = a.y - c0.y;
        const double s0 = fx * tx + fy * ty;
        const double ds = d.x * tx + d.y * ty;
        const double w0 = fx * nx + fy * ny;
        const double dw = d.x * nx + d.y * ny;

        double tMin = 0.0;
        double tMax = 1.0;
        if (clipLinearSlab(s0, ds, 0.0, len, tMin, tMax) &&
            clipLinearSlab(w0, dw, -radius, radius, tMin, tMax)) {
            merge({true, tMin, tMax});
        }
    }

    if (!anyHit) {
        return {};
    }
    return {true, bestT0, bestT1};
}

void appendPointUnique(std::vector<PhysicalPoint>& dst, PhysicalPoint pt) {
    if (dst.empty() || dst.back() != pt) {
        dst.push_back(pt);
    }
}

[[nodiscard]] PolylineSplitResult splitPolylineByCapsule(
    std::span<const PhysicalPoint> points,
    const PhysicalRect& pointsBounds,
    const EraserCapsule& capsule,
    double effectiveRadiusPx) {
    if (points.empty()) {
        return {};
    }

    const PhysicalRect capBounds = expandedCapsuleBounds(capsule, effectiveRadiusPx);
    if (!pointsBounds.isEmpty() && pointsBounds.intersected(capBounds).isEmpty()) {
        return {};
    }

    const Vec2 c0 = toVec2(capsule.start);
    const Vec2 c1 = toVec2(capsule.end);

    if (points.size() == 1U) {
        const double rSq = effectiveRadiusPx * effectiveRadiusPx;
        if (pointToSegmentDistSq(toVec2(points.front()), c0, c1) <= rSq) {
            return {.modified = true, .pieces = {}};
        }
        return {};
    }

    std::vector<std::vector<PhysicalPoint>> pieces;
    std::vector<PhysicalPoint> currentPiece;
    bool anyHit = false;

    const auto flushCurrent = [&]() {
        // Multi-point strokes drop degenerate < 2 point rounding slivers so zero stray dust dots remain.
        if (currentPiece.size() >= 2U) {
            pieces.push_back(std::move(currentPiece));
        }
        currentPiece.clear();
    };

    for (std::size_t i = 0; i + 1U < points.size(); ++i) {
        const PhysicalPoint pA = points[i];
        const PhysicalPoint pB = points[i + 1U];
        const Vec2 a = toVec2(pA);
        const Vec2 b = toVec2(pB);

        const ClipInterval clip = clipSegmentAgainstCapsule(a, b, c0, c1, effectiveRadiusPx);

        // Treat zero-width tangential boundary kisses (t0 == t1 strictly interior) as non-cuts
        // so grazing an edge by 0.000 px does not split a stroke with zero gap.
        const bool isZeroWidthKiss =
            clip.hit && (clip.t1 - clip.t0 <= kTangentEps) &&
            !(clip.t0 <= kTangentEps && clip.t1 >= 1.0 - kTangentEps);

        if (!clip.hit || isZeroWidthKiss) {
            appendPointUnique(currentPiece, pA);
            appendPointUnique(currentPiece, pB);
            continue;
        }

        anyHit = true;

        const double dx = b.x - a.x;
        const double dy = b.y - a.y;

        if (clip.t0 > kParamEps) {
            const PhysicalPoint q0 = roundPoint({a.x + clip.t0 * dx, a.y + clip.t0 * dy});
            appendPointUnique(currentPiece, pA);
            appendPointUnique(currentPiece, q0);
            flushCurrent();
        } else {
            flushCurrent();
        }

        if (clip.t1 < 1.0 - kParamEps) {
            const PhysicalPoint q1 = roundPoint({a.x + clip.t1 * dx, a.y + clip.t1 * dy});
            appendPointUnique(currentPiece, q1);
            appendPointUnique(currentPiece, pB);
        }
    }

    flushCurrent();

    if (!anyHit) {
        return {};
    }
    if (pieces.size() == 1U && pieces.front().size() == points.size() &&
        std::equal(pieces.front().begin(), pieces.front().end(), points.begin())) {
        return {};
    }

    return {.modified = true, .pieces = std::move(pieces)};
}

} // namespace

bool doesCapsuleHitWholeObject(const AnnotationItem& item,
                               const EraserCapsule& capsule) noexcept {
    const double radius = std::max(0.5, capsule.radiusPx);
    const Vec2 c0 = toVec2(capsule.start);
    const Vec2 c1 = toVec2(capsule.end);

    if (const auto* box = std::get_if<BoxAnnotation>(&item)) {
        if (box->bounds.isEmpty()) {
            return false;
        }
        const double effRadius = radius + static_cast<double>(std::max(1, box->strokeWidthPx)) * 0.5;
        if (box->bounds.intersected(expandedCapsuleBounds(capsule, effRadius)).isEmpty()) {
            return false;
        }

        // Border-only test: sweeping inside a hollow box NEVER deletes the box.
        const double left = static_cast<double>(box->bounds.left());
        const double right = static_cast<double>(box->bounds.right());
        const double top = static_cast<double>(box->bounds.top());
        const double bottom = static_cast<double>(box->bounds.bottom());
        const Vec2 tl{left, top};
        const Vec2 tr{right, top};
        const Vec2 br{right, bottom};
        const Vec2 bl{left, bottom};

        const double effSq = effRadius * effRadius;
        return segmentToSegmentDistSq(c0, c1, tl, tr) <= effSq ||
               segmentToSegmentDistSq(c0, c1, tr, br) <= effSq ||
               segmentToSegmentDistSq(c0, c1, br, bl) <= effSq ||
               segmentToSegmentDistSq(c0, c1, bl, tl) <= effSq;
    }

    if (const auto* arrow = std::get_if<ArrowAnnotation>(&item)) {
        if (arrow->start == arrow->end) {
            return false;
        }
        if (annotationBounds(item).intersected(expandedCapsuleBounds(capsule, 0.0)).isEmpty()) {
            return false;
        }

        const Vec2 p1 = toVec2(arrow->start);
        const Vec2 p2 = toVec2(arrow->end);
        const double shaftRadius =
            radius + static_cast<double>(std::max(1, arrow->strokeWidthPx)) * 0.5;
        if (segmentToSegmentDistSq(c0, c1, p1, p2) <= shaftRadius * shaftRadius) {
            return true;
        }

        if (arrow->headStyle == LineHeadStyle::None) {
            return false;
        }

        // Exact arrowhead geometry matching AnnotationRenderer::renderArrow & AnnotationEditing.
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
        const double headLen = std::clamp(
            static_cast<double>(std::max(1, arrow->strokeWidthPx)) * 4.2, 12.0, len * 0.65);
        const double headHalfW = headLen * 0.44;
        const Vec2 baseCenter{p2.x - ux * headLen, p2.y - uy * headLen};
        const Vec2 leftWing{baseCenter.x + nx * headHalfW, baseCenter.y + ny * headHalfW};
        const Vec2 rightWing{baseCenter.x - nx * headHalfW, baseCenter.y - ny * headHalfW};

        if (pointInTriangle(c0, p2, leftWing, rightWing) ||
            pointInTriangle(c1, p2, leftWing, rightWing)) {
            return true;
        }
        const double rSq = radius * radius;
        return segmentToSegmentDistSq(c0, c1, p2, leftWing) <= rSq ||
               segmentToSegmentDistSq(c0, c1, leftWing, rightWing) <= rSq ||
               segmentToSegmentDistSq(c0, c1, rightWing, p2) <= rSq;
    }

    if (const auto* text = std::get_if<TextAnnotation>(&item)) {
        const PhysicalRect eff = textEffectiveBounds(*text);
        if (eff.isEmpty()) {
            return false;
        }
        if (eff.intersected(expandedCapsuleBounds(capsule, 0.0)).isEmpty()) {
            return false;
        }
        return segmentToRectDistSq(c0, c1, eff) <= radius * radius;
    }

    if (const auto* mosaic = std::get_if<MosaicAnnotation>(&item)) {
        if (mosaic->shape != MosaicShape::Rect || mosaic->rect.isEmpty()) {
            return false;
        }
        if (mosaic->rect.intersected(expandedCapsuleBounds(capsule, 0.0)).isEmpty()) {
            return false;
        }
        return segmentToRectDistSq(c0, c1, mosaic->rect) <= radius * radius;
    }

    // BrushAnnotation and MosaicAnnotation (Brush) are partially split, never whole-erased.
    return false;
}

EraseSweepResult eraseWithCapsule(std::span<const AnnotationItem> items,
                                  const EraserCapsule& capsule) {
    EraseSweepResult result;
    if (items.empty()) {
        return result;
    }

    const double radius = std::max(0.5, capsule.radiusPx);
    const EraserCapsule safeCapsule{capsule.start, capsule.end, radius};

    const auto ensureModified = [&](std::size_t currentIndex) {
        if (!result.modified) {
            result.modified = true;
            result.updatedItems.reserve(items.size() + 2U);
            for (std::size_t j = 0; j < currentIndex; ++j) {
                result.updatedItems.push_back(items[j]);
            }
        }
    };

    for (std::size_t i = 0; i < items.size(); ++i) {
        const AnnotationItem& item = items[i];

        if (const auto* brush = std::get_if<BrushAnnotation>(&item)) {
            const double effRadius =
                radius + static_cast<double>(std::max(1, brush->strokeWidthPx)) * 0.5;
            PolylineSplitResult split = splitPolylineByCapsule(
                brush->points, brushPointsBounds(*brush), safeCapsule, effRadius);
            if (!split.modified) {
                if (result.modified) {
                    result.updatedItems.push_back(item);
                }
                continue;
            }

            ensureModified(i);
            result.dirtyBounds = result.dirtyBounds.united(annotationBounds(item));
            for (auto& piecePts : split.pieces) {
                BrushAnnotation piece{};
                piece.color = brush->color;
                piece.strokeWidthPx = brush->strokeWidthPx;
                piece.cachedPointBounds = computeBrushPointBounds(piecePts);
                piece.points = std::move(piecePts);
                AnnotationItem replacement{std::move(piece)};
                if (isAnnotationValid(replacement)) {
                    result.dirtyBounds = result.dirtyBounds.united(annotationBounds(replacement));
                    result.updatedItems.push_back(std::move(replacement));
                }
            }
            continue;
        }

        if (const auto* mosaic = std::get_if<MosaicAnnotation>(&item);
            mosaic != nullptr && mosaic->shape == MosaicShape::Brush) {
            const double effRadius =
                radius + static_cast<double>(std::max(1, mosaic->brushWidthPx)) * 0.5;
            const PhysicalRect ptsBounds = computeBrushPointBounds(mosaic->points);
            PolylineSplitResult split =
                splitPolylineByCapsule(mosaic->points, ptsBounds, safeCapsule, effRadius);
            if (!split.modified) {
                if (result.modified) {
                    result.updatedItems.push_back(item);
                }
                continue;
            }

            ensureModified(i);
            result.dirtyBounds = result.dirtyBounds.united(annotationBounds(item));
            for (auto& piecePts : split.pieces) {
                MosaicAnnotation piece{};
                piece.shape = MosaicShape::Brush;
                piece.points = std::move(piecePts);
                piece.brushWidthPx = mosaic->brushWidthPx;
                piece.blockSizePx = mosaic->blockSizePx;
                AnnotationItem replacement{std::move(piece)};
                if (isAnnotationValid(replacement)) {
                    result.dirtyBounds = result.dirtyBounds.united(annotationBounds(replacement));
                    result.updatedItems.push_back(std::move(replacement));
                }
            }
            continue;
        }

        // Whole-object annotations: Box (border-only), Arrow/Line, Text, Mosaic Rect.
        if (doesCapsuleHitWholeObject(item, safeCapsule)) {
            ensureModified(i);
            result.dirtyBounds = result.dirtyBounds.united(annotationBounds(item));
            continue;
        }

        if (result.modified) {
            result.updatedItems.push_back(item);
        }
    }

    return result;
}

std::vector<std::size_t> findWholeObjectsHitByEraser(const AnnotationDocument& doc,
                                                     PhysicalPoint pt,
                                                     double radiusPx) {
    std::vector<std::size_t> hits;
    const auto& items = doc.items();
    if (items.empty()) {
        return hits;
    }

    const EraserCapsule pointCapsule{pt, pt, std::max(0.5, radiusPx)};
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (doesCapsuleHitWholeObject(items[i], pointCapsule)) {
            hits.push_back(i);
        }
    }
    return hits;
}

} // namespace aidiediepaste::core
