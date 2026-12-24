#pragma once

#include "platform/IScrollHelper.h"

namespace aidiediepaste::platform {

// Non-admin (asInvoker) Windows implementation of IScrollHelper backed by user32.lib + dwmapi.lib.
class WinScrollHelper final : public IScrollHelper {
public:
    WinScrollHelper() = default;
    ~WinScrollHelper() override = default;

    bool moveCursorPhysical(core::PhysicalPoint pt) override;
    [[nodiscard]] std::optional<core::PhysicalPoint> cursorPhysicalPosition() const override;
    bool sendMouseWheel(int wheelDelta) override;

    void applyClickThroughBorderStyles(std::uintptr_t nativeWinId) override;
    void applyNonActivatingHudStyles(std::uintptr_t nativeWinId) override;
    bool setWindowPhysicalRect(std::uintptr_t nativeWinId, core::PhysicalRect rect) override;
    [[nodiscard]] std::optional<core::PhysicalRect> windowPhysicalRect(
        std::uintptr_t nativeWinId) const override;
    bool setExcludedFromCapture(std::uintptr_t nativeWinId) override;
    bool disableWindowTransitions(std::uintptr_t nativeWinId) override;
    void flushDwmComposition() override;
    bool consumeEscapeKeyPressed() override;
};

} // namespace aidiediepaste::platform
