#pragma once

#include "core/capture/GeometryTypes.h"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace aidiediepaste::core {

struct RawSubElementRect {
    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
};

inline constexpr int kMinSubElementExtentPx = 8;
inline constexpr double kMaxReasonableSubElementCoord = 1'000'000.0;

// Bounded point-pruned UIA traversal limits (keeps IPC cheap while reaching deep
// Win11 Tabbed/Grouped File Explorer UIItems at depth 7-9 across corporate nav panes).
inline constexpr int kMaxSubElementDepth = 16;
inline constexpr int kMaxSubElementExpandedNodes = 64;
inline constexpr int kMaxSubElementRecordedRects = 512;
inline constexpr int kMaxEmptyWrapperDescentsPerNode = 8;
inline constexpr int kMaxSubElementProbesPerWindow = 16;

enum class SubElementScanStatus {
    Complete,
    Incomplete,
    Unavailable,
};

struct SubElementScanResult {
    std::vector<PhysicalRect> subRects;
    std::vector<PhysicalRect> resolvedRects;
    SubElementScanStatus status = SubElementScanStatus::Complete;
    // Positive hits that remain useful even if another branch was truncated.
    // They do not certify coverage of a rectangle in an incomplete scan.
    std::vector<PhysicalRect> observedLeaves;
};

struct SubElementNodeInput {
    RawSubElementRect rawBounds;
    bool hasValidBounds = false;
    bool isOffscreen = false;
    int uiaControlTypeId = 0;
    std::string_view frameworkId;
};

struct SubElementNodeDecision {
    bool recordRect = false;      // True if clippedRect should be recorded as a sub-element
    bool descendChildren = false; // True if traversal should expand this node's children
    bool isEmptyWrapper = false;  // True if zero-rect layout wrapper (secondary queue)
    bool containsCursor = false;  // True if clippedRect contains cursorPoint (when provided)
    bool markResolved = false;    // True if atomic leaf (needs no further probe on hover)
    PhysicalRect clippedRect;
};

// Returns true for UIA leaf controls that do not need child expansion (including DirectUI/Win32
// File Explorer ListItem rows/tiles, while still descending into Group and Chrome/XAML cards).
[[nodiscard]] bool isAtomicSubElementLeaf(int uiaControlTypeId,
                                          std::string_view frameworkId) noexcept;

// Pure point-pruned traversal decision for one cached UIA node.
// Allows descending through empty {0,0,0,0} layout wrappers even when isOffscreen == true,
// records visible siblings, and prunes child descent to cursor-containing branches.
[[nodiscard]] SubElementNodeDecision evaluateSubElementNode(
    const SubElementNodeInput& node,
    PhysicalRect windowBounds,
    std::optional<PhysicalPoint> cursorPoint,
    int minExtentPx = kMinSubElementExtentPx) noexcept;

// Shared by the native walker and deterministic tree tests. A parent and an
// unvisited descendant can have identical bounds, so resolutions stay provisional.
class SubElementScan {
public:
    SubElementScan(PhysicalRect windowBounds,
                   std::optional<PhysicalPoint> cursor,
                   std::vector<RawSubElementRect> childWindows = {});

    // Call only when a node is waiting. Draining exactly 64 nodes is a success.
    [[nodiscard]] bool beginExpansion() noexcept;
    [[nodiscard]] SubElementNodeDecision inspectChild(const SubElementNodeInput& child,
                                                      int childDepth);
    void finishExpansion(PhysicalRect parent);
    void markIncomplete() noexcept { incomplete_ = true; }
    [[nodiscard]] SubElementScanResult finish(PhysicalRect target) &&;

private:
    PhysicalRect windowBounds_;
    std::optional<PhysicalPoint> cursor_;
    std::vector<RawSubElementRect> rawRects_;
    std::vector<PhysicalRect> parents_;
    std::vector<PhysicalRect> leaves_;
    int expanded_ = 0;
    int recorded_ = 0;
    int emptyWrappers_ = 0;
    bool incomplete_ = false;
};

// Sanitizes raw UIA / Win32 child bounding rects into clean, clipped physical-pixel rects:
// - Rejects non-finite (NaN/Inf), extreme (> 1e6), or inverted coordinates.
// - Rounds to physical pixels and clips strictly to parent windowBounds.
// - Rejects tiny (< minExtentPx) and parent-identical rects.
// - Sorts strictly ascending by 64-bit area with deterministic tie-breakers and deduplicates.
[[nodiscard]] std::vector<PhysicalRect> sanitizeSubElementRects(
    std::span<const RawSubElementRect> rawRects,
    PhysicalRect windowBounds,
    int minExtentPx = kMinSubElementExtentPx);

} // namespace aidiediepaste::core
