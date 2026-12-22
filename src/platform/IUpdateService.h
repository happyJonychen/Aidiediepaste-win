#pragma once

#include "core/update/UpdateTypes.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace aidiediepaste::platform {

enum class UpdateErrorKind {
    None,
    Cancelled,
    NetworkUnavailable,
    Timeout,
    HttpError,
    RateLimited,
    DisallowedUrl,
    TooManyRedirects,
    ParseError,
    MissingAsset,
    Sha256Mismatch,
    ExtractionFailed,
    ZipSlipDetected,
    InvalidPackageLayout,
    InstallDirReadOnly,
    LaunchHelperFailed,
    IoError,
};

enum class UpdateStagePhase {
    FetchingChecksums,
    DownloadingZip,
    VerifyingSha256,
    ExtractingZip,
};

struct UpdateCheckResult {
    bool ok = false;
    bool updateAvailable = false;
    core::UpdateReleaseInfo release;
    UpdateErrorKind errorKind = UpdateErrorKind::None;
    int httpStatusCode = 0;
    std::string errorDetail;
};

struct UpdateDownloadProgress {
    UpdateStagePhase phase = UpdateStagePhase::FetchingChecksums;
    std::uint64_t bytesReceived = 0;
    std::uint64_t totalBytes = 0;
};

struct UpdateStageResult {
    bool ok = false;
    std::filesystem::path stagedRootDir;
    std::filesystem::path cleanupRootDir;
    std::string version;
    UpdateErrorKind errorKind = UpdateErrorKind::None;
    int httpStatusCode = 0;
    std::string errorDetail;
};

struct UpdateLaunchResult {
    bool ok = false;
    UpdateErrorKind errorKind = UpdateErrorKind::None;
    std::string errorDetail;
};

// Native platform abstraction for HTTPS update checks, streaming download + SHA-256 verification,
// Zip-Slip-guarded extraction, and launching the staged self-update applier.
// Strictly header-clean (zero <windows.h> or Qt Widgets dependencies).
class IUpdateService {
public:
    using ProgressCallback = std::function<void(const UpdateDownloadProgress&)>;

    virtual ~IUpdateService() = default;

    [[nodiscard]] virtual UpdateCheckResult checkLatestRelease(
        std::string_view currentVersion,
        const std::atomic_bool& cancelFlag) = 0;

    [[nodiscard]] virtual bool isInstallDirectoryWritable(
        const std::filesystem::path& installDir,
        std::string& reasonOut) = 0;

    [[nodiscard]] virtual UpdateStageResult downloadVerifyAndStage(
        const core::UpdateReleaseInfo& release,
        const std::atomic_bool& cancelFlag,
        ProgressCallback onProgress) = 0;

    [[nodiscard]] virtual UpdateLaunchResult launchStagedUpdater(
        const UpdateStageResult& staged,
        const std::filesystem::path& targetDir,
        std::uint32_t currentPid) = 0;

    virtual void cleanupStaleTempUpdates(
        const std::filesystem::path& explicitCleanupDir,
        const std::filesystem::path& explicitBackupDir) = 0;

    // Immediately aborts any in-flight HTTP request handles associated with `cancelFlag`
    // (or all active requests when `cancelFlag == nullptr`) so Cancel and app exit never stall.
    virtual void cancelActiveRequests(const std::atomic_bool* cancelFlag = nullptr) noexcept = 0;
};

} // namespace aidiediepaste::platform
