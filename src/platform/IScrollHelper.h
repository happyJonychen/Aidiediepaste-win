#pragma once

#include "core/capture/GeometryTypes.h"

#include <cstdint>
#include <optional>

namespace aidiediepaste::platform {

enum class ScrollPostStatus {
    Posted,
    AccessDeniedUipi,
    NoTargetWindow,
};

// Abstract boundary for non-admin Windows scrolling capture input, window physical geometry,
// click-through external border styles, and display-capture exclusion (zero <windows.h> exposed).
class IScrollHelper {
public:
    virtual ~IScrollHelper() = default;

    // Posts WM_MOUSEWHEEL directly to the deepest non-own-process target window at physical
    // point `pt` without moving the user's mouse cursor or stealing focus.
    [[nodiscard]] virtual ScrollPostStatus postMouseWheelAtPhysicalPoint(
        core::PhysicalPoint pt,
        int wheelDelta,
        bool preferParent = false) = 0;

    virtual void applyClickThroughBorderStyles(std::uintptr_t nativeWinId) = 0;
    // Applies WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE (clickable without stealing focus).
    virtual void applyNonActivatingHudStyles(std::uintptr_t nativeWinId) = 0;
    virtual bool setWindowPhysicalRect(std::uintptr_t nativeWinId, core::PhysicalRect rect) = 0;
    [[nodiscard]] virtual std::optional<core::PhysicalRect> windowPhysicalRect(
        std::uintptr_t nativeWinId) const = 0;

    // Attempts SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE) on Windows 10 2004+ / Windows 11.
    // Returns false cleanly on older builds (e.g. Windows 10 1903/1909) so callers can fall back.
    virtual bool setExcludedFromCapture(std::uintptr_t nativeWinId) = 0;

    // Disables DWM window open/close/minimize transition animations
    // (DWMWA_TRANSITIONS_FORCEDISABLED) so hiding a dialog never leaves a fading ghost.
    virtual bool disableWindowTransitions(std::uintptr_t nativeWinId) = 0;

    // Flushes pending DWM composition frames (DwmFlush); graceful no-op if DWM is unavailable.
    virtual void flushDwmComposition() = 0;

    // Polls & clears Escape key state cleanly without global hooks or RegisterHotKey conflicts.
    virtual bool consumeEscapeKeyPressed() = 0;
};

} // namespace aidiediepaste::platform
