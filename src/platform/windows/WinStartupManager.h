#pragma once

#include "platform/IStartupManager.h"

namespace aidiediepaste::platform {

// Strictly per-user, non-admin Windows startup manager using
// HKCU\Software\Microsoft\Windows\CurrentVersion\Run (value name "Aidiediepaste").
// Performs zero Registry work in its constructor; live Registry queries and writes
// happen only when explicitly requested by SettingsDialog.
class WinStartupManager final : public IStartupManager {
public:
    WinStartupManager() = default;
    ~WinStartupManager() override = default;

    [[nodiscard]] StartupQueryResult queryStatus() const override;
    [[nodiscard]] StartupUpdateResult setEnabled(bool enabled) override;
};

} // namespace aidiediepaste::platform
