#pragma once

#include "platform/IScreenCapturer.h"

namespace aidiediepaste::platform {

// Primary M2 capture backend using per-monitor Win32 GDI BitBlt + CreateDIBSection.
// Zero idle GPU/COM overhead, reliable across hybrid-GPU laptops, mixed-DPI desktops, and RDP.
class GdiScreenCapturer final : public IScreenCapturer {
public:
    GdiScreenCapturer() = default;
    ~GdiScreenCapturer() override = default;

    [[nodiscard]] ScreenCaptureResult captureAllMonitors() override;
    [[nodiscard]] QImage capturePhysicalRect(core::PhysicalRect rect) override;
    [[nodiscard]] core::PhysicalPoint currentCursorPhysicalPos() const override;
};

} // namespace aidiediepaste::platform
