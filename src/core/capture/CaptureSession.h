#pragma once

#include "core/capture/GeometryTypes.h"
#include "core/capture/SubElementFilter.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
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
    [[nodiscard]] const std::vector<WindowCandidate>& windowCandidates() const noexcept {
        return windowCandidates_;
    }
    [[nodiscard]] PhysicalRect virtualBounds() const noexcept { return virtualBounds_; }
    [[nodiscard]] PhysicalRect selection() const noexcept { return selection_; }
    [[nodiscard]] std::optional<PhysicalRect> hoveredWindowRect() const noexcept {
        return hoveredWindowRect_;
    }
    [[nodiscard]] std::optional<WindowCandidate> hoveredTopLevelWindow() const noexcept {
        return hoveredTopLevelWindow_;
    }

    // Transitions
    [[nodiscard]] bool beginCapture() noexcept;
    [[nodiscard]] bool onMonitorsCaptured(std::vector<MonitorDescriptor> monitors);
    void setWindowCandidates(std::vector<WindowCandidate> candidates);
    void setSubElementsForWindow(std::uintptr_t nativeHandle, std::vector<PhysicalRect> rects);
    void mergeSubElementsForWindow(std::uintptr_t nativeHandle,
                                   std::vector<PhysicalRect> rects,
                                   std::vector<PhysicalRect> resolvedRects = {});
    void mergeSubElementScan(std::uintptr_t nativeHandle,
                             PhysicalPoint probePoint,
                             SubElementScanResult result);
    [[nodiscard]] bool hasSubElementsForWindow(std::uintptr_t nativeHandle) const noexcept;
    [[nodiscard]] bool needsSubElementProbe(std::uintptr_t nativeHandle,
                                            PhysicalPoint pt) const noexcept;
    [[nodiscard]] PhysicalRect subElementProbeTargetRect(std::uintptr_t nativeHandle,
                                                         PhysicalPoint pt) const noexcept;
    void setWindowHoverEnabled(bool enabled) noexcept;
    [[nodiscard]] bool isWindowHoverEnabled() const noexcept { return windowHoverEnabled_; }
    bool updateHoverWindow(PhysicalPoint pt);
    [[nodiscard]] bool cycleHoverHierarchy() noexcept;
    void restoreSelection(PhysicalRect selection) noexcept;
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
    void clearHoverState() noexcept;
    [[nodiscard]] bool sameRetryHover(std::uintptr_t nativeHandle, PhysicalPoint pt) const noexcept;

    struct WindowSubElements {
        // Retain complete discoveries and positive leaf hits independently of
        // the short-lived preview used while retrying an interrupted traversal.
        std::vector<PhysicalRect> retained;
        std::vector<PhysicalRect> preview;
        std::vector<PhysicalRect> resolved;
        int probes = 0;
        bool unavailable = false;

        [[nodiscard]] const std::vector<PhysicalRect>& visible() const noexcept {
            return preview.empty() ? retained : preview;
        }
    };

    struct RetryHover {
        std::uintptr_t nativeHandle;
        PhysicalPoint anchor;
        bool paused;
    };

    CaptureState state_ = CaptureState::Idle;
    std::vector<MonitorDescriptor> monitors_;
    std::vector<WindowCandidate> windowCandidates_;
    std::unordered_map<std::uintptr_t, WindowSubElements> subElementsByWindow_;
    std::optional<RetryHover> retryHover_;
    PhysicalRect virtualBounds_;
    PhysicalRect selection_;
    std::optional<PhysicalRect> hoveredWindowRect_;
    std::optional<WindowCandidate> hoveredTopLevelWindow_;
    std::vector<PhysicalRect> hoverHierarchyStack_;
    std::size_t hoverHierarchyIndex_ = 0;
    bool windowHoverEnabled_ = true;

    DragMode dragMode_ = DragMode::None;
    ResizeHandle activeHandle_ = ResizeHandle::None;
    PhysicalPoint dragOrigin_;
    PhysicalRect dragInitialSelection_;
    std::optional<PhysicalRect> pendingClickWindow_;
    int clickDragThresholdPx_ = kDefaultClickDragThresholdPx;
};

} // namespace aidiediepaste::core
