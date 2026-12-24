#include "platform/windows/PortableUpdateApplier.h"

#include "core/update/UpdateUtils.h"
#include "platform/windows/UpdateDiagnosticsLog.h"

#include <chrono>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <windows.h>
#include <shellapi.h>

namespace aidiediepaste::platform {
namespace {

std::string wideToUtf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::wstring quoteWindowsCommandLineArg(const std::wstring& arg) {
    if (arg.empty()) {
        return L"\"\"";
    }
    if (arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return arg;
    }

    std::wstring out;
    out.push_back(L'"');
    for (auto it = arg.begin(); ; ++it) {
        std::size_t numBackslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++numBackslashes;
        }
        if (it == arg.end()) {
            out.append(numBackslashes * 2U, L'\\');
            break;
        }
        if (*it == L'"') {
            out.append(numBackslashes * 2U + 1U, L'\\');
            out.push_back(L'"');
        } else {
            out.append(numBackslashes, L'\\');
            out.push_back(*it);
        }
    }
    out.push_back(L'"');
    return out;
}

std::vector<std::wstring> parseCurrentCommandLineArgs() {
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr || argc <= 0) {
        return {};
    }
    std::vector<std::wstring> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    ::LocalFree(argv);
    return args;
}

bool isTransientLockError(DWORD err) noexcept {
    return err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION ||
           err == ERROR_ACCESS_DENIED;
}

bool moveFileWithRetry(const std::filesystem::path& from,
                       const std::filesystem::path& to,
                       int maxRetries,
                       int retryDelayMs,
                       DWORD& lastErrOut) {
    lastErrOut = ERROR_SUCCESS;
    for (int attempt = 0; attempt <= maxRetries; ++attempt) {
        if (::MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            return true;
        }
        lastErrOut = ::GetLastError();
        if (!isTransientLockError(lastErrOut) || attempt == maxRetries) {
            return false;
        }
        if (retryDelayMs > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(retryDelayMs));
        }
    }
    return false;
}

bool copyFileWithRetry(
    const std::filesystem::path& from,
    const std::filesystem::path& to,
    int maxRetries,
    int retryDelayMs,
    const std::function<bool(const std::filesystem::path&, const std::filesystem::path&)>& copyOverride,
    DWORD& lastErrOut) {
    lastErrOut = ERROR_SUCCESS;
    for (int attempt = 0; attempt <= maxRetries; ++attempt) {
        if (copyOverride) {
            if (copyOverride(from, to)) {
                return true;
            }
            lastErrOut = ERROR_WRITE_FAULT;
            return false;
        }
        if (::CopyFileW(from.c_str(), to.c_str(), FALSE)) {
            return true;
        }
        lastErrOut = ::GetLastError();
        if (!isTransientLockError(lastErrOut) || attempt == maxRetries) {
            return false;
        }
        if (retryDelayMs > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(retryDelayMs));
        }
    }
    return false;
}

bool waitForProcessExitCleanly(DWORD oldPid) {
    if (oldPid == 0 || oldPid == ::GetCurrentProcessId()) {
        appendUpdateDiagnosticsLog("applier_wait_pid skipped pid=" + std::to_string(oldPid));
        return true;
    }

    const auto waitStart = std::chrono::steady_clock::now();
    HANDLE hProc = ::OpenProcess(SYNCHRONIZE, FALSE, oldPid);
    if (hProc == nullptr) {
        const DWORD err = ::GetLastError();
        // Safeguard 3: ERROR_INVALID_PARAMETER means the old PID has already exited — proceed cleanly!
        if (err == ERROR_INVALID_PARAMETER) {
            appendUpdateDiagnosticsLog("applier_wait_pid already_exited pid=" +
                                       std::to_string(oldPid));
            return true;
        }
        appendUpdateDiagnosticsLog("applier_wait_pid open_failed pid=" + std::to_string(oldPid) +
                                   " win32=" + std::to_string(err) + " fallback_sleep_ms=400");
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        return true;
    }

    const DWORD waitRes = ::WaitForSingleObject(hProc, 15000);
    const DWORD waitErr = (waitRes == WAIT_FAILED) ? ::GetLastError() : ERROR_SUCCESS;
    ::CloseHandle(hProc);

    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - waitStart)
                               .count();

    if (waitRes == WAIT_OBJECT_0) {
        appendUpdateDiagnosticsLog("applier_wait_pid exited_ok pid=" + std::to_string(oldPid) +
                                   " elapsedMs=" + std::to_string(elapsedMs));
        // Brief settle to let Windows Defender / filesystem filter drivers release handles.
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        return true;
    }

    appendUpdateDiagnosticsLog("applier_wait_pid failed pid=" + std::to_string(oldPid) +
                               " waitRes=" + std::to_string(waitRes) +
                               " win32=" + std::to_string(waitErr) +
                               " elapsedMs=" + std::to_string(elapsedMs));
    return false;
}

