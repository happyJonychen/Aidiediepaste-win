#pragma once

#include "core/capture/GeometryTypes.h"

#include <QImage>

#include <string>
#include <vector>

namespace aidiediepaste::platform {

struct CapturedMonitor {
    core::MonitorDescriptor descriptor;
    QImage image; // Native 32bpp BGRA (Format_RGB32) at exact physical monitor resolution
};

struct ScreenCaptureResult {
    bool ok = false;
    std::vector<CapturedMonitor> monitors;
    std::string errorMessage;
};

// Abstract boundary for Windows screen capture backends.
class IScreenCapturer {
public:
    virtual ~IScreenCapturer() = default;

    [[nodiscard]] virtual ScreenCaptureResult captureAllMonitors() = 0;
    [[nodiscard]] virtual QImage capturePhysicalRect(core::PhysicalRect rect) = 0;
    [[nodiscard]] virtual core::PhysicalPoint currentCursorPhysicalPos() const = 0;
};

} // namespace aidiediepaste::platform
