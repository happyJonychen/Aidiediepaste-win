#include "core/capture/MonitorScreenMatcher.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string_view>

namespace aidiediepaste::core {
namespace {

constexpr int kMaxSizeErrorPx = 64;
constexpr double kSideMismatchPenalty = 50000.0;
constexpr double kPrimaryMismatchPenalty = 100000.0;
constexpr std::size_t kExactAssignmentLimit = 8;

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

[[nodiscard]] double sanitizeDpr(double dpr) noexcept {
    return (dpr > 0.1 && std::isfinite(dpr)) ? dpr : 1.0;
}

[[nodiscard]] LogicalRect synthesizeLogicalBounds(const PhysicalRect& phys,
                                                  double safeDpr) noexcept {
    return {
        phys.x,
        phys.y,
        std::max(1, static_cast<int>(std::lround(static_cast<double>(phys.width) / safeDpr))),
        std::max(1, static_cast<int>(std::lround(static_cast<double>(phys.height) / safeDpr))),
    };
}

[[nodiscard]] std::optional<double> computePairCost(
    const PhysicalMonitorInput& mon,
    const QtScreenSnapshot& scr,
    const std::optional<PhysicalRect>& primaryPhys,
    const std::optional<QtScreenSnapshot>& primaryScr) noexcept {
    if (mon.physicalBounds.isEmpty() || scr.logicalGeometry.isEmpty()) {
        return std::nullopt;
    }

    const double safeScrDpr = sanitizeDpr(scr.devicePixelRatio);
    const double safeMonDpr = sanitizeDpr(mon.nativeDpiScale);

    const int estW = static_cast<int>(
        std::lround(static_cast<double>(scr.logicalGeometry.width) * safeScrDpr));
    const int estH = static_cast<int>(
        std::lround(static_cast<double>(scr.logicalGeometry.height) * safeScrDpr));
    const int sizeErr =
        std::abs(estW - mon.physicalBounds.width) + std::abs(estH - mon.physicalBounds.height);
    if (sizeErr > kMaxSizeErrorPx) {
        return std::nullopt;
    }

    const double dprErr = std::abs(safeScrDpr - safeMonDpr);

    // Compare both Qt QWindowsScreen physical-origin convention and logical-scaled origins.
    const double directDist =
        static_cast<double>(std::abs(scr.logicalGeometry.x - mon.physicalBounds.x)) +
        static_cast<double>(std::abs(scr.logicalGeometry.y - mon.physicalBounds.y));
    const double nativeScaledDist =
        static_cast<double>(std::abs(
            static_cast<int>(std::lround(static_cast<double>(scr.logicalGeometry.x) * safeScrDpr)) -
            mon.physicalBounds.x)) +
        static_cast<double>(std::abs(
            static_cast<int>(std::lround(static_cast<double>(scr.logicalGeometry.y) * safeScrDpr)) -
            mon.physicalBounds.y));
    double originDist = std::min(directDist, nativeScaledDist);

    double sidePenalty = 0.0;
    if (primaryScr.has_value()) {
        const double primDpr = sanitizeDpr(primaryScr->devicePixelRatio);
        const double primaryScaledDist =
            static_cast<double>(std::abs(
                static_cast<int>(
                    std::lround(static_cast<double>(scr.logicalGeometry.x) * primDpr)) -
                mon.physicalBounds.x)) +
            static_cast<double>(std::abs(
                static_cast<int>(
                    std::lround(static_cast<double>(scr.logicalGeometry.y) * primDpr)) -
                mon.physicalBounds.y));
        originDist = std::min(originDist, primaryScaledDist);

        if (primaryPhys.has_value() && !mon.isPrimary && !scr.isPrimary) {
            const double monCenterDx =
                (static_cast<double>(mon.physicalBounds.x) +
                 static_cast<double>(mon.physicalBounds.width) * 0.5) -
                (static_cast<double>(primaryPhys->x) +
                 static_cast<double>(primaryPhys->width) * 0.5);
            const double monCenterDy =
                (static_cast<double>(mon.physicalBounds.y) +
                 static_cast<double>(mon.physicalBounds.height) * 0.5) -
                (static_cast<double>(primaryPhys->y) +
                 static_cast<double>(primaryPhys->height) * 0.5);
            const double scrCenterDx =
                (static_cast<double>(scr.logicalGeometry.x) +
                 static_cast<double>(scr.logicalGeometry.width) * 0.5) -
                (static_cast<double>(primaryScr->logicalGeometry.x) +
                 static_cast<double>(primaryScr->logicalGeometry.width) * 0.5);
            const double scrCenterDy =
                (static_cast<double>(scr.logicalGeometry.y) +
                 static_cast<double>(scr.logicalGeometry.height) * 0.5) -
                (static_cast<double>(primaryScr->logicalGeometry.y) +
                 static_cast<double>(primaryScr->logicalGeometry.height) * 0.5);

            if (std::abs(monCenterDx) > 100.0 && std::abs(scrCenterDx) > 100.0 &&
                (monCenterDx * scrCenterDx < 0.0)) {
                sidePenalty += kSideMismatchPenalty;
            }
            if (std::abs(monCenterDy) > 100.0 && std::abs(scrCenterDy) > 100.0 &&
                (monCenterDy * scrCenterDy < 0.0)) {
                sidePenalty += kSideMismatchPenalty;
            }
        }
    }

    const double primaryPenalty =
        (mon.isPrimary != scr.isPrimary) ? kPrimaryMismatchPenalty : 0.0;

    return static_cast<double>(sizeErr) * 200.0 + dprErr * 4000.0 + originDist + sidePenalty +
           primaryPenalty;
}

void searchOptimalAssignment(std::size_t row,
                             const std::vector<std::vector<std::optional<double>>>& costs,
                             std::vector<bool>& colUsed,
                             std::vector<int>& currentAssign,
                             int currentMatched,
                             double currentCost,
                             int& bestMatched,
                             double& bestCost,
                             std::vector<int>& bestAssign) {
    const std::size_t numRows = costs.size();
    if (row == numRows) {
        if (currentMatched > bestMatched ||
            (currentMatched == bestMatched && currentCost < bestCost)) {
            bestMatched = currentMatched;
            bestCost = currentCost;
            bestAssign = currentAssign;
        }
        return;
    }

    const int remainingRows = static_cast<int>(numRows - row);
    if (currentMatched + remainingRows < bestMatched) {
        return;
    }

    const std::size_t numCols = costs[row].size();
    bool triedAnyValid = false;
    for (std::size_t col = 0; col < numCols; ++col) {
        if (colUsed[col] || !costs[row][col].has_value()) {
            continue;
        }
        triedAnyValid = true;
        colUsed[col] = true;
        currentAssign[row] = static_cast<int>(col);
        searchOptimalAssignment(row + 1,
                                costs,
                                colUsed,
                                currentAssign,
                                currentMatched + 1,
                                currentCost + *costs[row][col],
                                bestMatched,
                                bestCost,
                                bestAssign);
        currentAssign[row] = -1;
        colUsed[col] = false;
    }

    // Also explore leaving this row unmatched (required when fewer screens than monitors exist,
    // or when skipping one row allows a better global matching for later rows).
    if (!triedAnyValid || currentMatched + (remainingRows - 1) >= bestMatched) {
        currentAssign[row] = -1;
        searchOptimalAssignment(row + 1,
                                costs,
                                colUsed,
                                currentAssign,
                                currentMatched,
                                currentCost,
                                bestMatched,
                                bestCost,
                                bestAssign);
    }
}

} // namespace

std::vector<MonitorScreenMatch> matchPhysicalMonitorsToQtScreens(
    std::span<const PhysicalMonitorInput> physicalMonitors,
    std::span<const QtScreenSnapshot> qtScreens) {
    const std::size_t numMonitors = physicalMonitors.size();
    const std::size_t numScreens = qtScreens.size();

    std::vector<int> assignedScreen(numMonitors, -1);
    std::vector<bool> screenClaimed(numScreens, false);

    // Pass 1: exact case-insensitive device name match (1-to-1).
    for (std::size_t m = 0; m < numMonitors; ++m) {
        if (physicalMonitors[m].deviceName.empty()) {
            continue;
        }
        for (std::size_t s = 0; s < numScreens; ++s) {
            if (!screenClaimed[s] && !qtScreens[s].name.empty() &&
                equalsIgnoreCaseAscii(physicalMonitors[m].deviceName, qtScreens[s].name)) {
                assignedScreen[m] = static_cast<int>(s);
                screenClaimed[s] = true;
                break;
            }
        }
    }

    // Pass 2: match unclaimed primary physical monitor to unclaimed primary QScreen.
    for (std::size_t m = 0; m < numMonitors; ++m) {
        if (assignedScreen[m] >= 0 || !physicalMonitors[m].isPrimary) {
            continue;
        }
        for (std::size_t s = 0; s < numScreens; ++s) {
            if (!screenClaimed[s] && qtScreens[s].isPrimary) {
                assignedScreen[m] = static_cast<int>(s);
                screenClaimed[s] = true;
                break;
            }
        }
    }

    // Pass 3: globally optimal 1-to-1 fallback matching for remaining monitors/screens.
    std::vector<std::size_t> unmatchedMonitors;
    std::vector<std::size_t> unclaimedScreens;
    for (std::size_t m = 0; m < numMonitors; ++m) {
        if (assignedScreen[m] < 0) {
            unmatchedMonitors.push_back(m);
        }
    }
    for (std::size_t s = 0; s < numScreens; ++s) {
        if (!screenClaimed[s]) {
            unclaimedScreens.push_back(s);
        }
    }

    if (!unmatchedMonitors.empty() && !unclaimedScreens.empty()) {
        std::optional<PhysicalRect> primaryPhys;
        for (const auto& mon : physicalMonitors) {
            if (mon.isPrimary) {
                primaryPhys = mon.physicalBounds;
                break;
            }
        }
        std::optional<QtScreenSnapshot> primaryScr;
        for (const auto& scr : qtScreens) {
            if (scr.isPrimary) {
                primaryScr = scr;
                break;
            }
        }

        const std::size_t rows = unmatchedMonitors.size();
        const std::size_t cols = unclaimedScreens.size();
        std::vector<std::vector<std::optional<double>>> costMatrix(
            rows, std::vector<std::optional<double>>(cols, std::nullopt));
        for (std::size_t r = 0; r < rows; ++r) {
            for (std::size_t c = 0; c < cols; ++c) {
                costMatrix[r][c] = computePairCost(physicalMonitors[unmatchedMonitors[r]],
                                                   qtScreens[unclaimedScreens[c]],
                                                   primaryPhys,
                                                   primaryScr);
            }
        }

        if (rows <= kExactAssignmentLimit && cols <= kExactAssignmentLimit) {
            std::vector<bool> colUsed(cols, false);
            std::vector<int> currentAssign(rows, -1);
            std::vector<int> bestAssign(rows, -1);
            int bestMatched = -1;
            double bestCost = std::numeric_limits<double>::infinity();
            searchOptimalAssignment(
                0, costMatrix, colUsed, currentAssign, 0, 0.0, bestMatched, bestCost, bestAssign);
            for (std::size_t r = 0; r < rows; ++r) {
                if (bestAssign[r] >= 0) {
                    const std::size_t s = unclaimedScreens[static_cast<std::size_t>(bestAssign[r])];
                    assignedScreen[unmatchedMonitors[r]] = static_cast<int>(s);
                    screenClaimed[s] = true;
                }
            }
        } else {
            struct Edge {
                std::size_t r = 0;
                std::size_t c = 0;
                double cost = 0.0;
            };
            std::vector<Edge> edges;
            edges.reserve(rows * cols);
            for (std::size_t r = 0; r < rows; ++r) {
                for (std::size_t c = 0; c < cols; ++c) {
                    if (costMatrix[r][c].has_value()) {
                        edges.push_back({r, c, *costMatrix[r][c]});
                    }
                }
            }
            std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) {
                return a.cost < b.cost;
            });
            std::vector<bool> rowUsed(rows, false);
            std::vector<bool> colUsed(cols, false);
            for (const Edge& edge : edges) {
                if (!rowUsed[edge.r] && !colUsed[edge.c]) {
                    rowUsed[edge.r] = true;
                    colUsed[edge.c] = true;
                    const std::size_t s = unclaimedScreens[edge.c];
                    assignedScreen[unmatchedMonitors[edge.r]] = static_cast<int>(s);
                    screenClaimed[s] = true;
                }
            }
        }
    }

    // Pass 4: build final descriptors (every physical monitor is always preserved).
    std::vector<MonitorScreenMatch> matches;
    matches.reserve(numMonitors);
    for (std::size_t m = 0; m < numMonitors; ++m) {
        const PhysicalMonitorInput& mon = physicalMonitors[m];
        const double safeMonDpr = sanitizeDpr(mon.nativeDpiScale);

        MonitorScreenMatch out;
        out.screenIndex = assignedScreen[m];
        out.descriptor.id = mon.deviceName;
        out.descriptor.physicalBounds = mon.physicalBounds;
        out.descriptor.isPrimary = mon.isPrimary;

        if (out.screenIndex >= 0 && static_cast<std::size_t>(out.screenIndex) < numScreens) {
            const QtScreenSnapshot& scr = qtScreens[static_cast<std::size_t>(out.screenIndex)];
            out.descriptor.logicalBounds = scr.logicalGeometry;
            out.descriptor.devicePixelRatio =
                (scr.devicePixelRatio > 0.1 && std::isfinite(scr.devicePixelRatio))
                    ? scr.devicePixelRatio
                    : safeMonDpr;
            out.descriptor.matchedScreenName = scr.name;
        } else {
            out.screenIndex = -1;
            out.descriptor.devicePixelRatio = safeMonDpr;
            out.descriptor.logicalBounds = synthesizeLogicalBounds(mon.physicalBounds, safeMonDpr);
            out.descriptor.matchedScreenName.clear();
        }
        matches.push_back(std::move(out));
    }

    return matches;
}

