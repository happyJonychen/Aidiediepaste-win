#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace aidiediepaste::platform {

struct ApplyUpdateOptions {
    std::filesystem::path sourceDir;
    std::filesystem::path targetDir;
    std::filesystem::path backupDir; // Optional override; defaults to <targetDir>\_update_backup_<pid>
    int maxIoRetries = 20;
    int retryDelayMs = 150;
};

struct ApplyUpdateOutcome {
    bool ok = false;
    bool rolledBack = false;
    std::filesystem::path backupDirUsed;
    std::string errorDetail;
};

struct PostUpdateLaunchInfo {
    std::filesystem::path cleanupRoot;
    std::filesystem::path backupDir;
    std::string updatedVersion;
    std::string updateFailedReason;
};

// Pure Win32/C++20 pre-GUI CLI mode handler.
// MUST be called at the very top of main() BEFORE constructing QApplication or SingleInstanceGuard.
// Parses arguments via GetCommandLineW() / CommandLineToArgvW() for lossless UTF-16 Unicode paths.
// Returns an exit code if `--apply-update` was handled; returns std::nullopt for normal app launch.
[[nodiscard]] std::optional<int> tryRunApplyUpdateCliMode();

// Parses post-update notification/cleanup flags via GetCommandLineW() for normal GUI startup.
[[nodiscard]] PostUpdateLaunchInfo parsePostUpdateCliFlags();

// Testable directory swap engine used by `--apply-update` AND unit-tested directly offline.
// Replaces ONLY files present in `opts.sourceDir` (strictly skipping `config/`), never deletes
// unrelated user files in `opts.targetDir`, and atomically restores `_update_backup_<pid>` on error.
// Optional `copyOverride` hook allows tests to inject deterministic mid-copy failure for rollback tests.
[[nodiscard]] ApplyUpdateOutcome applyPortableDirectoryUpdate(
    const ApplyUpdateOptions& opts,
    std::function<bool(const std::filesystem::path&, const std::filesystem::path&)> copyOverride = {});

} // namespace aidiediepaste::platform
