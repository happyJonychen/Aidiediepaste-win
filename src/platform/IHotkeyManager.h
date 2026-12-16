#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <string_view>

namespace aidiediepaste::platform {

struct HotkeyRegistrationResult {
    bool ok = false;
    bool conflict = false;
    std::string errorMessage;
};

// Abstract boundary for system-wide global hotkey registration.
class IHotkeyManager {
public:
    using TriggerTimePoint = std::chrono::steady_clock::time_point;
    using Callback = std::function<void(TriggerTimePoint)>;

    virtual ~IHotkeyManager() = default;

    [[nodiscard]] virtual HotkeyRegistrationResult registerHotkey(
        int id,
        std::string_view shortcutText,
        Callback callback) = 0;

    virtual void unregisterHotkey(int id) = 0;
    virtual void unregisterAll() = 0;
};

} // namespace aidiediepaste::platform
