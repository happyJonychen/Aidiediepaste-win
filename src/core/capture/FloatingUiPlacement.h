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

// Computes logical DIP bounds for the on-overlay pixel magnifier card relative to cursorPos.
// Prefers bottom-right (cursorPos + offsetPx), automatically flips left near the right edge and
// above near the bottom edge, and clamps strictly inside monitorBounds (supporting negative
// secondary-monitor coordinates and tight/small viewports cleanly).
[[nodiscard]] constexpr LogicalRect computeMagnifierRect(LogicalPoint cursorPos,
                                                         int cardWidth,
                                                         int cardHeight,
                                                         const LogicalRect& monitorBounds,
                                                         int offsetPx = 18,
                                                         int screenMarginPx = 6) noexcept {
    const int safeW = std::max(0, cardWidth);
    const int safeH = std::max(0, cardHeight);
    const int safeOffset = std::max(0, offsetPx);
    const int safeMargin = std::max(0, screenMarginPx);

    int x = cursorPos.x + safeOffset;
    if (x + safeW > monitorBounds.right() - safeMargin) {
        x = cursorPos.x - safeOffset - safeW;
    }

    int y = cursorPos.y + safeOffset;
    if (y + safeH > monitorBounds.bottom() - safeMargin) {
        y = cursorPos.y - safeOffset - safeH;
    }

    const int effMarginX = (monitorBounds.width >= safeW + 2 * safeMargin) ? safeMargin : 0;
    const int effMarginY = (monitorBounds.height >= safeH + 2 * safeMargin) ? safeMargin : 0;
    const int minX = monitorBounds.left() + effMarginX;
    const int maxX = std::max(minX, monitorBounds.right() - safeW - effMarginX);
    const int minY = monitorBounds.top() + effMarginY;
    const int maxY = std::max(minY, monitorBounds.bottom() - safeH - effMarginY);

    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);
    return {x, y, safeW, safeH};
}

// Computes logical DIP bounds for an external OCR side panel placed strictly OUTSIDE `selection`
// whenever room exists inside `monitorBounds` (negative-coordinate safe for secondary monitors):
// 1. Right of selection (shifted vertically if needed to avoid overlapping `actionBarRect`)
// 2. Left of selection  (shifted vertically if needed to avoid overlapping `actionBarRect`)
// 3. Below selection    (stepping cleanly below `actionBarRect` when it sits under `selection`)
// 4. Above selection    (stepping cleanly above `actionBarRect` when it sits over `selection`)
// 5. Fallback clamped inside `monitorBounds` only if selection fills nearly the entire monitor.
[[nodiscard]] constexpr LogicalRect computeOcrSidePanelRect(const LogicalRect& selection,
                                                            const LogicalRect& actionBarRect,
                                                            int panelWidth,
                                                            int panelHeight,
                                                            const LogicalRect& monitorBounds,
                                                            int gapPx = 8,
                                                            int screenMarginPx = 6) noexcept {
    const int safeGap = std::max(0, gapPx);
    const int safeMargin = std::max(0, screenMarginPx);

    const int availLeft = monitorBounds.left() + safeMargin;
    const int availTop = monitorBounds.top() + safeMargin;
    const int availRight = std::max(availLeft + 1, monitorBounds.right() - safeMargin);
    const int availBottom = std::max(availTop + 1, monitorBounds.bottom() - safeMargin);
    const int availW = availRight - availLeft;
    const int availH = availBottom - availTop;

    const int effW = std::clamp(std::max(1, panelWidth), 1, availW);
    const int effH = std::clamp(std::max(1, panelHeight), 1, availH);

    const int maxX = std::max(availLeft, availRight - effW);
    const int maxY = std::max(availTop, availBottom - effH);

    const auto rectsOverlap = [](const LogicalRect& a, const LogicalRect& b) noexcept -> bool {
        if (a.isEmpty() || b.isEmpty()) {
            return false;
        }
        return a.left() < b.right() && a.right() > b.left() &&
               a.top() < b.bottom() && a.bottom() > b.top();
    };

    const auto adjustYForActionBar = [&](int x, int preferredY) noexcept -> int {
        const int baseY = std::clamp(preferredY, availTop, maxY);
        const LogicalRect candidate{x, baseY, effW, effH};
        if (!rectsOverlap(candidate, actionBarRect)) {
            return baseY;
        }
        // Try shifting above actionBarRect, then below actionBarRect.
        const int aboveY = actionBarRect.top() - safeGap - effH;
        if (aboveY >= availTop && aboveY <= maxY) {
            return aboveY;
        }
        const int belowY = actionBarRect.bottom() + safeGap;
        if (belowY >= availTop && belowY <= maxY) {
            return belowY;
        }
        return baseY;
    };

    // 1. Right of selection
    {
        const int rx = selection.right() + safeGap;
        if (rx + effW <= availRight) {
            const int ry = adjustYForActionBar(rx, selection.top());
            return {rx, ry, effW, effH};
        }
    }

    // 2. Left of selection
    {
        const int lx = selection.left() - safeGap - effW;
        if (lx >= availLeft) {
            const int ly = adjustYForActionBar(lx, selection.top());
            return {lx, ly, effW, effH};
        }
    }

    // 3. Below selection (avoiding actionBarRect if it sits below selection)
    {
        const int bx = std::clamp(selection.left(), availLeft, maxX);
        int by = selection.bottom() + safeGap;
        const LogicalRect belowCandidate{bx, by, effW, effH};
        if (rectsOverlap(belowCandidate, actionBarRect) &&
            actionBarRect.top() >= selection.bottom()) {
            by = actionBarRect.bottom() + safeGap;
        }
        if (by + effH <= availBottom) {
            return {bx, by, effW, effH};
        }
    }

    // 4. Above selection (avoiding actionBarRect if it sits above selection)
    {
        const int ax = std::clamp(selection.left(), availLeft, maxX);
        int aBottom = selection.top() - safeGap;
        const LogicalRect aboveCandidate{ax, aBottom - effH, effW, effH};
        if (rectsOverlap(aboveCandidate, actionBarRect) &&
            actionBarRect.bottom() <= selection.top()) {
            aBottom = actionBarRect.top() - safeGap;
        }
        const int ay = aBottom - effH;
        if (ay >= availTop) {
            return {ax, ay, effW, effH};
        }
    }

    // 5. Fullscreen selection fallback: anchor near right edge inside monitor, avoiding actionBarRect.
    const int fx = maxX;
    const int fy = adjustYForActionBar(fx, availTop);
    return {fx, fy, effW, effH};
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
