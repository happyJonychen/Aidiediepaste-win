#include "core/capture/CaptureSession.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace aidiediepaste::core {

bool CaptureSession::beginCapture() noexcept {
    if (state_ != CaptureState::Idle) {
        return false;
    }
    monitors_.clear();
    windowCandidates_.clear();
    virtualBounds_ = {};
    selection_ = {};
    hoveredWindowRect_.reset();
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
    hoveredWindowRect_.reset();
    pendingClickWindow_.reset();
    dragMode_ = DragMode::None;
    activeHandle_ = ResizeHandle::None;
    state_ = CaptureState::Selecting;
    return true;
}

void CaptureSession::setWindowCandidates(std::vector<PhysicalRect> candidates) {
    windowCandidates_.clear();
    windowCandidates_.reserve(candidates.size());
    for (const PhysicalRect& rect : candidates) {
        if (!rect.isEmpty()) {
            windowCandidates_.push_back(rect);
        }
    }
    hoveredWindowRect_.reset();
    pendingClickWindow_.reset();
}

bool CaptureSession::updateHoverWindow(PhysicalPoint pt) noexcept {
    if (state_ != CaptureState::Selecting || dragMode_ != DragMode::None) {
        return false;
    }

    std::optional<PhysicalRect> next;
    for (const PhysicalRect& rect : windowCandidates_) {
        if (rect.contains(pt)) {
            next = rect;
            break;
        }
    }

    // Bare desktop fallback: highlight the containing monitor's physical bounds.
    if (!next.has_value()) {
        if (const MonitorDescriptor* mon = monitorAt(pt);
            mon != nullptr && !mon->physicalBounds.isEmpty()) {
            next = mon->physicalBounds;
        }
    }

    if (hoveredWindowRect_ == next) {
        return false;
    }

    hoveredWindowRect_ = next;
    return true;
}

void CaptureSession::clearSelection() noexcept {
    if (state_ == CaptureState::Adjusting || state_ == CaptureState::Selecting) {
        selection_ = {};
        hoveredWindowRect_.reset();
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
    hoveredWindowRect_.reset();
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
    virtualBounds_ = {};
    selection_ = {};
    hoveredWindowRect_.reset();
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
    hoveredWindowRect_.reset();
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
        hoveredWindowRect_.reset();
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
            hoveredWindowRect_.reset();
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
    hoveredWindowRect_.reset();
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
