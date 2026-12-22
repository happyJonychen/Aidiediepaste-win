#pragma once

#include "platform/IUpdateService.h"

#include <atomic>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace aidiediepaste::platform {

struct ZipExtractResult {
    bool ok = false;
    std::filesystem::path stagedRootDir;
    UpdateErrorKind errorKind = UpdateErrorKind::None;
    std::string errorDetail;
};

// Native Windows updater using built-in WinHTTP (HTTPS + system proxy), Windows CNG BCrypt
// streaming SHA-256, and statically compiled MIT miniz in-process ZIP extraction.
class WinUpdateService final : public IUpdateService {
public:
    WinUpdateService() = default;
    ~WinUpdateService() override;

    WinUpdateService(const WinUpdateService&) = delete;
    WinUpdateService& operator=(const WinUpdateService&) = delete;

    [[nodiscard]] UpdateCheckResult checkLatestRelease(
        std::string_view currentVersion,
        const std::atomic_bool& cancelFlag) override;

    [[nodiscard]] bool isInstallDirectoryWritable(
        const std::filesystem::path& installDir,
        std::string& reasonOut) override;

    [[nodiscard]] UpdateStageResult downloadVerifyAndStage(
        const core::UpdateReleaseInfo& release,
        const std::atomic_bool& cancelFlag,
        ProgressCallback onProgress) override;

    [[nodiscard]] UpdateLaunchResult launchStagedUpdater(
        const UpdateStageResult& staged,
        const std::filesystem::path& targetDir,
        std::uint32_t currentPid) override;

    void cleanupStaleTempUpdates(
        const std::filesystem::path& explicitCleanupDir,
        const std::filesystem::path& explicitBackupDir) override;

    void cancelActiveRequests(const std::atomic_bool* cancelFlag = nullptr) noexcept override;

    // Directly testable offline helpers (Windows CNG BCrypt SHA-256 & Unicode-safe miniz extract).
    [[nodiscard]] static std::optional<std::string> computeFileSha256Hex(
        const std::filesystem::path& filePath,
        const std::atomic_bool* cancelFlag = nullptr,
        std::string* errorDetailOut = nullptr);

    [[nodiscard]] static ZipExtractResult extractPortableZipSecurely(
        const std::filesystem::path& zipPath,
        const std::filesystem::path& extractDir,
        const std::atomic_bool* cancelFlag = nullptr);

    [[nodiscard]] static std::filesystem::path defaultUpdateTempRoot();

private:
    struct ActiveHandleSlot {
        void* handle = nullptr;
        const std::atomic_bool* cancelFlag = nullptr;
    };

    void registerActiveHandle(ActiveHandleSlot* slot) noexcept;
    void unregisterAndCloseHandle(ActiveHandleSlot* slot) noexcept;

    std::mutex activeHandlesMutex_;
    std::vector<ActiveHandleSlot*> activeHandles_;
};

} // namespace aidiediepaste::platform
