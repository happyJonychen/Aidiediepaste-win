#include "platform/windows/WinStartupManager.h"

#include "core/config/StartupCommandUtils.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

namespace aidiediepaste::platform {
namespace {

constexpr wchar_t kRunSubKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kStartupApprovedSubKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
constexpr wchar_t kValueName[] = L"Aidiediepaste";
constexpr std::size_t kMaxModulePathChars = 32768U;

class ScopedRegKey final {
public:
    ScopedRegKey() = default;
    explicit ScopedRegKey(HKEY key) noexcept : key_(key) {}
    ~ScopedRegKey() { reset(); }

    ScopedRegKey(const ScopedRegKey&) = delete;
    ScopedRegKey& operator=(const ScopedRegKey&) = delete;

    void reset(HKEY newKey = nullptr) noexcept {
        if (key_ != nullptr) {
            ::RegCloseKey(key_);
        }
        key_ = newKey;
    }

    [[nodiscard]] HKEY get() const noexcept { return key_; }
    [[nodiscard]] HKEY* put() noexcept {
        reset();
        return &key_;
    }

private:
    HKEY key_ = nullptr;
};

[[nodiscard]] std::string wideToUtf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string utf8(static_cast<std::size_t>(needed), '\0');
    const int written = ::WideCharToMultiByte(CP_UTF8,
                                              0,
                                              wide.data(),
                                              static_cast<int>(wide.size()),
                                              utf8.data(),
                                              needed,
                                              nullptr,
                                              nullptr);
    if (written <= 0) {
        return {};
    }
    utf8.resize(static_cast<std::size_t>(written));
    return utf8;
}

[[nodiscard]] std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    const int written = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    if (written <= 0) {
        return {};
    }
    wide.resize(static_cast<std::size_t>(written));
    return wide;
}

[[nodiscard]] std::string trimTrailingWhitespace(std::string text) {
    while (!text.empty() &&
           (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' ||
            text.back() == '\n')) {
        text.pop_back();
    }
    return text;
}

[[nodiscard]] std::string formatWin32Error(DWORD errorCode) {
    LPWSTR buffer = nullptr;
    const DWORD flags =
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length = ::FormatMessageW(flags,
                                          nullptr,
                                          errorCode,
                                          MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                          reinterpret_cast<LPWSTR>(&buffer),
                                          0,
                                          nullptr);
    std::string message;
    if (length > 0 && buffer != nullptr) {
        message = trimTrailingWhitespace(
            wideToUtf8(std::wstring_view(buffer, static_cast<std::size_t>(length))));
        ::LocalFree(buffer);
    }
    if (message.empty()) {
        message = "Win32 error code " + std::to_string(errorCode);
    }
    return message;
}

[[nodiscard]] std::wstring getCurrentExecutablePathW(StartupErrorKind& errorKindOut,
                                                     std::string& detailOut,
                                                     std::string& errorOut) {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        ::SetLastError(ERROR_SUCCESS);
        const DWORD copied = ::GetModuleFileNameW(
            nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (copied == 0) {
            errorKindOut = StartupErrorKind::ExePathFailed;
            detailOut = formatWin32Error(::GetLastError());
            errorOut = "Could not determine current executable path: " + detailOut;
            return {};
        }
        if (copied < buffer.size()) {
            buffer.resize(static_cast<std::size_t>(copied));
            return buffer;
        }
        if (buffer.size() >= kMaxModulePathChars) {
            errorKindOut = StartupErrorKind::ExePathTooLong;
            detailOut.clear();
            errorOut = "Current executable path exceeds maximum supported length.";
            return {};
        }
        buffer.resize(std::min<std::size_t>(buffer.size() * 2U, kMaxModulePathChars));
    }
}

[[nodiscard]] bool queryDisabledByTaskManager() {
    ScopedRegKey approvedKey;
    const LSTATUS openStatus = ::RegOpenKeyExW(
        HKEY_CURRENT_USER, kStartupApprovedSubKey, 0, KEY_QUERY_VALUE, approvedKey.put());
    if (openStatus != ERROR_SUCCESS) {
        return false;
    }

    DWORD cbData = 0;
    LSTATUS queryStatus = ::RegGetValueW(
        approvedKey.get(), nullptr, kValueName, RRF_RT_REG_BINARY, nullptr, nullptr, &cbData);
    if (queryStatus != ERROR_SUCCESS || cbData == 0 || cbData > 4096U) {
        return false;
    }

    std::vector<std::uint8_t> data(static_cast<std::size_t>(cbData), 0U);
    DWORD readBytes = cbData;
    queryStatus = ::RegGetValueW(approvedKey.get(),
                                 nullptr,
                                 kValueName,
                                 RRF_RT_REG_BINARY,
                                 nullptr,
                                 data.data(),
                                 &readBytes);
    if (queryStatus != ERROR_SUCCESS || readBytes == 0) {
        return false;
    }

    data.resize(static_cast<std::size_t>(readBytes));
    return core::isStartupApprovedBinaryDisabled(data);
}

} // namespace

