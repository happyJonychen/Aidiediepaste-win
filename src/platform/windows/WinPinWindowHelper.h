#pragma once

#include "platform/IPinWindowHelper.h"

namespace aidiediepaste::platform {

class WinPinWindowHelper final : public IPinWindowHelper {
public:
    WinPinWindowHelper() = default;
    ~WinPinWindowHelper() override = default;

    void applyPinWindowStyles(std::uintptr_t nativeWinId) override;

    [[nodiscard]] std::optional<core::PhysicalPoint> currentCursorPhysicalPos() const override;
    [[nodiscard]] std::optional<core::PhysicalRect> windowPhysicalRect(
        std::uintptr_t nativeWinId) const override;
    bool setWindowPhysicalRect(std::uintptr_t nativeWinId,
                               core::PhysicalRect rect,
                               bool ensureTopmost = false) override;

    [[nodiscard]] std::vector<core::MonitorDescriptor> enumerateMonitors() const override;
    [[nodiscard]] std::optional<core::MonitorDescriptor> monitorForWindow(
        std::uintptr_t nativeWinId) const override;

    [[nodiscard]] bool tryParseDpiChangedMessage(
        const void* nativeMsg,
        DpiChangedEvent& outEvent) const noexcept override;
};

} // namespace aidiediepaste::platform
