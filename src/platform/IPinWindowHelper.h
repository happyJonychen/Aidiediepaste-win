#pragma once

#include "core/capture/GeometryTypes.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace aidiediepaste::platform {

struct DpiChangedEvent {
    double newDpr = 1.0;
    core::PhysicalRect suggestedPhysicalRect;
};

// Abstract boundary for always-on-top pin window Win32 styling, physical-coordinate
// positioning, monitor queries, and WM_DPICHANGED parsing (keeps <windows.h> out of src/ui/).
class IPinWindowHelper {
public:
    virtual ~IPinWindowHelper() = default;

    // Ensures the native window stays always-on-top and hidden from taskbar & Alt+Tab.
    virtual void applyPinWindowStyles(std::uintptr_t nativeWinId) = 0;

    // Returns current cursor coordinates in virtual-desktop physical pixels (GetCursorPos).
    [[nodiscard]] virtual std::optional<core::PhysicalPoint> currentCursorPhysicalPos() const = 0;

    // Returns the native window's bounding rectangle in physical desktop pixels (GetWindowRect).
    [[nodiscard]] virtual std::optional<core::PhysicalRect> windowPhysicalRect(
        std::uintptr_t nativeWinId) const = 0;

    // Atomically positions and sizes the native window in exact physical desktop pixels.
    virtual bool setWindowPhysicalRect(std::uintptr_t nativeWinId,
                                       core::PhysicalRect rect,
                                       bool ensureTopmost = false) = 0;

    // Snapshots active physical monitors and matching logical DPI descriptors.
    [[nodiscard]] virtual std::vector<core::MonitorDescriptor> enumerateMonitors() const = 0;

    // Resolves the monitor descriptor currently owning the native window (MonitorFromWindow).
    [[nodiscard]] virtual std::optional<core::MonitorDescriptor> monitorForWindow(
        std::uintptr_t nativeWinId) const = 0;

    // Parses an opaque native platform message pointer for WM_DPICHANGED.
    [[nodiscard]] virtual bool tryParseDpiChangedMessage(
        const void* nativeMsg,
        DpiChangedEvent& outEvent) const noexcept = 0;
};

} // namespace aidiediepaste::platform
