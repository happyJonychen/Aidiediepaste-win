#pragma once

#include "core/capture/GeometryTypes.h"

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
// All selection geometry is tracked in exact physical virtual-desktop pixels.
class CaptureSession {
public:
    [[nodiscard]] CaptureState state() const noexcept { return state_; }
    [[nodiscard]] bool isActive() const noexcept { return state_ != CaptureState::Idle; }
    [[nodiscard]] bool isDragging() const noexcept { return dragMode_ != DragMode::None; }
    [[nodiscard]] bool hasSelection() const noexcept { return !selection_.isEmpty(); }

    [[nodiscard]] const std::vector<MonitorDescriptor>& monitors() const noexcept {
        return monitors_;
    }
    [[nodiscard]] PhysicalRect virtualBounds() const noexcept { return virtualBounds_; }
    [[nodiscard]] PhysicalRect selection() const noexcept { return selection_; }

    // Transitions
    [[nodiscard]] bool beginCapture() noexcept;
    [[nodiscard]] bool onMonitorsCaptured(std::vector<MonitorDescriptor> monitors);
    void clearSelection() noexcept;
    [[nodiscard]] bool beginCommit() noexcept;
    void finishSession() noexcept;
    void cancel() noexcept { finishSession(); }

    // Hit testing and pointer drag operations (all in global physical pixels)
    [[nodiscard]] ResizeHandle hitTest(PhysicalPoint pt, int handleRadiusPx) const noexcept;
    void beginDrag(PhysicalPoint pt, int handleRadiusPx) noexcept;
    void updateDrag(PhysicalPoint pt) noexcept;
    void endDrag() noexcept;

    // Monitor lookup helpers
    [[nodiscard]] const MonitorDescriptor* monitorAt(PhysicalPoint pt) const noexcept;
    [[nodiscard]] const MonitorDescriptor* monitorForRect(PhysicalRect rect) const noexcept;

private:
    enum class DragMode {
        None,
        CreateNew,
        Move,
        Resize,
    };

    [[nodiscard]] PhysicalPoint clampPoint(PhysicalPoint pt) const noexcept;
    [[nodiscard]] PhysicalPoint handleCenter(ResizeHandle handle) const noexcept;

    CaptureState state_ = CaptureState::Idle;
    std::vector<MonitorDescriptor> monitors_;
    PhysicalRect virtualBounds_;
    PhysicalRect selection_;

    DragMode dragMode_ = DragMode::None;
    ResizeHandle activeHandle_ = ResizeHandle::None;
    PhysicalPoint dragOrigin_;
    PhysicalRect dragInitialSelection_;
};

} // namespace aidiediepaste::core