StartupQueryResult WinStartupManager::queryStatus() const {
    StartupQueryResult result;

    ScopedRegKey runKey;
    const LSTATUS openStatus = ::RegOpenKeyExW(
        HKEY_CURRENT_USER, kRunSubKey, 0, KEY_QUERY_VALUE, runKey.put());
    if (openStatus == ERROR_FILE_NOT_FOUND) {
        result.status = StartupStatus::Disabled;
        return result;
    }
    if (openStatus != ERROR_SUCCESS) {
        result.status = StartupStatus::Disabled;
        result.errorKind = StartupErrorKind::RegistryOpenFailed;
        result.systemErrorDetail = formatWin32Error(static_cast<DWORD>(openStatus));
        result.errorMessage = "Could not read Windows startup settings: " + result.systemErrorDetail;
        return result;
    }

    // Per MSDN, RRF_RT_REG_SZ alone reads REG_SZ and auto-expands REG_EXPAND_SZ
    // (combining RRF_RT_REG_EXPAND_SZ without RRF_NOEXPAND fails with ERROR_INVALID_PARAMETER).
    DWORD cbData = 0;
    LSTATUS queryStatus = ::RegGetValueW(
        runKey.get(), nullptr, kValueName, RRF_RT_REG_SZ, nullptr, nullptr, &cbData);
    if (queryStatus == ERROR_FILE_NOT_FOUND) {
        result.status = StartupStatus::Disabled;
        return result;
    }
    if (queryStatus == ERROR_UNSUPPORTED_TYPE) {
        result.status = StartupStatus::EnabledDifferentPath;
        result.registeredPathNonString = true;
        result.registeredPath = "(non-string registry value)";
        result.disabledByTaskManager = queryDisabledByTaskManager();
        return result;
    }
    if (queryStatus != ERROR_SUCCESS) {
        result.status = StartupStatus::Disabled;
        result.errorKind = StartupErrorKind::RegistryQueryFailed;
        result.systemErrorDetail = formatWin32Error(static_cast<DWORD>(queryStatus));
        result.errorMessage = "Could not query Windows startup entry: " + result.systemErrorDetail;
        return result;
    }

    std::wstring rawCommand((cbData / sizeof(wchar_t)) + 1U, L'\0');
    DWORD readBytes = static_cast<DWORD>(rawCommand.size() * sizeof(wchar_t));
    queryStatus = ::RegGetValueW(runKey.get(),
                                 nullptr,
                                 kValueName,
                                 RRF_RT_REG_SZ,
                                 nullptr,
                                 rawCommand.data(),
                                 &readBytes);
    if (queryStatus == ERROR_MORE_DATA) {
        rawCommand.assign((readBytes / sizeof(wchar_t)) + 1U, L'\0');
        readBytes = static_cast<DWORD>(rawCommand.size() * sizeof(wchar_t));
        queryStatus = ::RegGetValueW(runKey.get(),
                                     nullptr,
                                     kValueName,
                                     RRF_RT_REG_SZ,
                                     nullptr,
                                     rawCommand.data(),
                                     &readBytes);
    }
    if (queryStatus == ERROR_FILE_NOT_FOUND) {
        result.status = StartupStatus::Disabled;
        return result;
    }
    if (queryStatus != ERROR_SUCCESS) {
        result.status = StartupStatus::Disabled;
        result.errorKind = StartupErrorKind::RegistryReadFailed;
        result.systemErrorDetail = formatWin32Error(static_cast<DWORD>(queryStatus));
        result.errorMessage = "Could not read Windows startup entry: " + result.systemErrorDetail;
        return result;
    }

    rawCommand.resize(static_cast<std::size_t>(readBytes) / sizeof(wchar_t));
    while (!rawCommand.empty() && rawCommand.back() == L'\0') {
        rawCommand.pop_back();
    }

    const std::string rawUtf8 = wideToUtf8(rawCommand);
    const std::string extractedPath = core::extractStartupExecutablePath(rawUtf8);

    StartupErrorKind exeErrorKind = StartupErrorKind::None;
    std::string exeErrorDetail;
    std::string exeError;
    const std::wstring currentExeW = getCurrentExecutablePathW(exeErrorKind, exeErrorDetail, exeError);
    if (currentExeW.empty()) {
        result.status = StartupStatus::EnabledDifferentPath;
        result.registeredPath = extractedPath;
        result.disabledByTaskManager = queryDisabledByTaskManager();
        result.errorKind = exeErrorKind;
        result.systemErrorDetail = std::move(exeErrorDetail);
        result.errorMessage = std::move(exeError);
        return result;
    }

    const std::string currentExeUtf8 = wideToUtf8(currentExeW);
    if (!extractedPath.empty() &&
        core::isSameWindowsExecutablePath(extractedPath, currentExeUtf8)) {
        result.status = StartupStatus::EnabledCurrentPath;
        result.registeredPath = extractedPath;
    } else {
        result.status = StartupStatus::EnabledDifferentPath;
        result.registeredPath = extractedPath.empty() ? rawUtf8 : extractedPath;
    }

    result.disabledByTaskManager = queryDisabledByTaskManager();
    return result;
}

