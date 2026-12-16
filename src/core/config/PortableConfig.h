#pragma once

#include <filesystem>
#include <string>

namespace aidiediepaste::core {

struct ConfigLocation {
    std::filesystem::path configDir;
    std::filesystem::path settingsFile;
    bool usingFallback = false;
    std::string fallbackReason;
};

// Resolves portable configuration storage:
// 1. Uses <executableDir>/config/settings.ini whenever writable.
// 2. Falls back to <userFallbackAppDir>/config/settings.ini if <executableDir>
//    is read-only or cannot be written to, populating fallbackReason.
[[nodiscard]] ConfigLocation resolveConfigLocation(
    const std::filesystem::path& executableDir,
    const std::filesystem::path& userFallbackAppDir);

} // namespace aidiediepaste::core
