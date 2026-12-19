#pragma once

#include "core/capture/GeometryTypes.h"

#include <algorithm>
#include <cstdint>
#include <optional>

namespace aidiediepaste::core {

struct LogicalPoint {
    int x = 0;
    int y = 0;

    [[nodiscard]] constexpr bool operator==(const LogicalPoint&) const noexcept = default;
};

// Computes logical DIP top-left coordinates for a hover tooltip anchored to a toolbar button.
// All rectangles use half-open bounds (right() == x + width, bottom() == y + height).
// Places the tooltip horizontally centered below anchorButton with gapPx spacing, flips above
// anchorButton if it would overflow monitorBounds bottom margin, and clamps strictly inside
// monitorBounds (supporting negative virtual-desktop coordinates on secondary monitors).
[[nodiscard]] constexpr LogicalPoint computeTooltipPosition(const LogicalRect& anchorButton,
                                                            int tooltipWidth,
                                                            int tooltipHeight,
                                                            const LogicalRect& monitorBounds,
                                                            int gapPx = 6,
                                                            int screenMarginPx = 6) noexcept {
    const int safeW = std::max(0, tooltipWidth);
    const int safeH = std::max(0, tooltipHeight);
    const int safeGap = std::max(0, gapPx);
    const int safeMargin = std::max(0, screenMarginPx);

    int x = anchorButton.left() + (anchorButton.width - safeW) / 2;
    int y = anchorButton.bottom() + safeGap;

    if (y + safeH > monitorBounds.bottom() - safeMargin) {
        y = anchorButton.top() - safeH - safeGap;
    }

    const int minX = monitorBounds.left() + safeMargin;
    const int maxX = std::max(minX, monitorBounds.right() - safeW - safeMargin);
    const int minY = monitorBounds.top() + safeMargin;
    const int maxY = std::max(minY, monitorBounds.bottom() - safeH - safeMargin);

    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);
    return {x, y};
}

// Computes logical DIP top-left coordinates for a floating dropdown popup anchored to a trigger
// button. Left-aligns to anchorButton.left(), places below with gapPx spacing, flips above if
// overflowing monitorBounds bottom margin, and clamps strictly inside monitorBounds (including
// negative coordinates on secondary monitors).
[[nodiscard]] constexpr LogicalPoint computeDropdownPosition(const LogicalRect& anchorButton,
                                                             int popupWidth,
                                                             int popupHeight,
                                                             const LogicalRect& monitorBounds,
                                                             int gapPx = 4,
                                                             int screenMarginPx = 6) noexcept {
    const int safeW = std::max(0, popupWidth);
    const int safeH = std::max(0, popupHeight);
    const int safeGap = std::max(0, gapPx);
    const int safeMargin = std::max(0, screenMarginPx);

    int x = anchorButton.left();
    int y = anchorButton.bottom() + safeGap;

    if (y + safeH > monitorBounds.bottom() - safeMargin) {
        y = anchorButton.top() - safeH - safeGap;
    }

    const int minX = monitorBounds.left() + safeMargin;
    const int maxX = std::max(minX, monitorBounds.right() - safeW - safeMargin);
    const int minY = monitorBounds.top() + safeMargin;
    const int maxY = std::max(minY, monitorBounds.bottom() - safeH - safeMargin);

    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);
    return {x, y};
}

// Pure timing state machine for natural desktop hover tooltips:
// - Initial dwell: 700 ms (fast mouse sweeps across the bar never flash tooltips).
// - Smooth adjacent switch: 0 ms while already visible or within a 280 ms grace window
//   after leaving an active tooltip.
// - Immediate dismiss (click, Esc, bar hide/move, session end): clears the grace window so
//   the next hover requires a fresh 700 ms dwell.
class TooltipHoverState {
public:
    static constexpr int kDefaultInitialDelayMs = 700;
    static constexpr int kDefaultGraceWindowMs = 280;

    constexpr TooltipHoverState(int initialDelayMs = kDefaultInitialDelayMs,
                                int graceWindowMs = kDefaultGraceWindowMs) noexcept
        : initialDelayMs_(std::max(0, initialDelayMs)),
          graceWindowMs_(std::max(0, graceWindowMs)) {}

    [[nodiscard]] constexpr int delayForHover(std::int64_t nowMs) const noexcept {
        if (visible_) {
            return 0;
        }
        if (lastHideTimestampMs_.has_value() && nowMs >= *lastHideTimestampMs_ &&
            (nowMs - *lastHideTimestampMs_) <= static_cast<std::int64_t>(graceWindowMs_)) {
            return 0;
        }
        return initialDelayMs_;
    }

    constexpr void onShown() noexcept {
        visible_ = true;
        lastHideTimestampMs_.reset();
    }

    constexpr void onLeaveBar(std::int64_t nowMs) noexcept {
        if (visible_) {
            visible_ = false;
            lastHideTimestampMs_ = nowMs;
        }
    }

    constexpr void onImmediateDismiss() noexcept {
        visible_ = false;
        lastHideTimestampMs_.reset();
    }

    [[nodiscard]] constexpr bool isVisible() const noexcept { return visible_; }

    [[nodiscard]] constexpr std::optional<std::int64_t> lastHideTimestampMs() const noexcept {
        return lastHideTimestampMs_;
    }

private:
    int initialDelayMs_ = kDefaultInitialDelayMs;
    int graceWindowMs_ = kDefaultGraceWindowMs;
    bool visible_ = false;
    std::optional<std::int64_t> lastHideTimestampMs_;
};

} // namespace aidiediepaste::core