bool launchTargetExecutable(const std::filesystem::path& targetDir,
                            const std::vector<std::wstring>& extraArgs) {
    const std::filesystem::path normTargetDir =
        std::filesystem::path(targetDir).make_preferred();
    const std::filesystem::path targetExe = normTargetDir / L"Aidiediepaste.exe";
    std::wstring cmdLine = quoteWindowsCommandLineArg(targetExe.wstring());
    for (const std::wstring& arg : extraArgs) {
        cmdLine.push_back(L' ');
        cmdLine += quoteWindowsCommandLineArg(arg);
    }

    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (::CreateProcessW(
            targetExe.c_str(),
            mutableCmd.data(),
            nullptr,
            nullptr,
            FALSE,
            0,
            nullptr,
            normTargetDir.c_str(),
            &si,
            &pi)) {
        const DWORD relaunchedPid = pi.dwProcessId;
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
        appendUpdateDiagnosticsLog("applier_relaunch_ok pid=" + std::to_string(relaunchedPid) +
                                   " exe=" + wideToUtf8(targetExe.wstring()));
        return true;
    }

    const DWORD winErr = ::GetLastError();
    appendUpdateDiagnosticsLog("applier_relaunch_error win32=" + std::to_string(winErr) +
                               " exe=" + wideToUtf8(targetExe.wstring()));
    return false;
}

void removeEmptyParentDirsUpTo(std::filesystem::path dir, const std::filesystem::path& stopAt) {
    std::error_code ec;
    while (!dir.empty() && dir != stopAt) {
        if (!std::filesystem::is_empty(dir, ec) || ec) {
            break;
        }
        std::filesystem::remove(dir, ec);
        if (ec) {
            break;
        }
        dir = dir.parent_path();
    }
}

} // namespace

