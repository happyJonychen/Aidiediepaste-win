#pragma once

#include <cstdint>

namespace aidiediepaste::platform {

// Abstract boundary for always-on-top pin window Win32 styling helpers.
class IPinWindowHelper {
public:
    virtual ~IPinWindowHelper() = default;

    // Ensures the native window stays always-on-top and hidden from taskbar & Alt+Tab.
    virtual void applyPinWindowStyles(std::uintptr_t nativeWinId) = 0;
};

} // namespace aidiediepaste::platform
