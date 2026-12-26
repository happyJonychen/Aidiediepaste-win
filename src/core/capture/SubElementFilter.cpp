#include "core/capture/SubElementFilter.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace aidiediepaste::core {
namespace {

// Standard Windows UIA CONTROLTYPEID numeric values (kept pure C++20 without Win32 headers).
constexpr int kUiaButtonControlTypeId = 50000;
constexpr int kUiaCheckBoxControlTypeId = 50002;
constexpr int kUiaEditControlTypeId = 50004;
constexpr int kUiaHyperlinkControlTypeId = 50005;
constexpr int kUiaImageControlTypeId = 50006;
constexpr int kUiaListItemControlTypeId = 50007;
constexpr int kUiaMenuItemControlTypeId = 50011;
constexpr int kUiaProgressBarControlTypeId = 50012;
constexpr int kUiaRadioButtonControlTypeId = 50013;
constexpr int kUiaScrollBarControlTypeId = 50014;
constexpr int kUiaSliderControlTypeId = 50015;
constexpr int kUiaTabItemControlTypeId = 50019;
constexpr int kUiaTextControlTypeId = 50020;
constexpr int kUiaHeaderItemControlTypeId = 50035;

[[nodiscard]] char toLowerAscii(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

[[nodiscard]] bool equalsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (toLowerAscii(a[i]) != toLowerAscii(b[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool areRawCoordsFiniteAndReasonable(const RawSubElementRect& raw) noexcept {
    return std::isfinite(raw.left) && std::isfinite(raw.top) &&
           std::isfinite(raw.right) && std::isfinite(raw.bottom) &&
           std::abs(raw.left) <= kMaxReasonableSubElementCoord &&
           std::abs(raw.top) <= kMaxReasonableSubElementCoord &&
           std::abs(raw.right) <= kMaxReasonableSubElementCoord &&
           std::abs(raw.bottom) <= kMaxReasonableSubElementCoord;
}

} // namespace

bool isAtomicSubElementLeaf(int uiaControlTypeId, std::string_view frameworkId) noexcept {
    switch (uiaControlTypeId) {
    case kUiaButtonControlTypeId:
    case kUiaCheckBoxControlTypeId:
    case kUiaEditControlTypeId:
    case kUiaHyperlinkControlTypeId:
    case kUiaImageControlTypeId:
    case kUiaMenuItemControlTypeId:
    case kUiaProgressBarControlTypeId:
    case kUiaRadioButtonControlTypeId:
    case kUiaScrollBarControlTypeId:
    case kUiaSliderControlTypeId:
    case kUiaTabItemControlTypeId:
    case kUiaTextControlTypeId:
    case kUiaHeaderItemControlTypeId:
        return true;
    case kUiaListItemControlTypeId:
        // DirectUI / Win32 / empty-framework ListItems are File Explorer UIItem rows/tiles;
        // keep Chrome / Edge / XAML / WPF ListItem cards expandable so buttons/links inside
        // rich list cards remain individually selectable.
        return frameworkId.empty() ||
               equalsIgnoreCaseAscii(frameworkId, "DirectUI") ||
               equalsIgnoreCaseAscii(frameworkId, "Win32");
    default:
        return false;
    }
}

SubElementNodeDecision evaluateSubElementNode(const SubElementNodeInput& node,
                                              PhysicalRect windowBounds,
                                              std::optional<PhysicalPoint> cursorPoint,
                                              int minExtentPx) noexcept {
    SubElementNodeDecision decision{};
    if (windowBounds.isEmpty()) {
        return decision;
    }

    const bool atomicLeaf = isAtomicSubElementLeaf(node.uiaControlTypeId, node.frameworkId);

    // Check empty {0,0,0,0} layout wrappers BEFORE checking isOffscreen: Windows XAML Islands
    // and DirectUI containers frequently report IsOffscreen == TRUE on zero-rect wrappers that
    // still host visible on-screen descendants.
    if (!node.hasValidBounds) {
        decision.isEmptyWrapper = true;
        decision.descendChildren = !atomicLeaf;
        return decision;
    }

    if (!areRawCoordsFiniteAndReasonable(node.rawBounds)) {
        return decision;
    }

    if (node.rawBounds.right <= node.rawBounds.left ||
        node.rawBounds.bottom <= node.rawBounds.top) {
        decision.isEmptyWrapper = true;
        decision.descendChildren = !atomicLeaf;
        return decision;
    }

    // Non-empty offscreen elements (e.g., scrolled-out rows or collapsed tabs) are skipped.
    if (node.isOffscreen) {
        return decision;
    }

    const int left = static_cast<int>(std::llround(node.rawBounds.left));
    const int top = static_cast<int>(std::llround(node.rawBounds.top));
    const int right = static_cast<int>(std::llround(node.rawBounds.right));
    const int bottom = static_cast<int>(std::llround(node.rawBounds.bottom));
    if (right <= left || bottom <= top) {
        decision.isEmptyWrapper = true;
        decision.descendChildren = !atomicLeaf;
        return decision;
    }

    const PhysicalRect candidate{left, top, right - left, bottom - top};
    const PhysicalRect clipped = candidate.intersected(windowBounds);
    if (clipped.isEmpty()) {
        return decision;
    }

    const int effectiveMinExtent = std::max(1, minExtentPx);
    const bool meetsMinExtent =
        clipped.width >= effectiveMinExtent && clipped.height >= effectiveMinExtent;
    const bool isParentIdentical = (clipped == windowBounds);

    decision.clippedRect = clipped;
    decision.containsCursor = cursorPoint.has_value() && clipped.contains(*cursorPoint);
    decision.recordRect = meetsMinExtent && !isParentIdentical;
    decision.descendChildren = !atomicLeaf && (!cursorPoint.has_value() || decision.containsCursor);
    decision.markResolved = atomicLeaf && decision.recordRect;
    return decision;
}

SubElementScan::SubElementScan(PhysicalRect windowBounds,
                               std::optional<PhysicalPoint> cursor,
                               std::vector<RawSubElementRect> childWindows)
    : windowBounds_(windowBounds), cursor_(cursor), rawRects_(std::move(childWindows)) {}

bool SubElementScan::beginExpansion() noexcept {
    if (expanded_ >= kMaxSubElementExpandedNodes) {
        markIncomplete();
        return false;
    }
    ++expanded_;
    emptyWrappers_ = 0;
    return true;
}

SubElementNodeDecision SubElementScan::inspectChild(const SubElementNodeInput& child,
                                                    int childDepth) {
    auto decision = evaluateSubElementNode(child, windowBounds_, cursor_);
    if (decision.recordRect) {
        if (recorded_ < kMaxSubElementRecordedRects || decision.containsCursor) {
            rawRects_.push_back(child.rawBounds);
            ++recorded_;
            if (decision.markResolved) {
                leaves_.push_back(decision.clippedRect);
            }
        } else {
            // Keep looking for the row under the pointer, even in a very large list.
            markIncomplete();
        }
    }
    if (decision.descendChildren) {
        if (childDepth >= kMaxSubElementDepth ||
            (decision.isEmptyWrapper && emptyWrappers_ >= kMaxEmptyWrapperDescentsPerNode)) {
            markIncomplete();
            decision.descendChildren = false;
        } else if (decision.isEmptyWrapper) {
            ++emptyWrappers_;
        }
    }
    return decision;
}

void SubElementScan::finishExpansion(PhysicalRect parent) {
    if (!parent.isEmpty()) {
        parents_.push_back(parent);
    }
}

SubElementScanResult SubElementScan::finish(PhysicalRect target) && {
    SubElementScanResult result;
    result.subRects = sanitizeSubElementRects(rawRects_, windowBounds_);
    if (incomplete_) {
        result.status = SubElementScanStatus::Incomplete;
        result.observedLeaves = std::move(leaves_);
        return result;
    }

    auto& resolved = result.resolvedRects;
    resolved = std::move(leaves_);
    resolved.insert(resolved.end(), parents_.begin(), parents_.end());
    // A small Win32/UIA border mismatch should settle after a complete probe.
    if (cursor_ && !target.isEmpty()) {
        const auto smallerUnresolved = [&](const PhysicalRect& rect) {
            return rect.area() < target.area() && rect.contains(*cursor_) &&
                   std::find(resolved.begin(), resolved.end(), rect) == resolved.end();
        };
        if (std::none_of(result.subRects.begin(), result.subRects.end(), smallerUnresolved)) {
            resolved.push_back(target);
        }
    }
    return result;
}

std::vector<PhysicalRect> sanitizeSubElementRects(std::span<const RawSubElementRect> rawRects,
                                                  PhysicalRect windowBounds,
                                                  int minExtentPx) {
    if (windowBounds.isEmpty() || rawRects.empty()) {
        return {};
    }

    const int effectiveMinExtent = std::max(1, minExtentPx);
    std::vector<PhysicalRect> sanitized;
    sanitized.reserve(rawRects.size());

    for (const RawSubElementRect& raw : rawRects) {
        if (!areRawCoordsFiniteAndReasonable(raw)) {
            continue;
        }
        if (raw.right <= raw.left || raw.bottom <= raw.top) {
            continue;
        }

        const int left = static_cast<int>(std::llround(raw.left));
        const int top = static_cast<int>(std::llround(raw.top));
        const int right = static_cast<int>(std::llround(raw.right));
        const int bottom = static_cast<int>(std::llround(raw.bottom));
        if (right <= left || bottom <= top) {
            continue;
        }

        const PhysicalRect candidate{left, top, right - left, bottom - top};
        const PhysicalRect clipped = candidate.intersected(windowBounds);
        if (clipped.width < effectiveMinExtent || clipped.height < effectiveMinExtent) {
            continue;
        }
        if (clipped == windowBounds) {
            continue;
        }

        sanitized.push_back(clipped);
    }

    std::sort(sanitized.begin(), sanitized.end(), [](const PhysicalRect& a, const PhysicalRect& b) {
        const std::int64_t areaA = static_cast<std::int64_t>(a.area());
        const std::int64_t areaB = static_cast<std::int64_t>(b.area());
        if (areaA != areaB) {
            return areaA < areaB;
        }
        if (a.x != b.x) {
            return a.x < b.x;
        }
        if (a.y != b.y) {
            return a.y < b.y;
        }
        if (a.width != b.width) {
            return a.width < b.width;
        }
        return a.height < b.height;
    });
    sanitized.erase(std::unique(sanitized.begin(), sanitized.end()), sanitized.end());
    return sanitized;
}

} // namespace aidiediepaste::core
