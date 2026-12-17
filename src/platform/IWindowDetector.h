#pragma once

#include "core/capture/GeometryTypes.h"

#include <span>
#include <vector>

namespace aidiediepaste::platform {

// Abstract boundary for snapshotting visible top-level window rectangles in Z-order
// (topmost first) in global physical desktop pixels.
class IWindowDetector {
public:
    virtual ~IWindowDetector() = default;

    [[nodiscard]] virtual std::vector<core::PhysicalRect> snapshotVisibleWindows(
        std::span<const core::MonitorDescriptor> monitors) = 0;
};

} // namespace aidiediepaste::platform