ApplyUpdateOutcome applyPortableDirectoryUpdate(
    const ApplyUpdateOptions& opts,
    std::function<bool(const std::filesystem::path&, const std::filesystem::path&)> copyOverride) {
    ApplyUpdateOutcome outcome;

    std::error_code ec;
    if (opts.sourceDir.empty() || opts.targetDir.empty() ||
        !std::filesystem::is_directory(opts.sourceDir, ec) || ec ||
        !std::filesystem::is_directory(opts.targetDir, ec) || ec) {
        outcome.errorDetail = "Source or target directory does not exist.";
        return outcome;
    }

    const std::filesystem::path backupDir = !opts.backupDir.empty()
        ? opts.backupDir
        : (opts.targetDir / (L"_update_backup_" + std::to_wstring(::GetCurrentProcessId())));
    outcome.backupDirUsed = backupDir;

    std::filesystem::create_directories(backupDir, ec);
    if (ec) {
        outcome.errorDetail = "Could not create backup directory: " + ec.message();
        return outcome;
    }

    // Enumerate ONLY regular files present inside sourceDir, strictly skipping config/.
    std::vector<std::filesystem::path> filesToInstall;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(opts.sourceDir, ec)) {
        if (ec) {
            outcome.errorDetail = "Error scanning staged update directory: " + ec.message();
            return outcome;
        }
        if (!entry.is_regular_file(ec) || ec) {
            continue;
        }
        const auto relPath = std::filesystem::relative(entry.path(), opts.sourceDir, ec);
        if (ec || relPath.empty()) {
            outcome.errorDetail = "Failed computing relative path inside staged directory.";
            return outcome;
        }
        const std::string relUtf8 = wideToUtf8(relPath.generic_wstring());
        if (core::isProtectedPortableRelativePath(relUtf8)) {
            continue; // Hardcoded invariant: NEVER overwrite or touch <targetDir>\config\.
        }
        filesToInstall.push_back(relPath);
    }

    if (filesToInstall.empty()) {
        outcome.errorDetail = "No installable files found in staged update directory.";
        return outcome;
    }

    std::vector<std::filesystem::path> backedUpRelPaths;
    std::vector<std::filesystem::path> writtenRelPaths;

    auto rollbackAll = [&]() {
        // 1. Delete every file written to targetDir during the failed update.
        for (auto it = writtenRelPaths.rbegin(); it != writtenRelPaths.rend(); ++it) {
            const std::filesystem::path dst = opts.targetDir / *it;
            std::error_code rmEc;
            std::filesystem::remove(dst, rmEc);
            removeEmptyParentDirsUpTo(dst.parent_path(), opts.targetDir);
        }
        // 2. Restore every backed-up file intact from backupDir back to targetDir.
        for (auto it = backedUpRelPaths.rbegin(); it != backedUpRelPaths.rend(); ++it) {
            const std::filesystem::path srcBak = backupDir / *it;
            const std::filesystem::path dstOrig = opts.targetDir / *it;
            std::error_code dirEc;
            std::filesystem::create_directories(dstOrig.parent_path(), dirEc);
            DWORD restoreErr = ERROR_SUCCESS;
            (void)moveFileWithRetry(srcBak, dstOrig, opts.maxIoRetries, opts.retryDelayMs, restoreErr);
        }
        // 3. Clean up now-empty backupDir.
        std::error_code rmBakEc;
        std::filesystem::remove_all(backupDir, rmBakEc);
        outcome.rolledBack = true;
    };

    for (const auto& rel : filesToInstall) {
        const std::filesystem::path srcFile = opts.sourceDir / rel;
        const std::filesystem::path dstFile = opts.targetDir / rel;
        const std::filesystem::path bakFile = backupDir / rel;

        // Safeguard 3: ensure parent directories exist under BOTH <backupDir>\<rel> and <targetDir>\<rel>.
        if (std::filesystem::exists(dstFile, ec) && !ec) {
            std::filesystem::create_directories(bakFile.parent_path(), ec);
            if (ec) {
                outcome.errorDetail = "Failed creating backup parent dir: " + ec.message();
                rollbackAll();
                return outcome;
            }
            DWORD moveErr = ERROR_SUCCESS;
            if (!moveFileWithRetry(dstFile, bakFile, opts.maxIoRetries, opts.retryDelayMs, moveErr)) {
                outcome.errorDetail =
                    "Failed backing up existing file (Win32 error " + std::to_string(moveErr) + ").";
                rollbackAll();
                return outcome;
            }
            backedUpRelPaths.push_back(rel);
        }

        std::filesystem::create_directories(dstFile.parent_path(), ec);
        if (ec) {
            outcome.errorDetail = "Failed creating target parent dir: " + ec.message();
            rollbackAll();
            return outcome;
        }

        DWORD copyErr = ERROR_SUCCESS;
        if (!copyFileWithRetry(
                srcFile, dstFile, opts.maxIoRetries, opts.retryDelayMs, copyOverride, copyErr)) {
            outcome.errorDetail =
                "Failed copying updated file (Win32 error " + std::to_string(copyErr) + ").";
            rollbackAll();
            return outcome;
        }
        writtenRelPaths.push_back(rel);
    }

    outcome.ok = true;
    return outcome;
}

