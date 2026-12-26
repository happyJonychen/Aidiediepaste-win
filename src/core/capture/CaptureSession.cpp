#include "core/capture/CaptureSession.h"

#include "core/capture/SubElementFilter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <utility>

namespace aidiediepaste::core {
namespace {

void sortAndDeduplicateRectsByArea(std::vector<PhysicalRect>& rects) {
    std::sort(rects.begin(), rects.end(), [](const PhysicalRect& a, const PhysicalRect& b) {
        const std::int64_t areaA = static_cast<std::int64_t>(a.area());
        const std::int64_t areaB = static_cast<std::int64_t>(b.area());
        if (areaA != areaB) {
            return areaA < areaB;
        }
        if (a.x != b.x) {
            return a.x < b.x;
        }
        if (a.y != b.y) {
            return a.y < b.y;
        }
        if (a.width != b.width) {
            return a.width < b.width;
        }
        return a.height < b.height;
    });
    rects.erase(std::unique(rects.begin(), rects.end()), rects.end());
}

[[nodiscard]] bool rectContainsRect(const PhysicalRect& outer, const PhysicalRect& inner) noexcept {
    return !outer.isEmpty() && !inner.isEmpty() &&
           outer.left() <= inner.left() && outer.top() <= inner.top() &&
           outer.right() >= inner.right() && outer.bottom() >= inner.bottom();
}

// Bridges narrow inter-item gaps (e.g., 2-12 px spacing between adjacent File Explorer list rows,
// icon grid cards, or toolbar buttons) inside `container` so hovering smoothly across sibling
// boundaries never flashes outward to the entire enclosing list/container window.
// Strictly requires sibling items on OPPOSITE sides of `pt` within `maxSeamGapPx`, so moving into
// genuine open whitespace (e.g., below the last file row) still highlights `container` cleanly.
[[nodiscard]] std::optional<PhysicalRect> findBridgedSiblingInSeam(
    const std::vector<PhysicalRect>& windowSubs,
    const PhysicalRect& container,
    PhysicalPoint pt,
    int maxSeamGapPx,
    const std::optional<PhysicalRect>& previousHover) noexcept {
    if (windowSubs.empty() || container.isEmpty() || maxSeamGapPx <= 0) {
        return std::nullopt;
    }

    const long long containerArea = container.area();

    struct AxisNeighbor {
        bool found = false;
        int dist = 0;
        long long area = 0;
        PhysicalRect rect;
    };

    const auto updateAxisNeighbor = [](AxisNeighbor& best, int dist, const PhysicalRect& rect) noexcept {
        const long long area = rect.area();
        if (!best.found || dist < best.dist || (dist == best.dist && area < best.area)) {
            best.found = true;
            best.dist = dist;
            best.area = area;
            best.rect = rect;
        }
    };

    AxisNeighbor bestAbove;
    AxisNeighbor bestBelow;
    AxisNeighbor bestLeft;
    AxisNeighbor bestRight;

    // Track 2D grid '+' corner junctions (e.g., Explorer Icons/Tiles view diagonal sweeps).
    bool hasTopLeft = false;
    bool hasTopRight = false;
    bool hasBottomLeft = false;
    bool hasBottomRight = false;
    int minCornerLeftDx = std::numeric_limits<int>::max();
    int minCornerRightDx = std::numeric_limits<int>::max();
    int minCornerTopDy = std::numeric_limits<int>::max();
    int minCornerBottomDy = std::numeric_limits<int>::max();
    bool foundCorner = false;
    long long bestCornerDistSq = 0;
    long long bestCornerArea = 0;
    bool bestCornerMatchesPrev = false;
    PhysicalRect bestCornerRect;

    for (const PhysicalRect& sub : windowSubs) {
        const long long subArea = sub.area();
        if (subArea <= 0 || subArea >= containerArea) {
            continue;
        }
        if (sub.contains(pt)) {
            continue;
        }
        // Only consider children belonging to `container` (at least half enclosed, allowing minor
        // 1-2 px overhang on partially-scrolled viewport rows while blocking cross-pane bridging).
        if (sub.intersected(container).area() * 2 < subArea) {
            continue;
        }

        const bool inX = (pt.x >= sub.left() && pt.x < sub.right());
        const bool inY = (pt.y >= sub.top() && pt.y < sub.bottom());

        if (inX) {
            if (sub.bottom() <= pt.y) {
                const int dist = pt.y - sub.bottom() + 1;
                if (dist <= maxSeamGapPx) {
                    updateAxisNeighbor(bestAbove, dist, sub);
                }
            } else if (sub.top() > pt.y) {
                const int dist = sub.top() - pt.y;
                if (dist <= maxSeamGapPx) {
                    updateAxisNeighbor(bestBelow, dist, sub);
                }
            }
        } else if (inY) {
            if (sub.right() <= pt.x) {
                const int dist = pt.x - sub.right() + 1;
                if (dist <= maxSeamGapPx) {
                    updateAxisNeighbor(bestLeft, dist, sub);
                }
            } else if (sub.left() > pt.x) {
                const int dist = sub.left() - pt.x;
                if (dist <= maxSeamGapPx) {
                    updateAxisNeighbor(bestRight, dist, sub);
                }
            }
        } else {
            const int dx = (pt.x < sub.left()) ? (sub.left() - pt.x) : (pt.x - sub.right() + 1);
            const int dy = (pt.y < sub.top()) ? (sub.top() - pt.y) : (pt.y - sub.bottom() + 1);
            if (dx <= maxSeamGapPx && dy <= maxSeamGapPx) {
                const bool isLeft = (sub.right() <= pt.x);
                const bool isTop = (sub.bottom() <= pt.y);
                if (isTop && isLeft) {
                    hasTopLeft = true;
                } else if (isTop && !isLeft) {
                    hasTopRight = true;
                } else if (!isTop && isLeft) {
                    hasBottomLeft = true;
                } else {
                    hasBottomRight = true;
                }

                if (isLeft) {
                    minCornerLeftDx = std::min(minCornerLeftDx, dx);
                } else {
                    minCornerRightDx = std::min(minCornerRightDx, dx);
                }
                if (isTop) {
                    minCornerTopDy = std::min(minCornerTopDy, dy);
                } else {
                    minCornerBottomDy = std::min(minCornerBottomDy, dy);
                }

                const long long distSq =
                    static_cast<long long>(dx) * dx + static_cast<long long>(dy) * dy;
                const bool matchesPrev = previousHover.has_value() && (*previousHover == sub);
                if (!foundCorner ||
                    distSq < bestCornerDistSq ||
                    (distSq == bestCornerDistSq && matchesPrev && !bestCornerMatchesPrev) ||
                    (distSq == bestCornerDistSq && matchesPrev == bestCornerMatchesPrev &&
                     subArea < bestCornerArea)) {
                    foundCorner = true;
                    bestCornerDistSq = distSq;
                    bestCornerArea = subArea;
                    bestCornerMatchesPrev = matchesPrev;
                    bestCornerRect = sub;
                }
            }
        }
    }

    struct BridgeChoice {
        bool valid = false;
        int totalGap = 0;
        int chosenDist = 0;
        PhysicalRect rect;
    };

    const auto chooseFromPair = [&](const AxisNeighbor& a, const AxisNeighbor& b) noexcept -> BridgeChoice {
        if (!a.found || !b.found) {
            return {};
        }
        // Symmetric half-open gap width: e.g., a=[200,228), b=[232,260), pt=229 ->
        // a.dist = 2, b.dist = 3 -> totalGap = 2 + 3 - 1 = 4 px.
        const int totalGap = a.dist + b.dist - 1;
        if (totalGap > maxSeamGapPx) {
            return {};
        }

        const AxisNeighbor* winner = &a;
        if (b.dist < a.dist) {
            winner = &b;
        } else if (b.dist == a.dist) {
            // Exact center of an odd-pixel gap: prefer previously hovered sibling for zero jitter.
            if (previousHover.has_value() && *previousHover == b.rect) {
                winner = &b;
            } else if (previousHover.has_value() && *previousHover == a.rect) {
                winner = &a;
            } else if (b.area < a.area) {
                winner = &b;
            }
        }
        return BridgeChoice{
            .valid = true,
            .totalGap = totalGap,
            .chosenDist = winner->dist,
            .rect = winner->rect,
        };
    };

    const BridgeChoice vertical = chooseFromPair(bestAbove, bestBelow);
    const BridgeChoice horizontal = chooseFromPair(bestLeft, bestRight);

    if (vertical.valid && horizontal.valid) {
        if (horizontal.chosenDist < vertical.chosenDist) {
            return horizontal.rect;
        }
        if (vertical.chosenDist < horizontal.chosenDist) {
            return vertical.rect;
        }
        return (horizontal.totalGap < vertical.totalGap) ? horizontal.rect : vertical.rect;
    }
    if (vertical.valid) {
        return vertical.rect;
    }
    if (horizontal.valid) {
        return horizontal.rect;
    }

    // 2D grid '+' corner junction: requires diagonally opposing siblings AND total X/Y gaps
    // both within `maxSeamGapPx`.
    if (foundCorner &&
        ((hasTopLeft && hasBottomRight) || (hasTopRight && hasBottomLeft)) &&
        minCornerLeftDx <= maxSeamGapPx && minCornerRightDx <= maxSeamGapPx &&
        minCornerTopDy <= maxSeamGapPx && minCornerBottomDy <= maxSeamGapPx &&
        (minCornerLeftDx + minCornerRightDx - 1) <= maxSeamGapPx &&
        (minCornerTopDy + minCornerBottomDy - 1) <= maxSeamGapPx) {
        return bestCornerRect;
    }

    return std::nullopt;
}

} // namespace

void CaptureSession::clearHoverState() noexcept {
    retryHover_.reset();
    hoveredWindowRect_.reset();
    hoveredTopLevelWindow_.reset();
    hoverHierarchyStack_.clear();
    hoverHierarchyIndex_ = 0;
}

bool CaptureSession::beginCapture() noexcept {
    if (state_ != CaptureState::Idle) {
        return false;
    }
    monitors_.clear();
    windowCandidates_.clear();
    subElementsByWindow_.clear();
    virtualBounds_ = {};
    selection_ = {};
    clearHoverState();
    windowHoverEnabled_ = true;
    pendingClickWindow_.reset();
    dragMode_ = DragMode::None;
    activeHandle_ = ResizeHandle::None;
    state_ = CaptureState::Capturing;
    return true;
}

bool CaptureSession::onMonitorsCaptured(std::vector<MonitorDescriptor> monitors) {
    if (state_ != CaptureState::Capturing || monitors.empty()) {
        finishSession();
        return false;
    }

    monitors_ = std::move(monitors);
    virtualBounds_ = {};
    for (const auto& mon : monitors_) {
        virtualBounds_ = virtualBounds_.united(mon.physicalBounds);
    }

    if (virtualBounds_.isEmpty()) {
        finishSession();
        return false;
    }

    selection_ = {};
    clearHoverState();
    pendingClickWindow_.reset();
    dragMode_ = DragMode::None;
    activeHandle_ = ResizeHandle::None;
    state_ = CaptureState::Selecting;
    return true;
}

void CaptureSession::setWindowCandidates(std::vector<WindowCandidate> candidates) {
    windowCandidates_.clear();
    windowCandidates_.reserve(candidates.size());
    for (const WindowCandidate& candidate : candidates) {
        if (!candidate.bounds.isEmpty()) {
            windowCandidates_.push_back(candidate);
        }
    }
    subElementsByWindow_.clear();
    clearHoverState();
    pendingClickWindow_.reset();
}

void CaptureSession::setSubElementsForWindow(std::uintptr_t nativeHandle,
                                             std::vector<PhysicalRect> rects) {
    if (nativeHandle == 0) {
        return;
    }

    std::vector<PhysicalRect> cleaned;
    cleaned.reserve(rects.size());
    for (const PhysicalRect& rect : rects) {
        if (!rect.isEmpty()) {
            cleaned.push_back(rect);
        }
    }
    sortAndDeduplicateRectsByArea(cleaned);
    auto& cache = subElementsByWindow_[nativeHandle];
    cache = {};
    cache.retained = std::move(cleaned);
    cache.probes = 1;
    if (retryHover_ && retryHover_->nativeHandle == nativeHandle) {
        retryHover_.reset();
    }

    // If fresh async sub-elements just arrived for the currently hovered window, reset the
    // cached hierarchy stack so the next updateHoverWindow() cleanly picks index 0.
    if (hoveredTopLevelWindow_.has_value() && hoveredTopLevelWindow_->nativeHandle == nativeHandle) {
        hoverHierarchyStack_.clear();
        hoverHierarchyIndex_ = 0;
    }
}

void CaptureSession::mergeSubElementsForWindow(std::uintptr_t nativeHandle,
                                               std::vector<PhysicalRect> rects,
                                               std::vector<PhysicalRect> resolvedRects) {
    mergeSubElementScan(nativeHandle, {}, {.subRects = std::move(rects),
                                           .resolvedRects = std::move(resolvedRects)});
}

bool CaptureSession::sameRetryHover(std::uintptr_t nativeHandle, PhysicalPoint pt) const noexcept {
    if (!retryHover_ || retryHover_->nativeHandle != nativeHandle) {
        return false;
    }
    const auto anchor = retryHover_->anchor;
    if (anchor == pt) {
        return true;
    }
    constexpr int kRearmDistancePx = 8;
    const auto dx = static_cast<long long>(pt.x) - anchor.x;
    const auto dy = static_cast<long long>(pt.y) - anchor.y;
    // Compare both points against the same geometry. A newly discovered
    // descendant at a stationary pointer must never restart the retry budget.
    return std::abs(dx) < kRearmDistancePx && std::abs(dy) < kRearmDistancePx &&
           dx * dx + dy * dy < kRearmDistancePx * kRearmDistancePx &&
           subElementProbeTargetRect(nativeHandle, anchor) == subElementProbeTargetRect(nativeHandle, pt);
}

void CaptureSession::mergeSubElementScan(std::uintptr_t nativeHandle,
                                         PhysicalPoint probePoint,
                                         SubElementScanResult result) {
    if (nativeHandle == 0) {
        return;
    }

    auto& cache = subElementsByWindow_[nativeHandle];
    if (cache.unavailable || cache.probes >= kMaxSubElementProbesPerWindow) {
        return;
    }
    ++cache.probes;
    const auto mergeRects = [](std::vector<PhysicalRect>& into,
                               const std::vector<PhysicalRect>& incoming) {
        if (incoming.empty()) {
            return;
        }
        std::copy_if(incoming.begin(), incoming.end(), std::back_inserter(into),
                     [](const PhysicalRect& rect) { return !rect.isEmpty(); });
        sortAndDeduplicateRectsByArea(into);
    };

    if (result.status == SubElementScanStatus::Incomplete) {
        if (sameRetryHover(nativeHandle, probePoint)) {
            retryHover_->paused = true;
        } else {
            retryHover_ = RetryHover{nativeHandle, probePoint, false};
        }
        // Never subtract partial rectangles from the retained set. Equal bounds
        // can describe a prior complete hit, a wrapper and a pending descendant.
        mergeRects(cache.retained, result.observedLeaves);
        cache.preview.clear();
        if (!retryHover_->paused && cache.probes < kMaxSubElementProbesPerWindow) {
            cache.preview = cache.retained;
            mergeRects(cache.preview, result.subRects);
        }
        return;
    }

    if (retryHover_ && retryHover_->nativeHandle == nativeHandle) {
        retryHover_.reset();
    }
    cache.preview.clear();
    if (result.status == SubElementScanStatus::Unavailable) {
        cache.unavailable = true;
        cache.retained.clear();
        cache.resolved.clear();
        return;
    }
    mergeRects(cache.retained, result.subRects);
    mergeRects(cache.resolved, result.resolvedRects);
    // updateHoverWindow compares the actual hit stack, preserving Tab on no-op merges.
}

bool CaptureSession::hasSubElementsForWindow(std::uintptr_t nativeHandle) const noexcept {
    return nativeHandle != 0 && subElementsByWindow_.find(nativeHandle) != subElementsByWindow_.end();
}

PhysicalRect CaptureSession::subElementProbeTargetRect(std::uintptr_t nativeHandle,
                                                       PhysicalPoint pt) const noexcept {
    if (nativeHandle == 0) {
        return {};
    }

    PhysicalRect topBounds{};
    for (const WindowCandidate& candidate : windowCandidates_) {
        if (candidate.nativeHandle == nativeHandle) {
            topBounds = candidate.bounds;
            break;
        }
    }
    if (topBounds.isEmpty() || !topBounds.contains(pt)) {
        return {};
    }

    if (const auto it = subElementsByWindow_.find(nativeHandle); it != subElementsByWindow_.end()) {
        // subElementsByWindow_ is sorted ascending by area; first match is the smallest container.
        for (const PhysicalRect& sub : it->second.visible()) {
            if (sub != topBounds && sub.contains(pt)) {
                return sub;
            }
        }
    }
    return topBounds;
}

bool CaptureSession::needsSubElementProbe(std::uintptr_t nativeHandle,
                                          PhysicalPoint pt) const noexcept {
    if (nativeHandle == 0) {
        return false;
    }

    const PhysicalRect target = subElementProbeTargetRect(nativeHandle, pt);
    if (target.isEmpty()) {
        return false;
    }

    const auto it = subElementsByWindow_.find(nativeHandle);
    if (it == subElementsByWindow_.end()) {
        return true;
    }

    const auto& cache = it->second;
    if (cache.unavailable || cache.probes >= kMaxSubElementProbesPerWindow ||
        (retryHover_ && retryHover_->paused && sameRetryHover(nativeHandle, pt))) {
        return false;
    }
    return std::find(cache.resolved.begin(), cache.resolved.end(), target) == cache.resolved.end();
}

void CaptureSession::setWindowHoverEnabled(bool enabled) noexcept {
    windowHoverEnabled_ = enabled;
    if (!windowHoverEnabled_) {
        clearHoverState();
        pendingClickWindow_.reset();
    }
}

bool CaptureSession::updateHoverWindow(PhysicalPoint pt) {
    if (state_ != CaptureState::Selecting || dragMode_ != DragMode::None) {
        return false;
    }

    if (!windowHoverEnabled_) {
        if (hoveredWindowRect_.has_value() || hoveredTopLevelWindow_.has_value() ||
            !hoverHierarchyStack_.empty()) {
            clearHoverState();
            return true;
        }
        return false;
    }

    std::optional<WindowCandidate> topWindow;
    for (const WindowCandidate& candidate : windowCandidates_) {
        if (candidate.bounds.contains(pt)) {
            topWindow = candidate;
            break;
        }
    }

    // Bare desktop fallback: highlight the containing monitor's physical bounds.
    if (!topWindow.has_value()) {
        if (const MonitorDescriptor* mon = monitorAt(pt);
            mon != nullptr && !mon->physicalBounds.isEmpty()) {
            topWindow = WindowCandidate{
                .nativeHandle = 0,
                .bounds = mon->physicalBounds,
            };
        }
    }

    if (!topWindow.has_value()) {
        const bool hadHover = hoveredWindowRect_.has_value();
        clearHoverState();
        return hadHover;
    }

    if (retryHover_ && !sameRetryHover(topWindow->nativeHandle, pt)) {
        retryHover_.reset();
    }
    std::vector<PhysicalRect> nextStack;
    const std::vector<PhysicalRect>* windowSubs = nullptr;
    if (topWindow->nativeHandle != 0) {
        if (const auto it = subElementsByWindow_.find(topWindow->nativeHandle);
            it != subElementsByWindow_.end()) {
            windowSubs = &it->second.visible();
            // Strict Z-order isolation: inspect ONLY sub-elements belonging to topWindow.
            for (const PhysicalRect& sub : *windowSubs) {
                if (sub != topWindow->bounds && sub.contains(pt)) {
                    nextStack.push_back(sub);
                }
            }
        }
    }
    nextStack.push_back(topWindow->bounds);
    sortAndDeduplicateRectsByArea(nextStack);

    // Bridge narrow inter-item gaps (e.g., between File Explorer list rows or grid icons) inside
    // the smallest containing element so smooth pointer sweeps never flash outward to the full
    // list container.
    if (windowSubs != nullptr && !windowSubs->empty() && !nextStack.empty()) {
        const MonitorDescriptor* mon = monitorAt(pt);
        const double dpr = (mon != nullptr && mon->devicePixelRatio > 0.0)
            ? mon->devicePixelRatio
            : 1.0;
        const int maxSeamGapPx = std::max(16, static_cast<int>(std::lround(16.0 * dpr)));
        const PhysicalRect container = nextStack.front();
        if (const auto bridged = findBridgedSiblingInSeam(
                *windowSubs, container, pt, maxSeamGapPx, hoveredWindowRect_)) {
            const long long bridgedArea = bridged->area();
            const long long containerArea = container.area();
            nextStack.push_back(*bridged);
            // Preserve any intermediate enclosing wrapper strictly between `bridged` and
            // `container` so Tab hierarchy cycling remains complete.
            for (const PhysicalRect& sub : *windowSubs) {
                const long long subArea = sub.area();
                if (sub != topWindow->bounds && subArea > bridgedArea && subArea < containerArea &&
                    rectContainsRect(sub, *bridged)) {
                    nextStack.push_back(sub);
                }
            }
            sortAndDeduplicateRectsByArea(nextStack);
        }
    }

    const bool sameWindow = hoveredTopLevelWindow_ == topWindow;
    const bool sameStack = sameWindow && (nextStack == hoverHierarchyStack_);
    hoveredTopLevelWindow_ = topWindow;
    if (!sameStack) {
        hoverHierarchyStack_ = std::move(nextStack);
        hoverHierarchyIndex_ = 0;
    } else if (hoverHierarchyIndex_ >= hoverHierarchyStack_.size()) {
        hoverHierarchyIndex_ = 0;
    }

    const std::optional<PhysicalRect> nextRect =
        hoverHierarchyStack_.empty()
            ? std::nullopt
            : std::optional<PhysicalRect>{hoverHierarchyStack_[hoverHierarchyIndex_]};

    if (hoveredWindowRect_ == nextRect) {
        return false;
    }

    hoveredWindowRect_ = nextRect;
    return true;
}

bool CaptureSession::cycleHoverHierarchy() noexcept {
    if (state_ != CaptureState::Selecting || dragMode_ != DragMode::None ||
        !windowHoverEnabled_ || hoverHierarchyStack_.size() <= 1) {
        return false;
    }

    hoverHierarchyIndex_ = (hoverHierarchyIndex_ + 1) % hoverHierarchyStack_.size();
    const PhysicalRect next = hoverHierarchyStack_[hoverHierarchyIndex_];
    if (hoveredWindowRect_ == next) {
        return false;
    }
    hoveredWindowRect_ = next;
    return true;
}

void CaptureSession::restoreSelection(PhysicalRect selection) noexcept {
    if (state_ != CaptureState::Selecting && state_ != CaptureState::Adjusting) {
        return;
    }

    dragMode_ = DragMode::None;
    activeHandle_ = ResizeHandle::None;
    clearHoverState();
    pendingClickWindow_.reset();

    const PhysicalRect clamped =
        virtualBounds_.isEmpty() ? selection : selection.intersected(virtualBounds_);
    if (clamped.isEmpty()) {
        selection_ = {};
        state_ = CaptureState::Selecting;
    } else {
        selection_ = clamped;
        state_ = CaptureState::Adjusting;
    }
}

void CaptureSession::clearSelection() noexcept {
    if (state_ == CaptureState::Adjusting || state_ == CaptureState::Selecting) {
        selection_ = {};
        clearHoverState();
        pendingClickWindow_.reset();
        dragMode_ = DragMode::None;
        activeHandle_ = ResizeHandle::None;
        state_ = CaptureState::Selecting;
    }
}

bool CaptureSession::beginCommit() noexcept {
    if (state_ != CaptureState::Adjusting || selection_.isEmpty()) {
        return false;
    }
    dragMode_ = DragMode::None;
    activeHandle_ = ResizeHandle::None;
    clearHoverState();
    pendingClickWindow_.reset();
    state_ = CaptureState::Committing;
    return true;
}

void CaptureSession::finishSession() noexcept {
    state_ = CaptureState::Idle;
    monitors_.clear();
    monitors_.shrink_to_fit();
    windowCandidates_.clear();
    windowCandidates_.shrink_to_fit();
    decltype(subElementsByWindow_){}.swap(subElementsByWindow_);
    virtualBounds_ = {};
    selection_ = {};
    clearHoverState();
    hoverHierarchyStack_.shrink_to_fit();
    windowHoverEnabled_ = true;
    pendingClickWindow_.reset();
    dragMode_ = DragMode::None;
    activeHandle_ = ResizeHandle::None;
}

PhysicalPoint CaptureSession::clampPoint(PhysicalPoint pt) const noexcept {
    if (virtualBounds_.isEmpty()) {
        return pt;
    }
    return {
        std::clamp(pt.x, virtualBounds_.left(), virtualBounds_.right()),
        std::clamp(pt.y, virtualBounds_.top(), virtualBounds_.bottom()),
    };
}

PhysicalPoint CaptureSession::handleCenter(ResizeHandle handle) const noexcept {
    const int left = selection_.left();
    const int right = selection_.right();
    const int top = selection_.top();
    const int bottom = selection_.bottom();
    const int midX = left + selection_.width / 2;
    const int midY = top + selection_.height / 2;

    switch (handle) {
    case ResizeHandle::TopLeft:
        return {left, top};
    case ResizeHandle::Top:
        return {midX, top};
    case ResizeHandle::TopRight:
        return {right, top};
    case ResizeHandle::Left:
        return {left, midY};
    case ResizeHandle::Right:
        return {right, midY};
    case ResizeHandle::BottomLeft:
        return {left, bottom};
    case ResizeHandle::Bottom:
        return {midX, bottom};
    case ResizeHandle::BottomRight:
        return {right, bottom};
    case ResizeHandle::MoveBody:
    case ResizeHandle::None:
        return {midX, midY};
    }
    return {midX, midY};
}

ResizeHandle CaptureSession::hitTest(PhysicalPoint pt, int handleRadiusPx) const noexcept {
    if (state_ != CaptureState::Adjusting || selection_.isEmpty()) {
        return ResizeHandle::None;
    }

    const int radius = std::max(1, handleRadiusPx);
    constexpr std::array<ResizeHandle, 8> kHandles = {
        ResizeHandle::TopLeft,
        ResizeHandle::TopRight,
        ResizeHandle::BottomLeft,
        ResizeHandle::BottomRight,
        ResizeHandle::Top,
        ResizeHandle::Bottom,
        ResizeHandle::Left,
        ResizeHandle::Right,
    };

    for (const ResizeHandle handle : kHandles) {
        const PhysicalPoint center = handleCenter(handle);
        if (std::abs(pt.x - center.x) <= radius && std::abs(pt.y - center.y) <= radius) {
            return handle;
        }
    }

    if (selection_.contains(pt)) {
        return ResizeHandle::MoveBody;
    }

    return ResizeHandle::None;
}

void CaptureSession::beginDrag(PhysicalPoint pt,
                               int handleRadiusPx,
                               int clickDragThresholdPx) noexcept {
    if (state_ != CaptureState::Selecting && state_ != CaptureState::Adjusting) {
        return;
    }

    const PhysicalPoint clamped = clampPoint(pt);

    if (state_ == CaptureState::Adjusting && !selection_.isEmpty()) {
        const ResizeHandle hit = hitTest(clamped, handleRadiusPx);
        if (hit == ResizeHandle::MoveBody) {
            dragMode_ = DragMode::Move;
            activeHandle_ = hit;
            dragOrigin_ = clamped;
            dragInitialSelection_ = selection_;
            pendingClickWindow_.reset();
            return;
        }
        if (hit != ResizeHandle::None) {
            dragMode_ = DragMode::Resize;
            activeHandle_ = hit;
            dragOrigin_ = clamped;
            dragInitialSelection_ = selection_;
            pendingClickWindow_.reset();
            return;
        }
    }

    // Snipaste-style click-vs-drag disambiguation when a hovered window is active in Selecting.
    if (state_ == CaptureState::Selecting && hoveredWindowRect_.has_value() &&
        !hoveredWindowRect_->isEmpty()) {
        dragMode_ = DragMode::PendingWindowClick;
        activeHandle_ = ResizeHandle::None;
        dragOrigin_ = clamped;
        dragInitialSelection_ = {};
        selection_ = {};
        pendingClickWindow_ = hoveredWindowRect_;
        clickDragThresholdPx_ = std::max(1, clickDragThresholdPx);
        return;
    }

    // Start a fresh freeform selection drag.
    dragMode_ = DragMode::CreateNew;
    activeHandle_ = ResizeHandle::None;
    dragOrigin_ = clamped;
    dragInitialSelection_ = {};
    selection_ = {};
    clearHoverState();
    pendingClickWindow_.reset();
    state_ = CaptureState::Selecting;
}

void CaptureSession::updateDrag(PhysicalPoint pt) noexcept {
    if (dragMode_ == DragMode::None) {
        return;
    }

    const PhysicalPoint clamped = clampPoint(pt);

    if (dragMode_ == DragMode::PendingWindowClick) {
        // Safeguard 3: 64-bit threshold math prevents signed-int overflow across wide desktops.
        const std::int64_t dx =
            static_cast<std::int64_t>(clamped.x) - static_cast<std::int64_t>(dragOrigin_.x);
        const std::int64_t dy =
            static_cast<std::int64_t>(clamped.y) - static_cast<std::int64_t>(dragOrigin_.y);
        const std::int64_t threshold = static_cast<std::int64_t>(clickDragThresholdPx_);
        if (dx * dx + dy * dy < threshold * threshold) {
            return;
        }

        // Drag threshold exceeded: smoothly override window suggestion with freeform drag-create.
        dragMode_ = DragMode::CreateNew;
        pendingClickWindow_.reset();
        clearHoverState();
        selection_ = PhysicalRect::fromPoints(dragOrigin_, clamped);
        return;
    }

    if (dragMode_ == DragMode::CreateNew) {
        selection_ = PhysicalRect::fromPoints(dragOrigin_, clamped);
        return;
    }

    if (dragMode_ == DragMode::Move) {
        const int dx = clamped.x - dragOrigin_.x;
        const int dy = clamped.y - dragOrigin_.y;

        const int minX = virtualBounds_.left();
        const int maxX = std::max(minX, virtualBounds_.right() - dragInitialSelection_.width);
        const int minY = virtualBounds_.top();
        const int maxY = std::max(minY, virtualBounds_.bottom() - dragInitialSelection_.height);

        const int newX = std::clamp(dragInitialSelection_.x + dx, minX, maxX);
        const int newY = std::clamp(dragInitialSelection_.y + dy, minY, maxY);
        selection_ = {newX, newY, dragInitialSelection_.width, dragInitialSelection_.height};
        return;
    }

    if (dragMode_ == DragMode::Resize) {
        int left = dragInitialSelection_.left();
        int top = dragInitialSelection_.top();
        int right = dragInitialSelection_.right();
        int bottom = dragInitialSelection_.bottom();

        switch (activeHandle_) {
        case ResizeHandle::TopLeft:
            left = clamped.x;
            top = clamped.y;
            break;
        case ResizeHandle::Top:
            top = clamped.y;
            break;
        case ResizeHandle::TopRight:
            right = clamped.x;
            top = clamped.y;
            break;
        case ResizeHandle::Left:
            left = clamped.x;
            break;
        case ResizeHandle::Right:
            right = clamped.x;
            break;
        case ResizeHandle::BottomLeft:
            left = clamped.x;
            bottom = clamped.y;
            break;
        case ResizeHandle::Bottom:
            bottom = clamped.y;
            break;
        case ResizeHandle::BottomRight:
            right = clamped.x;
            bottom = clamped.y;
            break;
        case ResizeHandle::MoveBody:
        case ResizeHandle::None:
            break;
        }

        // Normalize cleanly when dragged past the opposite edge.
        if (left > right) {
            std::swap(left, right);
        }
        if (top > bottom) {
            std::swap(top, bottom);
        }

        left = std::clamp(left, virtualBounds_.left(), virtualBounds_.right());
        right = std::clamp(right, virtualBounds_.left(), virtualBounds_.right());
        top = std::clamp(top, virtualBounds_.top(), virtualBounds_.bottom());
        bottom = std::clamp(bottom, virtualBounds_.top(), virtualBounds_.bottom());

        selection_ = {left, top, right - left, bottom - top};
    }
}

void CaptureSession::endDrag() noexcept {
    if (dragMode_ == DragMode::None) {
        return;
    }

    if (dragMode_ == DragMode::PendingWindowClick) {
        dragMode_ = DragMode::None;
        activeHandle_ = ResizeHandle::None;
        if (pendingClickWindow_.has_value() && !pendingClickWindow_->isEmpty()) {
            selection_ = *pendingClickWindow_;
            pendingClickWindow_.reset();
            clearHoverState();
            state_ = CaptureState::Adjusting;
        } else {
            selection_ = {};
            pendingClickWindow_.reset();
            state_ = CaptureState::Selecting;
        }
        return;
    }

    dragMode_ = DragMode::None;
    activeHandle_ = ResizeHandle::None;
    pendingClickWindow_.reset();

    if (selection_.isEmpty()) {
        selection_ = {};
        state_ = CaptureState::Selecting;
    } else {
        state_ = CaptureState::Adjusting;
    }
}

void CaptureSession::cancelDrag() noexcept {
    if (dragMode_ == DragMode::None) {
        return;
    }

    if (dragMode_ == DragMode::Move || dragMode_ == DragMode::Resize) {
        selection_ = dragInitialSelection_;
        dragMode_ = DragMode::None;
        activeHandle_ = ResizeHandle::None;
        pendingClickWindow_.reset();
        state_ = selection_.isEmpty() ? CaptureState::Selecting : CaptureState::Adjusting;
        return;
    }

    // Cancel PendingWindowClick or CreateNew cleanly back to Selecting while preserving candidates.
    dragMode_ = DragMode::None;
    activeHandle_ = ResizeHandle::None;
    pendingClickWindow_.reset();
    clearHoverState();
    selection_ = {};
    state_ = CaptureState::Selecting;
}

const MonitorDescriptor* CaptureSession::monitorAt(PhysicalPoint pt) const noexcept {
    for (const auto& mon : monitors_) {
        if (mon.physicalBounds.contains(pt)) {
            return &mon;
        }
    }
    return nullptr;
}

const MonitorDescriptor* CaptureSession::monitorForRect(PhysicalRect rect) const noexcept {
    if (monitors_.empty()) {
        return nullptr;
    }

    if (!rect.isEmpty()) {
        const MonitorDescriptor* best = nullptr;
        long long bestArea = 0;
        for (const auto& mon : monitors_) {
            const long long overlap = mon.physicalBounds.intersected(rect).area();
            if (overlap > bestArea) {
                bestArea = overlap;
                best = &mon;
            }
        }
        if (best != nullptr) {
            return best;
        }

        // Fallback to point near bottom-right corner if rect was zero-area or edge-only.
        if (const auto* cornerMon = monitorAt({rect.right() - 1, rect.bottom() - 1})) {
            return cornerMon;
        }
    }

    for (const auto& mon : monitors_) {
        if (mon.isPrimary) {
            return &mon;
        }
    }
    return &monitors_.front();
}

} // namespace aidiediepaste::core