StartupUpdateResult WinStartupManager::setEnabled(bool enabled) {
    if (enabled) {
        StartupErrorKind exeErrorKind = StartupErrorKind::None;
        std::string exeErrorDetail;
        std::string exeError;
        const std::wstring currentExeW =
            getCurrentExecutablePathW(exeErrorKind, exeErrorDetail, exeError);
        if (currentExeW.empty()) {
            return {
                .ok = false,
                .errorKind = exeErrorKind,
                .systemErrorDetail = std::move(exeErrorDetail),
                .errorMessage = std::move(exeError),
            };
        }

        const std::string formattedUtf8 = core::formatStartupCommand(wideToUtf8(currentExeW));
        const std::wstring formattedW = utf8ToWide(formattedUtf8);
        if (formattedW.empty()) {
            return {
                .ok = false,
                .errorKind = StartupErrorKind::FormatCommandFailed,
                .systemErrorDetail = {},
                .errorMessage = "Could not format startup command for the current executable.",
            };
        }

        ScopedRegKey runKey;
        const LSTATUS createStatus = ::RegCreateKeyExW(HKEY_CURRENT_USER,
                                                       kRunSubKey,
                                                       0,
                                                       nullptr,
                                                       REG_OPTION_NON_VOLATILE,
                                                       KEY_SET_VALUE,
                                                       nullptr,
                                                       runKey.put(),
                                                       nullptr);
        if (createStatus != ERROR_SUCCESS) {
            std::string detail = formatWin32Error(static_cast<DWORD>(createStatus));
            return {
                .ok = false,
                .errorKind = StartupErrorKind::RegistryOpenFailed,
                .systemErrorDetail = detail,
                .errorMessage = "Could not open Windows startup registry key: " + detail,
            };
        }

        const DWORD byteSize = static_cast<DWORD>((formattedW.size() + 1U) * sizeof(wchar_t));
        const LSTATUS setStatus = ::RegSetValueExW(runKey.get(),
                                                   kValueName,
                                                   0,
                                                   REG_SZ,
                                                   reinterpret_cast<const BYTE*>(formattedW.c_str()),
                                                   byteSize);
        if (setStatus != ERROR_SUCCESS) {
            std::string detail = formatWin32Error(static_cast<DWORD>(setStatus));
            return {
                .ok = false,
                .errorKind = StartupErrorKind::RegistrySaveFailed,
                .systemErrorDetail = detail,
                .errorMessage = "Could not save Windows startup entry: " + detail,
            };
        }

        return {.ok = true};
    }

    ScopedRegKey runKey;
    const LSTATUS openStatus = ::RegOpenKeyExW(
        HKEY_CURRENT_USER, kRunSubKey, 0, KEY_SET_VALUE, runKey.put());
    if (openStatus == ERROR_FILE_NOT_FOUND) {
        return {.ok = true};
    }
    if (openStatus != ERROR_SUCCESS) {
        std::string detail = formatWin32Error(static_cast<DWORD>(openStatus));
        return {
            .ok = false,
            .errorKind = StartupErrorKind::RegistryOpenFailed,
            .systemErrorDetail = detail,
            .errorMessage = "Could not open Windows startup registry key: " + detail,
        };
    }

    const LSTATUS deleteStatus = ::RegDeleteValueW(runKey.get(), kValueName);
    if (deleteStatus == ERROR_SUCCESS || deleteStatus == ERROR_FILE_NOT_FOUND) {
        return {.ok = true};
    }

    std::string detail = formatWin32Error(static_cast<DWORD>(deleteStatus));
    return {
        .ok = false,
        .errorKind = StartupErrorKind::RegistryRemoveFailed,
        .systemErrorDetail = detail,
        .errorMessage = "Could not remove Windows startup entry: " + detail,
    };
}

} // namespace aidiediepaste::platform