std::optional<int> tryRunApplyUpdateCliMode() {
    const std::vector<std::wstring> args = parseCurrentCommandLineArgs();
    bool isApplyMode = false;
    DWORD waitPid = 0;
    std::filesystem::path sourceDir;
    std::filesystem::path targetDir;
    std::filesystem::path cleanupRoot;
    std::wstring updatedVersion;

    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        if (a == L"--apply-update") {
            isApplyMode = true;
        } else if (a == L"--wait-pid" && i + 1U < args.size()) {
            try {
                waitPid = static_cast<DWORD>(std::stoul(args[++i]));
            } catch (...) {
                waitPid = 0;
            }
        } else if (a == L"--source-dir" && i + 1U < args.size()) {
            sourceDir = std::filesystem::path(args[++i]);
        } else if (a == L"--target-dir" && i + 1U < args.size()) {
            targetDir = std::filesystem::path(args[++i]);
        } else if (a == L"--cleanup-root" && i + 1U < args.size()) {
            cleanupRoot = std::filesystem::path(args[++i]);
        } else if (a == L"--updated-version" && i + 1U < args.size()) {
            updatedVersion = args[++i];
        }
    }

    if (!isApplyMode) {
        return std::nullopt;
    }

    sourceDir.make_preferred();
    targetDir.make_preferred();
    cleanupRoot.make_preferred();

    appendUpdateDiagnosticsLog("applier_entered waitPid=" + std::to_string(waitPid) +
                               " version=" + wideToUtf8(updatedVersion) +
                               " sourceDir=" + wideToUtf8(sourceDir.wstring()) +
                               " targetDir=" + wideToUtf8(targetDir.wstring()));

    if (sourceDir.empty() || targetDir.empty()) {
        appendUpdateDiagnosticsLog("applier_error missing_source_or_target_dir");
        return 1;
    }

    const bool oldExited = waitForProcessExitCleanly(waitPid);
    if (!oldExited) {
        // Safeguard 3: pass --post-update-cleanup even on failure so temp staging never leaks.
        std::vector<std::wstring> failArgs = {L"--update-failed", L"timeout_wait_pid"};
        if (!cleanupRoot.empty()) {
            failArgs.push_back(L"--post-update-cleanup");
            failArgs.push_back(cleanupRoot.wstring());
        }
        (void)launchTargetExecutable(targetDir, failArgs);
        return 1;
    }

    ApplyUpdateOptions opts{};
    opts.sourceDir = sourceDir;
    opts.targetDir = targetDir;
    const ApplyUpdateOutcome result = applyPortableDirectoryUpdate(opts);

    if (!result.ok) {
        appendUpdateDiagnosticsLog("applier_swap_error rolledBack=" +
                                   std::string(result.rolledBack ? "true" : "false") +
                                   " detail=" + result.errorDetail);
        // Safeguard 3: pass --post-update-cleanup on rollback relaunch to prevent %TEMP% leaks.
        std::vector<std::wstring> failArgs = {L"--update-failed", utf8ToWide(result.errorDetail)};
        if (!cleanupRoot.empty()) {
            failArgs.push_back(L"--post-update-cleanup");
            failArgs.push_back(cleanupRoot.wstring());
        }
        (void)launchTargetExecutable(targetDir, failArgs);
        return 1;
    }

    appendUpdateDiagnosticsLog("applier_swap_ok backupDir=" +
                               wideToUtf8(result.backupDirUsed.wstring()));

    std::vector<std::wstring> successArgs;
    if (!cleanupRoot.empty()) {
        successArgs.push_back(L"--post-update-cleanup");
        successArgs.push_back(cleanupRoot.wstring());
    }
    if (!result.backupDirUsed.empty()) {
        successArgs.push_back(L"--backup-dir");
        successArgs.push_back(result.backupDirUsed.wstring());
    }
    if (!updatedVersion.empty()) {
        successArgs.push_back(L"--updated-version");
        successArgs.push_back(updatedVersion);
    }
    const bool relaunched = launchTargetExecutable(targetDir, successArgs);
    return relaunched ? 0 : 1;
}

PostUpdateLaunchInfo parsePostUpdateCliFlags() {
    PostUpdateLaunchInfo info;
    const std::vector<std::wstring> args = parseCurrentCommandLineArgs();
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        if (a == L"--post-update-cleanup" && i + 1U < args.size()) {
            info.cleanupRoot = std::filesystem::path(args[++i]);
        } else if (a == L"--backup-dir" && i + 1U < args.size()) {
            info.backupDir = std::filesystem::path(args[++i]);
        } else if (a == L"--updated-version" && i + 1U < args.size()) {
            info.updatedVersion = wideToUtf8(args[++i]);
        } else if (a == L"--update-failed" && i + 1U < args.size()) {
            info.updateFailedReason = wideToUtf8(args[++i]);
        }
    }
    return info;
}

} // namespace aidiediepaste::platform
