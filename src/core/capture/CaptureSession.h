#pragma once

#include "core/capture/GeometryTypes.h"

#include <optional>
#include <vector>

namespace aidiediepaste::core {

enum class CaptureState {
    Idle,
    Capturing,
    Selecting,
    Adjusting,
    Committing,
};

enum class ResizeHandle {
    None,
    TopLeft,
    Top,
    TopRight,
    Left,
    Right,
    BottomLeft,
    Bottom,
    BottomRight,
    MoveBody,
};

// Pure domain state machine and multi-monitor selection coordinator.
// All selection and window-detection geometry is tracked in exact physical virtual-desktop pixels.
class CaptureSession {
public:
    static constexpr int kDefaultClickDragThresholdPx = 5;

    [[nodiscard]] CaptureState state() const noexcept { return state_; }
    [[nodiscard]] bool isActive() const noexcept { return state_ != CaptureState::Idle; }
    [[nodiscard]] bool isDragging() const noexcept { return dragMode_ != DragMode::None; }
    [[nodiscard]] bool isPendingWindowClick() const noexcept {
        return dragMode_ == DragMode::PendingWindowClick;
    }
    [[nodiscard]] bool hasSelection() const noexcept { return !selection_.isEmpty(); }

    [[nodiscard]] const std::vector<MonitorDescriptor>& monitors() const noexcept {
        return monitors_;
    }
    [[nodiscard]] const std::vector<PhysicalRect>& windowCandidates() const noexcept {
        return windowCandidates_;
    }
    [[nodiscard]] PhysicalRect virtualBounds() const noexcept { return virtualBounds_; }
    [[nodiscard]] PhysicalRect selection() const noexcept { return selection_; }
    [[nodiscard]] std::optional<PhysicalRect> hoveredWindowRect() const noexcept {
        return hoveredWindowRect_;
    }

    // Transitions
    [[nodiscard]] bool beginCapture() noexcept;
    [[nodiscard]] bool onMonitorsCaptured(std::vector<MonitorDescriptor> monitors);
    void setWindowCandidates(std::vector<PhysicalRect> candidates);
    bool updateHoverWindow(PhysicalPoint pt) noexcept;
    void clearSelection() noexcept;
    [[nodiscard]] bool beginCommit() noexcept;
    void finishSession() noexcept;
    void cancel() noexcept { finishSession(); }

    // Hit testing and pointer drag operations (all in global physical pixels)
    [[nodiscard]] ResizeHandle hitTest(PhysicalPoint pt, int handleRadiusPx) const noexcept;
    void beginDrag(PhysicalPoint pt,
                   int handleRadiusPx,
                   int clickDragThresholdPx = kDefaultClickDragThresholdPx) noexcept;
    void updateDrag(PhysicalPoint pt) noexcept;
    void endDrag() noexcept;
    void cancelDrag() noexcept;

    // Monitor lookup helpers
    [[nodiscard]] const MonitorDescriptor* monitorAt(PhysicalPoint pt) const noexcept;
    [[nodiscard]] const MonitorDescriptor* monitorForRect(PhysicalRect rect) const noexcept;

private:
    enum class DragMode {
        None,
        PendingWindowClick,
        CreateNew,
        Move,
        Resize,
    };

    [[nodiscard]] PhysicalPoint clampPoint(PhysicalPoint pt) const noexcept;
    [[nodiscard]] PhysicalPoint handleCenter(ResizeHandle handle) const noexcept;

    CaptureState state_ = CaptureState::Idle;
    std::vector<MonitorDescriptor> monitors_;
    std::vector<PhysicalRect> windowCandidates_;
    PhysicalRect virtualBounds_;
    PhysicalRect selection_;
    std::optional<PhysicalRect> hoveredWindowRect_;

    DragMode dragMode_ = DragMode::None;
    ResizeHandle activeHandle_ = ResizeHandle::None;
    PhysicalPoint dragOrigin_;
    PhysicalRect dragInitialSelection_;
    std::optional<PhysicalRect> pendingClickWindow_;
    int clickDragThresholdPx_ = kDefaultClickDragThresholdPx;
};

} // namespace aidiediepaste::core
