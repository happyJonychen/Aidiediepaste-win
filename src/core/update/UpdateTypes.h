#pragma once

#include <cstdint>
#include <string>

namespace aidiediepaste::core {

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool isPrerelease = false;

    [[nodiscard]] constexpr bool operator==(const SemVer& other) const noexcept = default;
};

struct UpdateReleaseInfo {
    std::string version;
    std::string tagName;
    std::string releasePageUrl;
    std::string releaseNotesMarkdown;
    std::string zipAssetName;
    std::string zipDownloadUrl;
    std::uint64_t zipSizeBytes = 0;
    std::string sha256SumsUrl;
};

enum class ReleaseJsonParseStatus {
    Ok,
    InvalidJson,
    SkippedDraftOrPrerelease,
    InvalidVersionTag,
    MissingPortableZipAsset,
    MissingSha256SumsAsset,
    DisallowedAssetUrl,
};

struct ReleaseJsonParseResult {
    ReleaseJsonParseStatus status = ReleaseJsonParseStatus::InvalidJson;
    UpdateReleaseInfo release;
    std::string errorDetail;
};

} // namespace aidiediepaste::core
