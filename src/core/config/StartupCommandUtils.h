#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace aidiediepaste::core {

// Safely wraps a Windows executable path in double quotes for HKCU\...\Run REG_SZ.
// Trims surrounding ASCII whitespace and avoids double-quoting if already wrapped.
// Returns an empty string if the trimmed path is empty.
[[nodiscard]] std::string formatStartupCommand(std::string_view exePath);

// Extracts the executable path from a Windows Run REG_SZ command string.
// Handles quoted paths with or without trailing arguments, unquoted paths without
// spaces, unquoted paths with spaces terminating at .exe, and malformed unclosed quotes.
[[nodiscard]] std::string extractStartupExecutablePath(std::string_view regCommand);

// Compares two Windows executable paths with '/' -> '\' normalization, redundant
// separator collapsing (preserving leading UNC '\\'), optional '\\?\' / '\\?\UNC\'
// prefix stripping, and ASCII case-insensitive comparison. Returns false if either path is empty.
[[nodiscard]] bool isSameWindowsExecutablePath(std::string_view lhs, std::string_view rhs);

// Interprets the REG_BINARY value stored under
// HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run.
// Windows encodes enabled states with an even byte 0 (e.g. 0x02, 0x06) and
// Task Manager disabled states with an odd byte 0 (e.g. 0x03, 0x01, 0x07).
[[nodiscard]] bool isStartupApprovedBinaryDisabled(
    std::span<const std::uint8_t> data) noexcept;

} // namespace aidiediepaste::core