int findBestQtScreenIndexForDescriptor(const MonitorDescriptor& descriptor,
                                       std::span<const QtScreenSnapshot> qtScreens) noexcept {
    if (qtScreens.empty()) {
        return -1;
    }

    // 1. Exact matchedScreenName from 1-to-1 capture-time matching.
    if (!descriptor.matchedScreenName.empty()) {
        for (std::size_t i = 0; i < qtScreens.size(); ++i) {
            if (!qtScreens[i].name.empty() &&
                equalsIgnoreCaseAscii(descriptor.matchedScreenName, qtScreens[i].name)) {
                return static_cast<int>(i);
            }
        }
    }

    // 2. Exact Windows display device name (id).
    if (!descriptor.id.empty()) {
        for (std::size_t i = 0; i < qtScreens.size(); ++i) {
            if (!qtScreens[i].name.empty() &&
                equalsIgnoreCaseAscii(descriptor.id, qtScreens[i].name)) {
                return static_cast<int>(i);
            }
        }
    }

    // 3. Exact logical geometry + DPR match.
    if (!descriptor.logicalBounds.isEmpty()) {
        const double descDpr = sanitizeDpr(descriptor.devicePixelRatio);
        for (std::size_t i = 0; i < qtScreens.size(); ++i) {
            if (qtScreens[i].logicalGeometry == descriptor.logicalBounds &&
                std::abs(sanitizeDpr(qtScreens[i].devicePixelRatio) - descDpr) <= 0.05) {
                return static_cast<int>(i);
            }
        }
    }

    // 4. Geometry + DPR + origin proximity fallback.
    std::optional<QtScreenSnapshot> primaryScr;
    int primaryIndex = -1;
    for (std::size_t i = 0; i < qtScreens.size(); ++i) {
        if (qtScreens[i].isPrimary) {
            primaryScr = qtScreens[i];
            primaryIndex = static_cast<int>(i);
            break;
        }
    }

    const PhysicalMonitorInput monInput{
        .deviceName = descriptor.id,
        .physicalBounds = descriptor.physicalBounds,
        .nativeDpiScale = sanitizeDpr(descriptor.devicePixelRatio),
        .isPrimary = descriptor.isPrimary,
    };

    int bestIdx = -1;
    double bestCost = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < qtScreens.size(); ++i) {
        const auto baseCost = computePairCost(monInput, qtScreens[i], std::nullopt, primaryScr);
        if (!baseCost.has_value()) {
            continue;
        }
        double cost = *baseCost;
        if (!descriptor.logicalBounds.isEmpty()) {
            const double logicalDist =
                static_cast<double>(
                    std::abs(qtScreens[i].logicalGeometry.x - descriptor.logicalBounds.x)) +
                static_cast<double>(
                    std::abs(qtScreens[i].logicalGeometry.y - descriptor.logicalBounds.y));
            cost += logicalDist * 0.5;
        }
        if (cost < bestCost) {
            bestCost = cost;
            bestIdx = static_cast<int>(i);
        }
    }

    if (bestIdx >= 0) {
        return bestIdx;
    }

    return descriptor.isPrimary ? primaryIndex : -1;
}

} // namespace aidiediepaste::core
