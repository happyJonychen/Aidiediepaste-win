#pragma once

#include "core/capture/GeometryTypes.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace aidiediepaste::platform {

struct SubElementRequest {
    std::uint64_t sessionGeneration = 0;
    std::uintptr_t windowHandle = 0;
    core::PhysicalRect windowBounds;
    core::PhysicalPoint cursorPoint;
    bool hasCursorPoint = false;
    bool includeChildHwnds = true;
    core::PhysicalRect probeTargetRect;
};

struct SubElementScanResult {
    std::vector<core::PhysicalRect> subRects;
    std::vector<core::PhysicalRect> resolvedRects;
};

// Invoked on the background worker thread when a bounded scan completes for a still-active
// session generation. Callers must marshal UI updates onto the GUI thread.
using SubElementCallback = std::function<void(std::uint64_t sessionGeneration,
                                              std::uintptr_t windowHandle,
                                              SubElementScanResult result)>;

// Abstract boundary for bounded off-GUI-thread Tier 2 sub-element auto-detection.
class ISubElementDetector {
public:
    virtual ~ISubElementDetector() = default;

    virtual void requestSubElements(SubElementRequest request, SubElementCallback onReady) = 0;
    virtual void cancelPending(std::uint64_t newSessionGeneration) = 0;
    virtual void shutdown() = 0;
};

} // namespace aidiediepaste::platform
