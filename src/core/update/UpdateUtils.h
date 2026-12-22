#pragma once

#include "core/update/UpdateTypes.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace aidiediepaste::core {

// Strips surrounding ASCII whitespace and an optional single leading 'v' or 'V'.
[[nodiscard]] std::string normalizeVersionTag(std::string_view raw);

// Parses "X.Y.Z", "vX.Y.Z", optional "-prerelease", and optional "+build".
[[nodiscard]] std::optional<SemVer> parseSemVer(std::string_view raw);

// Formats canonical "MAJOR.MINOR.PATCH" string.
[[nodiscard]] std::string formatSemVer(const SemVer& v);

// Returns true iff `candidate` is a non-prerelease version strictly newer than `current`
// (also treats stable X.Y.Z as newer than prerelease X.Y.Z-rc.1).
[[nodiscard]] bool isNewerStableVersion(const SemVer& current, const SemVer& candidate) noexcept;

// Enforces HTTPS-only and strict exact match against official GitHub release hosts:
// api.github.com, github.com, objects.githubusercontent.com,
// release-assets.githubusercontent.com, github-releases.githubusercontent.com.
[[nodiscard]] bool isAllowedUpdateDownloadUrl(std::string_view url) noexcept;

// Parses the GitHub Releases `/releases/latest` JSON payload and validates asset URLs.
[[nodiscard]] ReleaseJsonParseResult parseGitHubLatestReleaseJson(std::string_view jsonUtf8);

// Parses a SHA256SUMS.txt payload (handling UTF-8 BOM, CRLF, comments, `<hex>  <file>`
// and `<hex> *<file>`) and returns the canonical lowercase 64-char hex digest matching
// `targetAssetName` (case-insensitive), or std::nullopt if absent/malformed.
[[nodiscard]] std::optional<std::string> parseSha256SumsText(std::string_view text,
                                                             std::string_view targetAssetName);

// Strict Zip-Slip guard for ZIP archive entry names.
// Returns a normalized forward-slash relative path if safe, or std::nullopt on any violation
// (empty, NUL/control bytes, leading slash/UNC, drive letters/ADS ':', '.'/'..' segments,
// empty segments, trailing space/dot, or Windows reserved device names).
[[nodiscard]] std::optional<std::string> validateZipEntryRelativePath(std::string_view entryName);

// Returns true if `relPath` is `config` or lives inside `config/` (case-insensitive).
[[nodiscard]] bool isProtectedPortableRelativePath(std::string_view relPath) noexcept;

// Formats a byte count cleanly for UI readouts (e.g., "35.2 MB", "640 KB", "512 B").
[[nodiscard]] std::string formatByteSize(std::uint64_t bytes);

} // namespace aidiediepaste::core
