#pragma once

#include <string>

namespace aidiediepaste::platform {

enum class StartupStatus {
    Disabled,
    EnabledCurrentPath,
    EnabledDifferentPath,
};

struct StartupQueryResult {
    StartupStatus status = StartupStatus::Disabled;
    std::string registeredPath;
    bool disabledByTaskManager = false;
    std::string errorMessage;
};

struct StartupUpdateResult {
    bool ok = false;
    std::string errorMessage;
};

// Abstract boundary for opt-in, strictly per-user non-admin Windows startup registration.
class IStartupManager {
public:
    virtual ~IStartupManager() = default;

    [[nodiscard]] virtual StartupQueryResult queryStatus() const = 0;
    [[nodiscard]] virtual StartupUpdateResult setEnabled(bool enabled) = 0;
};

} // namespace aidiediepaste::platform
