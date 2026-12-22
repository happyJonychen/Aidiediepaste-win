#include "core/update/UpdateUtils.h"

#include "core/version/AppInfo.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <limits>
#include <vector>

namespace aidiediepaste::core {
namespace {

constexpr std::size_t kMaxReleaseNotesBytes = 64U * 1024U;

[[nodiscard]] constexpr bool isAsciiSpace(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

[[nodiscard]] constexpr char toAsciiLower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] constexpr bool isHexDigit(char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

[[nodiscard]] std::string_view trimAscii(std::string_view sv) noexcept {
    while (!sv.empty() && isAsciiSpace(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && isAsciiSpace(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] bool equalsAsciiIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (toAsciiLower(a[i]) != toAsciiLower(b[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool startsWithAsciiIgnoreCase(std::string_view sv, std::string_view prefix) noexcept {
    if (sv.size() < prefix.size()) {
        return false;
    }
    return equalsAsciiIgnoreCase(sv.substr(0, prefix.size()), prefix);
}

[[nodiscard]] bool endsWithAsciiIgnoreCase(std::string_view sv, std::string_view suffix) noexcept {
    if (sv.size() < suffix.size()) {
        return false;
    }
    return equalsAsciiIgnoreCase(sv.substr(sv.size() - suffix.size()), suffix);
}

[[nodiscard]] bool parseNonNegativeInt(std::string_view sv, int& out) noexcept {
    if (sv.empty()) {
        return false;
    }
    for (const char c : sv) {
        if (c < '0' || c > '9') {
            return false;
        }
    }
    int value = 0;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), value);
    if (ec != std::errc{} || ptr != sv.data() + sv.size() || value < 0) {
        return false;
    }
    out = value;
    return true;
}

[[nodiscard]] bool isWindowsReservedDeviceName(std::string_view segment) noexcept {
    // Windows treats reserved names with any extension (e.g. "CON.txt") as device names too.
    const std::size_t dotPos = segment.find('.');
    const std::string_view stem = (dotPos == std::string_view::npos) ? segment : segment.substr(0, dotPos);

    static constexpr std::array<std::string_view, 22> kReserved = {
        "CON", "PRN", "AUX", "NUL",
        "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
        "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
    };
    for (const std::string_view r : kReserved) {
        if (equalsAsciiIgnoreCase(stem, r)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::string_view extractBasename(std::string_view path) noexcept {
    const std::size_t pos = path.find_last_of("/\\");
    return (pos == std::string_view::npos) ? path : path.substr(pos + 1);
}

} // namespace

std::string normalizeVersionTag(std::string_view raw) {
    std::string_view sv = trimAscii(raw);
    if (!sv.empty() && (sv.front() == 'v' || sv.front() == 'V')) {
        sv.remove_prefix(1);
    }
    return std::string(sv);
}

std::optional<SemVer> parseSemVer(std::string_view raw) {
    std::string_view sv = trimAscii(raw);
    if (sv.empty()) {
        return std::nullopt;
    }
    if (sv.front() == 'v' || sv.front() == 'V') {
        sv.remove_prefix(1);
    }
    if (sv.empty()) {
        return std::nullopt;
    }

    // Strip optional +build metadata first.
    if (const std::size_t plusPos = sv.find('+'); plusPos != std::string_view::npos) {
        if (plusPos + 1U >= sv.size()) {
            return std::nullopt;
        }
        sv = sv.substr(0, plusPos);
    }

    // Detect optional -prerelease suffix.
    bool isPrerelease = false;
    if (const std::size_t dashPos = sv.find('-'); dashPos != std::string_view::npos) {
        if (dashPos + 1U >= sv.size()) {
            return std::nullopt;
        }
        isPrerelease = true;
        sv = sv.substr(0, dashPos);
    }

    const std::size_t dot1 = sv.find('.');
    if (dot1 == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t dot2 = sv.find('.', dot1 + 1U);
    if (dot2 == std::string_view::npos || sv.find('.', dot2 + 1U) != std::string_view::npos) {
        return std::nullopt;
    }

    SemVer ver{};
    ver.isPrerelease = isPrerelease;
    if (!parseNonNegativeInt(sv.substr(0, dot1), ver.major) ||
        !parseNonNegativeInt(sv.substr(dot1 + 1U, dot2 - dot1 - 1U), ver.minor) ||
        !parseNonNegativeInt(sv.substr(dot2 + 1U), ver.patch)) {
        return std::nullopt;
    }
    return ver;
}

std::string formatSemVer(const SemVer& v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
}

bool isNewerStableVersion(const SemVer& current, const SemVer& candidate) noexcept {
    if (candidate.isPrerelease) {
        return false;
    }
    if (candidate.major != current.major) {
        return candidate.major > current.major;
    }
    if (candidate.minor != current.minor) {
        return candidate.minor > current.minor;
    }
    if (candidate.patch != current.patch) {
        return candidate.patch > current.patch;
    }
    // Stable X.Y.Z beats prerelease X.Y.Z-rc.1 per SemVer 2.0.0.
    return current.isPrerelease;
}

bool isAllowedUpdateDownloadUrl(std::string_view url) noexcept {
    if (url.empty() || url.size() > 4096U) {
        return false;
    }
    for (const char c : url) {
        const auto uc = static_cast<unsigned char>(c);
        if (uc <= 0x20U || uc == 0x7FU) {
            return false;
        }
    }

    constexpr std::string_view kHttpsPrefix = "https://";
    if (!startsWithAsciiIgnoreCase(url, kHttpsPrefix)) {
        return false;
    }

    const std::string_view afterScheme = url.substr(kHttpsPrefix.size());
    const std::size_t authorityEnd = afterScheme.find_first_of("/?#");
    const std::string_view authority =
        (authorityEnd == std::string_view::npos) ? afterScheme : afterScheme.substr(0, authorityEnd);

    if (authority.empty()) {
        return false;
    }
    // Reject embedded credentials (user:pass@host) or backslashes.
    if (authority.find('@') != std::string_view::npos ||
        authority.find('\\') != std::string_view::npos) {
        return false;
    }

    std::string_view host = authority;
    if (const std::size_t colonPos = authority.find(':'); colonPos != std::string_view::npos) {
        host = authority.substr(0, colonPos);
        const std::string_view port = authority.substr(colonPos + 1U);
        if (port != "443") {
            return false;
        }
    }

    if (host.empty()) {
        return false;
    }

    static constexpr std::array<std::string_view, 5> kAllowedHosts = {
        "api.github.com",
        "github.com",
        "objects.githubusercontent.com",
        "release-assets.githubusercontent.com",
        "github-releases.githubusercontent.com",
    };

    for (const std::string_view allowed : kAllowedHosts) {
        if (equalsAsciiIgnoreCase(host, allowed)) {
            return true;
        }
    }
    return false;
}

ReleaseJsonParseResult parseGitHubLatestReleaseJson(std::string_view jsonUtf8) {
    ReleaseJsonParseResult result;

    QJsonParseError parseError{};
    const QByteArray bytes(jsonUtf8.data(), static_cast<qsizetype>(jsonUtf8.size()));
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        result.status = ReleaseJsonParseStatus::InvalidJson;
        result.errorDetail = parseError.errorString().toStdString();
        return result;
    }

    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("draft")).toBool(false) ||
        root.value(QStringLiteral("prerelease")).toBool(false)) {
        result.status = ReleaseJsonParseStatus::SkippedDraftOrPrerelease;
        result.errorDetail = "Release is marked as draft or prerelease.";
        return result;
    }

    const std::string tagName = root.value(QStringLiteral("tag_name")).toString().trimmed().toStdString();
    const auto parsedVer = parseSemVer(tagName);
    if (!parsedVer.has_value()) {
        result.status = ReleaseJsonParseStatus::InvalidVersionTag;
        result.errorDetail = "Invalid tag_name: " + tagName;
        return result;
    }
    if (parsedVer->isPrerelease) {
        result.status = ReleaseJsonParseStatus::SkippedDraftOrPrerelease;
        result.errorDetail = "Tag denotes a prerelease: " + tagName;
        return result;
    }

    const std::string canonicalVer = formatSemVer(*parsedVer);
    std::string htmlUrl = root.value(QStringLiteral("html_url")).toString().trimmed().toStdString();
    if (!isAllowedUpdateDownloadUrl(htmlUrl)) {
        htmlUrl = std::string(kGitHubReleasesPageUrl);
    }

    std::string body = root.value(QStringLiteral("body")).toString().toStdString();
    if (body.size() > kMaxReleaseNotesBytes) {
        body.resize(kMaxReleaseNotesBytes);
        // Trim any broken trailing UTF-8 continuation bytes.
        while (!body.empty() && (static_cast<unsigned char>(body.back()) & 0xC0U) == 0x80U) {
            body.pop_back();
        }
        if (!body.empty() && (static_cast<unsigned char>(body.back()) & 0x80U) != 0U) {
            body.pop_back();
        }
    }

    const std::string expectedZipName = "Aidiediepaste-" + canonicalVer + "-win64-portable.zip";
    bool foundExactZip = false;
    bool foundAnyPortableZip = false;
    std::string zipName;
    std::string zipUrl;
    std::uint64_t zipSize = 0;

    bool foundShaSums = false;
    std::string shaSumsUrl;

    const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
    for (const QJsonValue& val : assets) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject asset = val.toObject();
        const std::string name = asset.value(QStringLiteral("name")).toString().trimmed().toStdString();
        const std::string downloadUrl =
            asset.value(QStringLiteral("browser_download_url")).toString().trimmed().toStdString();
        const qint64 rawSize = asset.value(QStringLiteral("size")).toInteger(0);
        const std::uint64_t sizeBytes = rawSize > 0 ? static_cast<std::uint64_t>(rawSize) : 0U;

        if (equalsAsciiIgnoreCase(name, "SHA256SUMS.txt")) {
            if (!isAllowedUpdateDownloadUrl(downloadUrl)) {
                result.status = ReleaseJsonParseStatus::DisallowedAssetUrl;
                result.errorDetail = "Disallowed SHA256SUMS.txt URL: " + downloadUrl;
                return result;
            }
            foundShaSums = true;
            shaSumsUrl = downloadUrl;
            continue;
        }

        const bool isExact = equalsAsciiIgnoreCase(name, expectedZipName);
        const bool isPortableFallback =
            startsWithAsciiIgnoreCase(name, "Aidiediepaste-") &&
            endsWithAsciiIgnoreCase(name, "-win64-portable.zip");

        if (isExact || (!foundExactZip && !foundAnyPortableZip && isPortableFallback)) {
            if (!isAllowedUpdateDownloadUrl(downloadUrl)) {
                result.status = ReleaseJsonParseStatus::DisallowedAssetUrl;
                result.errorDetail = "Disallowed portable ZIP URL: " + downloadUrl;
                return result;
            }
            foundExactZip = isExact;
            foundAnyPortableZip = true;
            zipName = name;
            zipUrl = downloadUrl;
            zipSize = sizeBytes;
        }
    }

    if (!foundAnyPortableZip) {
        result.status = ReleaseJsonParseStatus::MissingPortableZipAsset;
        result.errorDetail = "Expected asset not found: " + expectedZipName;
        return result;
    }
    if (!foundShaSums) {
        result.status = ReleaseJsonParseStatus::MissingSha256SumsAsset;
        result.errorDetail = "Expected asset not found: SHA256SUMS.txt";
        return result;
    }

    result.status = ReleaseJsonParseStatus::Ok;
    result.release = UpdateReleaseInfo{
        .version = canonicalVer,
        .tagName = tagName,
        .releasePageUrl = std::move(htmlUrl),
        .releaseNotesMarkdown = std::move(body),
        .zipAssetName = std::move(zipName),
        .zipDownloadUrl = std::move(zipUrl),
        .zipSizeBytes = zipSize,
        .sha256SumsUrl = std::move(shaSumsUrl),
    };
    return result;
}

std::optional<std::string> parseSha256SumsText(std::string_view text,
                                               std::string_view targetAssetName) {
    if (targetAssetName.empty()) {
        return std::nullopt;
    }

    // Strip optional UTF-8 BOM.
    if (text.size() >= 3U &&
        static_cast<unsigned char>(text[0]) == 0xEFU &&
        static_cast<unsigned char>(text[1]) == 0xBBU &&
        static_cast<unsigned char>(text[2]) == 0xBFU) {
        text.remove_prefix(3U);
    }

    const std::string_view targetBase = extractBasename(trimAscii(targetAssetName));

    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t lineEnd = text.find('\n', pos);
        if (lineEnd == std::string_view::npos) {
            lineEnd = text.size();
        }
        std::string_view line = text.substr(pos, lineEnd - pos);
        pos = (lineEnd < text.size()) ? lineEnd + 1U : text.size();

        line = trimAscii(line);
        if (line.empty() || line.front() == '#') {
            continue;
        }

        if (line.size() <= 64U) {
            continue;
        }
        const std::string_view hashPart = line.substr(0, 64U);
        bool validHex = true;
        for (const char c : hashPart) {
            if (!isHexDigit(c)) {
                validHex = false;
                break;
            }
        }
        if (!validHex) {
            continue;
        }

        // Require at least one ASCII space/tab separating hash and filename.
        if (!isAsciiSpace(line[64U])) {
            continue;
        }
        std::string_view filePart = trimAscii(line.substr(64U));
        if (!filePart.empty() && filePart.front() == '*') {
            filePart.remove_prefix(1U);
            filePart = trimAscii(filePart);
        }
        if (filePart.empty()) {
            continue;
        }

        // Compare both exact cleaned filename and basename (supports "./Aidiediepaste-....zip").
        std::string_view cleanedFile = filePart;
        if (cleanedFile.size() >= 2U && cleanedFile[0] == '.' &&
            (cleanedFile[1] == '/' || cleanedFile[1] == '\\')) {
            cleanedFile.remove_prefix(2U);
        }

        if (equalsAsciiIgnoreCase(cleanedFile, targetAssetName) ||
            equalsAsciiIgnoreCase(extractBasename(cleanedFile), targetBase)) {
            std::string normalizedHash(64U, '0');
            for (std::size_t i = 0; i < 64U; ++i) {
                normalizedHash[i] = toAsciiLower(hashPart[i]);
            }
            return normalizedHash;
        }
    }

    return std::nullopt;
}

std::optional<std::string> validateZipEntryRelativePath(std::string_view entryName) {
    if (entryName.empty() || entryName.size() > 1024U) {
        return std::nullopt;
    }

    // Reject NUL, control characters, and colons (drive letters & NTFS Alternate Data Streams).
    for (const char c : entryName) {
        const auto uc = static_cast<unsigned char>(c);
        if (uc < 0x20U || uc == 0x7FU || c == ':') {
            return std::nullopt;
        }
    }

    // Reject leading slash or backslash (absolute paths & UNC paths).
    if (entryName.front() == '/' || entryName.front() == '\\') {
        return std::nullopt;
    }

    // Strip a single trailing directory separator if present (ZIP directory entries end with '/').
    std::string_view trimmed = entryName;
    if (trimmed.back() == '/' || trimmed.back() == '\\') {
        trimmed.remove_suffix(1U);
    }
    if (trimmed.empty()) {
        return std::nullopt;
    }

    std::string normalized;
    normalized.reserve(trimmed.size());

    std::size_t segStart = 0;
    while (segStart <= trimmed.size()) {
        std::size_t sep = trimmed.find_first_of("/\\", segStart);
        if (sep == std::string_view::npos) {
            sep = trimmed.size();
        }
        const std::string_view segment = trimmed.substr(segStart, sep - segStart);
        if (segment.empty() || segment == "." || segment == "..") {
            return std::nullopt;
        }
        // Windows forbids trailing spaces or dots in path components and reserved device names.
        if (segment.back() == ' ' || segment.back() == '.') {
            return std::nullopt;
        }
        if (isWindowsReservedDeviceName(segment)) {
            return std::nullopt;
        }

        if (!normalized.empty()) {
            normalized.push_back('/');
        }
        normalized.append(segment);

        if (sep == trimmed.size()) {
            break;
        }
        segStart = sep + 1U;
    }

    if (normalized.empty()) {
        return std::nullopt;
    }
    return normalized;
}

bool isProtectedPortableRelativePath(std::string_view relPath) noexcept {
    while (!relPath.empty() && (relPath.front() == '/' || relPath.front() == '\\')) {
        relPath.remove_prefix(1U);
    }
    if (relPath.empty()) {
        return false;
    }
    const std::size_t sep = relPath.find_first_of("/\\");
    const std::string_view firstSeg =
        (sep == std::string_view::npos) ? relPath : relPath.substr(0, sep);
    return equalsAsciiIgnoreCase(firstSeg, "config");
}

std::string formatByteSize(std::uint64_t bytes) {
    char buf[64]{};
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = 1024.0 * 1024.0;
    constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
    const double val = static_cast<double>(bytes);
    if (val >= kGiB) {
        std::snprintf(buf, sizeof(buf), "%.2f GB", val / kGiB);
    } else if (val >= kMiB) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", val / kMiB);
    } else if (val >= kKiB) {
        std::snprintf(buf, sizeof(buf), "%.0f KB", val / kKiB);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return std::string(buf);
}

} // namespace aidiediepaste::core
