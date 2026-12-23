#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace aidiediepaste::core {

// Explicit coordinate types prevent mixing physical pixels with logical DIPs
// on multi-monitor mixed-DPI Windows desktops.

struct PhysicalPoint {
    int x = 0;
    int y = 0;

    [[nodiscard]] constexpr bool operator==(const PhysicalPoint&) const noexcept = default;
};

struct PhysicalSize {
    int width = 0;
    int height = 0;

    [[nodiscard]] constexpr bool isEmpty() const noexcept {
        return width <= 0 || height <= 0;
    }

    [[nodiscard]] constexpr bool operator==(const PhysicalSize&) const noexcept = default;
};

struct PhysicalRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    [[nodiscard]] constexpr int left() const noexcept { return x; }
    [[nodiscard]] constexpr int top() const noexcept { return y; }
    [[nodiscard]] constexpr int right() const noexcept { return x + width; }
    [[nodiscard]] constexpr int bottom() const noexcept { return y + height; }
    [[nodiscard]] constexpr bool isEmpty() const noexcept { return width <= 0 || height <= 0; }
    [[nodiscard]] constexpr long long area() const noexcept {
        return isEmpty() ? 0LL : static_cast<long long>(width) * static_cast<long long>(height);
    }

    [[nodiscard]] constexpr PhysicalPoint topLeft() const noexcept { return {x, y}; }
    [[nodiscard]] constexpr PhysicalPoint bottomRight() const noexcept {
        return {right(), bottom()};
    }
    [[nodiscard]] constexpr PhysicalSize size() const noexcept { return {width, height}; }

    [[nodiscard]] constexpr bool contains(PhysicalPoint pt) const noexcept {
        return !isEmpty() && pt.x >= left() && pt.x < right() && pt.y >= top() &&
               pt.y < bottom();
    }

    [[nodiscard]] constexpr PhysicalRect intersected(const PhysicalRect& other) const noexcept {
        if (isEmpty() || other.isEmpty()) {
            return {};
        }
        const int ix1 = std::max(left(), other.left());
        const int iy1 = std::max(top(), other.top());
        const int ix2 = std::min(right(), other.right());
        const int iy2 = std::min(bottom(), other.bottom());
        if (ix2 <= ix1 || iy2 <= iy1) {
            return {};
        }
        return {ix1, iy1, ix2 - ix1, iy2 - iy1};
    }

    [[nodiscard]] constexpr PhysicalRect united(const PhysicalRect& other) const noexcept {
        if (isEmpty()) {
            return other;
        }
        if (other.isEmpty()) {
            return *this;
        }
        const int ux1 = std::min(left(), other.left());
        const int uy1 = std::min(top(), other.top());
        const int ux2 = std::max(right(), other.right());
        const int uy2 = std::max(bottom(), other.bottom());
        return {ux1, uy1, ux2 - ux1, uy2 - uy1};
    }

    [[nodiscard]] static constexpr PhysicalRect fromPoints(PhysicalPoint a,
                                                           PhysicalPoint b) noexcept {
        const int minX = std::min(a.x, b.x);
        const int minY = std::min(a.y, b.y);
        const int maxX = std::max(a.x, b.x);
        const int maxY = std::max(a.y, b.y);
        return {minX, minY, maxX - minX, maxY - minY};
    }

    [[nodiscard]] constexpr bool operator==(const PhysicalRect&) const noexcept = default;
};

struct LogicalRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    [[nodiscard]] constexpr int left() const noexcept { return x; }
    [[nodiscard]] constexpr int top() const noexcept { return y; }
    [[nodiscard]] constexpr int right() const noexcept { return x + width; }
    [[nodiscard]] constexpr int bottom() const noexcept { return y + height; }
    [[nodiscard]] constexpr bool isEmpty() const noexcept { return width <= 0 || height <= 0; }
    [[nodiscard]] constexpr bool operator==(const LogicalRect&) const noexcept = default;
};

struct WindowCandidate {
    std::uintptr_t nativeHandle = 0; // Opaque OS window handle (0 for bare desktop / synthetic)
    PhysicalRect bounds;

    [[nodiscard]] constexpr bool operator==(const WindowCandidate&) const noexcept = default;
};

struct MonitorDescriptor {
    std::string id;                // Windows display device name, e.g. "\\.\DISPLAY1"
    PhysicalRect physicalBounds;   // Exact virtual desktop physical pixels (may be negative)
    LogicalRect logicalBounds;     // Matching Qt QScreen logical DIP geometry
    double devicePixelRatio = 1.0;
    bool isPrimary = false;
    std::string matchedScreenName; // 1-to-1 matched QScreen::name() (empty if unmatched fallback)

    // Converts a local logical DIP coordinate inside this monitor to global physical pixels.
    [[nodiscard]] PhysicalPoint localLogicalToGlobalPhysical(double localLogicalX,
                                                             double localLogicalY) const noexcept {
        const double scaleX = logicalBounds.width > 0
            ? static_cast<double>(physicalBounds.width) /
                  static_cast<double>(logicalBounds.width)
            : devicePixelRatio;
        const double scaleY = logicalBounds.height > 0
            ? static_cast<double>(physicalBounds.height) /
                  static_cast<double>(logicalBounds.height)
            : devicePixelRatio;

        const int localPhysX = std::clamp(
            static_cast<int>(std::lround(localLogicalX * scaleX)), 0, physicalBounds.width);
        const int localPhysY = std::clamp(
            static_cast<int>(std::lround(localLogicalY * scaleY)), 0, physicalBounds.height);

        return {physicalBounds.x + localPhysX, physicalBounds.y + localPhysY};
    }

    // Converts global physical pixel X/Y into local logical DIP X/Y on this monitor.
    [[nodiscard]] double globalPhysicalToLocalLogicalX(int globalPhysicalX) const noexcept {
        if (physicalBounds.width <= 0 || logicalBounds.width <= 0) {
            return 0.0;
        }
        return static_cast<double>(globalPhysicalX - physicalBounds.x) *
               static_cast<double>(logicalBounds.width) /
               static_cast<double>(physicalBounds.width);
    }

    [[nodiscard]] double globalPhysicalToLocalLogicalY(int globalPhysicalY) const noexcept {
        if (physicalBounds.height <= 0 || logicalBounds.height <= 0) {
            return 0.0;
        }
        return static_cast<double>(globalPhysicalY - physicalBounds.y) *
               static_cast<double>(logicalBounds.height) /
               static_cast<double>(physicalBounds.height);
    }
};

} // namespace aidiediepaste::core
