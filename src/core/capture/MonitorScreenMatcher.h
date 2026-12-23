#pragma once

#include "core/capture/GeometryTypes.h"

#include <span>
#include <string>
#include <vector>

namespace aidiediepaste::core {

struct PhysicalMonitorInput {
    std::string deviceName;
    PhysicalRect physicalBounds;
    double nativeDpiScale = 1.0;
    bool isPrimary = false;
};

struct QtScreenSnapshot {
    std::string name;
    LogicalRect logicalGeometry;
    double devicePixelRatio = 1.0;
    bool isPrimary = false;
};

struct MonitorScreenMatch {
    int screenIndex = -1; // Index into qtScreens, or -1 if no QScreen matched
    MonitorDescriptor descriptor;
};

// Performs strict 1-to-1 matching between Win32 physical monitors and Qt QScreen snapshots.
// Guarantees every physical monitor produces a MonitorDescriptor with exact physicalBounds
// and never steals another monitor's QScreen on identical-resolution multi-monitor docks.
[[nodiscard]] std::vector<MonitorScreenMatch> matchPhysicalMonitorsToQtScreens(
    std::span<const PhysicalMonitorInput> physicalMonitors,
    std::span<const QtScreenSnapshot> qtScreens);

// Resolves the best matching Qt screen index for a single MonitorDescriptor (checking
// matchedScreenName, device id, exact logical geometry, and geometry/DPR fallback).
[[nodiscard]] int findBestQtScreenIndexForDescriptor(
    const MonitorDescriptor& descriptor,
    std::span<const QtScreenSnapshot> qtScreens) noexcept;

} // namespace aidiediepaste::core
