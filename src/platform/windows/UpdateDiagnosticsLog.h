#pragma once

#include <filesystem>
#include <string_view>

namespace aidiediepaste::platform {

// Returns %TEMP%\Aidiediepaste\update\updater.log (empty path if %TEMP% cannot be resolved).
[[nodiscard]] std::filesystem::path defaultUpdateDiagnosticsLogPath();

// Truncates/overwrites updater.log at the start of a new update attempt and records the initial
// timestamped status line (never logs secrets or URL query strings).
void resetUpdateDiagnosticsLog(std::string_view message) noexcept;

// Appends one timestamped diagnostic line to updater.log (strictly bounded at 256 KiB,
// flushed and closed immediately so no file handle stays open across processes).
void appendUpdateDiagnosticsLog(std::string_view message) noexcept;

} // namespace aidiediepaste::platform
