#include "core/config/PortableConfig.h"

#include <chrono>
#include <fstream>
#include <system_error>

namespace aidiediepaste::core {
namespace {

constexpr auto kConfigSubdir = "config";
constexpr auto kSettingsFileName = "settings.ini";

bool isWritableConfigDir(const std::filesystem::path& configDir,
                         const std::filesystem::path& settingsFile,
                         std::string& failureReason) {
    std::error_code ec;
    const bool exists = std::filesystem::exists(configDir, ec);
    if (ec) {
        failureReason = "Unable to inspect portable config directory: " + ec.message();
        return false;
    }

    if (exists) {
        if (!std::filesystem::is_directory(configDir, ec) || ec) {
            failureReason = "Portable config path exists but is not a directory.";
            return false;
        }
    } else {
        std::filesystem::create_directories(configDir, ec);
        if (ec) {
            failureReason = "Unable to create portable config directory: " + ec.message();
            return false;
        }
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path probePath =
        configDir / (".aidiediepaste_write_probe_" + std::to_string(stamp) + ".tmp");

    {
        std::ofstream probe(probePath, std::ios::binary | std::ios::trunc);
        if (!probe.is_open()) {
            failureReason = "Portable config directory is not writable.";
            return false;
        }
        probe.put('1');
        probe.flush();
        if (!probe.good()) {
            failureReason = "Failed while writing probe file to portable config directory.";
            return false;
        }
    }

    std::error_code removeEc;
    std::filesystem::remove(probePath, removeEc);

    if (std::filesystem::exists(settingsFile, ec) && !ec) {
        if (!std::filesystem::is_regular_file(settingsFile, ec) || ec) {
            failureReason = "Portable settings.ini path exists but is not a regular file.";
            return false;
        }
        std::fstream existingSettings(settingsFile,
                                      std::ios::in | std::ios::out | std::ios::binary);
        if (!existingSettings.is_open()) {
            failureReason = "Existing portable settings.ini is read-only or inaccessible.";
            return false;
        }
    }

    return true;
}

} // namespace

ConfigLocation resolveConfigLocation(const std::filesystem::path& executableDir,
                                     const std::filesystem::path& userFallbackAppDir) {
    const std::filesystem::path portableDir = executableDir / kConfigSubdir;
    const std::filesystem::path portableSettings = portableDir / kSettingsFileName;

    std::string failureReason;
    if (isWritableConfigDir(portableDir, portableSettings, failureReason)) {
        return ConfigLocation{
            .configDir = portableDir,
            .settingsFile = portableSettings,
            .usingFallback = false,
            .fallbackReason = {},
        };
    }

    const std::filesystem::path fallbackDir = userFallbackAppDir / kConfigSubdir;
    const std::filesystem::path fallbackSettings = fallbackDir / kSettingsFileName;

    std::error_code ec;
    std::filesystem::create_directories(fallbackDir, ec);

    return ConfigLocation{
        .configDir = fallbackDir,
        .settingsFile = fallbackSettings,
        .usingFallback = true,
        .fallbackReason = std::move(failureReason),
    };
}

} // namespace aidiediepaste::core
