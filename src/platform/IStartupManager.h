#pragma once

#include <string>

namespace aidiediepaste::platform {

enum class StartupStatus {
    Disabled,
    EnabledCurrentPath,
    EnabledDifferentPath,
};

enum class StartupErrorKind {
    None,
    ExePathFailed,
    ExePathTooLong,
    FormatCommandFailed,
    RegistryOpenFailed,
    RegistryQueryFailed,
    RegistryReadFailed,
    RegistrySaveFailed,
    RegistryRemoveFailed,
};

struct StartupQueryResult {
    StartupStatus status = StartupStatus::Disabled;
    std::string registeredPath;
    bool registeredPathNonString = false;
    bool disabledByTaskManager = false;
    StartupErrorKind errorKind = StartupErrorKind::None;
    std::string systemErrorDetail;
    std::string errorMessage;
};

struct StartupUpdateResult {
    bool ok = false;
    StartupErrorKind errorKind = StartupErrorKind::None;
    std::string systemErrorDetail;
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
