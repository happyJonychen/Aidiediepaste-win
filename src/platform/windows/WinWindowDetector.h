#pragma once

#include "platform/IWindowDetector.h"

namespace aidiediepaste::platform {

// Windows 10/11 top-level window detector using EnumWindows + DWMWA_EXTENDED_FRAME_BOUNDS.
// Called once at capture entry before overlays are shown; zero polling during mouseMoveEvent.
class WinWindowDetector final : public IWindowDetector {
public:
    [[nodiscard]] std::vector<core::WindowCandidate> snapshotVisibleWindows(
        std::span<const core::MonitorDescriptor> monitors) override;
};

} // namespace aidiediepaste::platform
