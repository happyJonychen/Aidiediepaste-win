#include "platform/windows/WinUpdateService.h"

#include "core/update/UpdateUtils.h"
#include "core/version/AppInfo.h"
#include "platform/windows/UpdateDiagnosticsLog.h"

#include <miniz.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <system_error>
#include <thread>
#include <utility>

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

namespace aidiediepaste::platform {
namespace {

constexpr int kMaxRedirects = 5;
constexpr std::size_t kStreamChunkBytes = 64U * 1024U;
constexpr std::size_t kMaxMetadataResponseBytes = 2U * 1024U * 1024U;
constexpr std::size_t kMaxSha256SumsBytes = 128U * 1024U;
constexpr std::uint64_t kMaxZipDownloadBytes = 256ULL * 1024ULL * 1024ULL;

constexpr std::uint32_t kMaxZipEntries = 512U;
constexpr std::uint64_t kMaxSingleExtractedFileBytes = 128ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kMaxTotalExtractedBytes = 256ULL * 1024ULL * 1024ULL;

constexpr int kResolveTimeoutMs = 5000;
constexpr int kConnectTimeoutMs = 8000;
constexpr int kSendTimeoutMs = 10000;
constexpr int kReceiveTimeoutMs = 12000;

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

std::wstring quoteWindowsCommandLineArg(const std::wstring& arg) {
    if (arg.empty()) {
        return L"\"\"";
    }
    const bool needsQuotes =
        (arg.find_first_of(L" \t\n\v\"") != std::wstring::npos);
    if (!needsQuotes) {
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

struct ScopedWinHttpHandle {
    HINTERNET handle = nullptr;
    ScopedWinHttpHandle() = default;
    explicit ScopedWinHttpHandle(HINTERNET h) : handle(h) {}
    ~ScopedWinHttpHandle() { reset(); }
    ScopedWinHttpHandle(const ScopedWinHttpHandle&) = delete;
    ScopedWinHttpHandle& operator=(const ScopedWinHttpHandle&) = delete;
    void reset(HINTERNET next = nullptr) noexcept {
        if (handle != nullptr) {
            ::WinHttpCloseHandle(handle);
        }
        handle = next;
    }
};

struct CrackedUrl {
    std::wstring host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    std::wstring objectPath; // Concatenated lpszUrlPath + lpszExtraInfo (preserves signed query strings!)
};

std::optional<CrackedUrl> crackHttpsUrl(std::string_view urlUtf8) {
    if (!core::isAllowedUpdateDownloadUrl(urlUtf8)) {
        return std::nullopt;
    }
    const std::wstring wUrl = utf8ToWide(urlUtf8);
    if (wUrl.empty()) {
        return std::nullopt;
    }

    URL_COMPONENTSW comps{};
    comps.dwStructSize = sizeof(comps);
    comps.dwSchemeLength = static_cast<DWORD>(-1);
    comps.dwHostNameLength = static_cast<DWORD>(-1);
    comps.dwUrlPathLength = static_cast<DWORD>(-1);
    comps.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!::WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &comps)) {
        return std::nullopt;
    }
    if (comps.nScheme != INTERNET_SCHEME_HTTPS || comps.lpszHostName == nullptr ||
        comps.dwHostNameLength == 0) {
        return std::nullopt;
    }

    CrackedUrl out;
    out.host.assign(comps.lpszHostName, comps.dwHostNameLength);
    out.port = (comps.nPort != 0) ? comps.nPort : INTERNET_DEFAULT_HTTPS_PORT;

    // Safeguard 1: concatenate lpszUrlPath + lpszExtraInfo so signed query parameters
    // on redirected GitHub asset hosts (objects/release-assets.githubusercontent.com) are preserved.
    if (comps.lpszUrlPath != nullptr && comps.dwUrlPathLength > 0) {
        out.objectPath.assign(comps.lpszUrlPath, comps.dwUrlPathLength);
    }
    if (comps.lpszExtraInfo != nullptr && comps.dwExtraInfoLength > 0) {
        out.objectPath.append(comps.lpszExtraInfo, comps.dwExtraInfoLength);
    }
    if (out.objectPath.empty()) {
        out.objectPath = L"/";
    }
    return out;
}

std::wstring queryHeaderString(HINTERNET hRequest, DWORD infoLevel, const wchar_t* customName = nullptr) {
    DWORD byteLen = 0;
    const BOOL probeOk = ::WinHttpQueryHeaders(
        hRequest,
        infoLevel,
        customName != nullptr ? customName : WINHTTP_HEADER_NAME_BY_INDEX,
        WINHTTP_NO_OUTPUT_BUFFER,
        &byteLen,
        WINHTTP_NO_HEADER_INDEX);
    if (!probeOk && ::GetLastError() == ERROR_INSUFFICIENT_BUFFER && byteLen >= sizeof(wchar_t)) {
        std::wstring buf(byteLen / sizeof(wchar_t), L'\0');
        if (::WinHttpQueryHeaders(
                hRequest,
                infoLevel,
                customName != nullptr ? customName : WINHTTP_HEADER_NAME_BY_INDEX,
                buf.data(),
                &byteLen,
                WINHTTP_NO_HEADER_INDEX)) {
            while (!buf.empty() && buf.back() == L'\0') {
                buf.pop_back();
            }
            return buf;
        }
    }
    return {};
}

std::string resolveRedirectUrl(std::string_view currentUrl, std::string_view locationHeader) {
    if (locationHeader.empty()) {
        return {};
    }
    if (locationHeader.rfind("https://", 0) == 0 || locationHeader.rfind("http://", 0) == 0 ||
        locationHeader.rfind("HTTPS://", 0) == 0 || locationHeader.rfind("HTTP://", 0) == 0) {
        return std::string(locationHeader);
    }
    if (locationHeader.rfind("//", 0) == 0) {
        return "https:" + std::string(locationHeader);
    }
    if (locationHeader.front() == '/') {
        const std::size_t schemeEnd = currentUrl.find("://");
        if (schemeEnd == std::string_view::npos) {
            return {};
        }
        const std::size_t hostStart = schemeEnd + 3U;
        const std::size_t pathStart = currentUrl.find('/', hostStart);
        const std::string_view origin =
            (pathStart == std::string_view::npos) ? currentUrl : currentUrl.substr(0, pathStart);
        return std::string(origin) + std::string(locationHeader);
    }
    return {};
}

UpdateErrorKind classifyWinHttpError(DWORD winErr, const std::atomic_bool& cancelFlag) noexcept {
    if (cancelFlag.load(std::memory_order_relaxed) ||
        winErr == ERROR_WINHTTP_OPERATION_CANCELLED ||
        winErr == ERROR_INVALID_HANDLE) {
        return UpdateErrorKind::Cancelled;
    }
    if (winErr == ERROR_WINHTTP_TIMEOUT) {
        return UpdateErrorKind::Timeout;
    }
    return UpdateErrorKind::NetworkUnavailable;
}

bool isDirectoryWriteProbeOk(const std::filesystem::path& dir, std::string& reasonOut) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || ec || !std::filesystem::is_directory(dir, ec) || ec) {
        reasonOut = "Target application directory does not exist or is inaccessible.";
        return false;
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const DWORD pid = ::GetCurrentProcessId();
    const std::filesystem::path probe =
        dir / (L".aidiediepaste_update_probe_" + std::to_wstring(pid) + L"_" +
               std::to_wstring(stamp) + L".tmp");

    {
        std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            reasonOut = "Application directory is read-only under the current non-admin user.";
            return false;
        }
        out.put('1');
        out.flush();
        if (!out.good()) {
            reasonOut = "Failed writing temporary probe file to application directory.";
            return false;
        }
    }

    std::error_code rmEc;
    std::filesystem::remove(probe, rmEc);
    return true;
}

bool isValidStagedAppRoot(const std::filesystem::path& candidateDir) {
    std::error_code ec;
    const auto exePath = candidateDir / L"Aidiediepaste.exe";
    const auto qtCorePath = candidateDir / L"Qt6Core.dll";
    return std::filesystem::is_regular_file(exePath, ec) && !ec &&
           std::filesystem::file_size(exePath, ec) > 0 && !ec &&
           std::filesystem::is_regular_file(qtCorePath, ec) && !ec &&
           std::filesystem::file_size(qtCorePath, ec) > 0 && !ec;
}

void removePathWithBriefRetry(const std::filesystem::path& target) {
    if (target.empty()) {
        return;
    }
    std::error_code ec;
    if (!std::filesystem::exists(target, ec) || ec) {
        return;
    }
    for (int attempt = 0; attempt < 8; ++attempt) {
        std::error_code rmEc;
        std::filesystem::remove_all(target, rmEc);
        if (!rmEc || !std::filesystem::exists(target, ec)) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
}

struct ZipWriteCallbackContext {
    std::ofstream* stream = nullptr;
    const std::atomic_bool* cancelFlag = nullptr;
    std::uint64_t fileBytesWritten = 0;
    std::uint64_t* totalBytesWritten = nullptr;
    bool cancelled = false;
    bool limitExceeded = false;
    bool writeError = false;
};

size_t zipWriteCallback(void* opaque, mz_uint64 /*fileOfs*/, const void* buf, size_t n) {
    auto* ctx = static_cast<ZipWriteCallbackContext*>(opaque);
    if (ctx == nullptr || ctx->stream == nullptr) {
        return 0;
    }
    if (ctx->cancelFlag != nullptr && ctx->cancelFlag->load(std::memory_order_relaxed)) {
        ctx->cancelled = true;
        return 0;
    }
    if (ctx->fileBytesWritten + n > kMaxSingleExtractedFileBytes ||
        (ctx->totalBytesWritten != nullptr &&
         *ctx->totalBytesWritten + n > kMaxTotalExtractedBytes)) {
        ctx->limitExceeded = true;
        return 0;
    }
    ctx->stream->write(static_cast<const char*>(buf), static_cast<std::streamsize>(n));
    if (!ctx->stream->good()) {
        ctx->writeError = true;
        return 0;
    }
    ctx->fileBytesWritten += n;
    if (ctx->totalBytesWritten != nullptr) {
        *ctx->totalBytesWritten += n;
    }
    return n;
}

struct HttpFetchOutcome {
    bool ok = false;
    int httpStatusCode = 0;
    std::uint64_t bytesReceived = 0;
    UpdateErrorKind errorKind = UpdateErrorKind::None;
    std::string errorDetail;
};

} // namespace

WinUpdateService::~WinUpdateService() {
    cancelActiveRequests(nullptr);
}

void WinUpdateService::registerActiveHandle(ActiveHandleSlot* slot) noexcept {
    std::lock_guard<std::mutex> lock(activeHandlesMutex_);
    activeHandles_.push_back(slot);
}

void WinUpdateService::unregisterAndCloseHandle(ActiveHandleSlot* slot) noexcept {
    HINTERNET toClose = nullptr;
    {
        std::lock_guard<std::mutex> lock(activeHandlesMutex_);
        activeHandles_.erase(
            std::remove(activeHandles_.begin(), activeHandles_.end(), slot),
            activeHandles_.end());
        toClose = static_cast<HINTERNET>(std::exchange(slot->handle, nullptr));
    }
    if (toClose != nullptr) {
        ::WinHttpCloseHandle(toClose);
    }
}

void WinUpdateService::cancelActiveRequests(const std::atomic_bool* cancelFlag) noexcept {
    std::vector<HINTERNET> handlesToClose;
    {
        std::lock_guard<std::mutex> lock(activeHandlesMutex_);
        for (ActiveHandleSlot* slot : activeHandles_) {
            if (slot == nullptr) {
                continue;
            }
            if (cancelFlag == nullptr || slot->cancelFlag == cancelFlag) {
                if (void* raw = std::exchange(slot->handle, nullptr); raw != nullptr) {
                    handlesToClose.push_back(static_cast<HINTERNET>(raw));
                }
            }
        }
    }
    for (HINTERNET h : handlesToClose) {
        ::WinHttpCloseHandle(h);
    }
}

std::filesystem::path WinUpdateService::defaultUpdateTempRoot() {
    std::error_code ec;
    const auto base = std::filesystem::temp_directory_path(ec);
    if (ec || base.empty()) {
        return {};
    }
    return base / L"Aidiediepaste" / L"update";
}

bool WinUpdateService::isInstallDirectoryWritable(const std::filesystem::path& installDir,
                                                  std::string& reasonOut) {
    return isDirectoryWriteProbeOk(installDir, reasonOut);
}

namespace {

HttpFetchOutcome performHttpsGet(
    std::string_view initialUrl,
    std::uint64_t maxBytes,
    const std::atomic_bool& cancelFlag,
    const std::function<void(void*, const std::atomic_bool*)>& registerReq,
    const std::function<void()>& unregisterReq,
    const std::function<bool(const char*, std::size_t, std::uint64_t, std::uint64_t)>& onChunk) {
    HttpFetchOutcome outcome;
    if (cancelFlag.load(std::memory_order_relaxed)) {
        outcome.errorKind = UpdateErrorKind::Cancelled;
        outcome.errorDetail = "Cancelled before starting request.";
        return outcome;
    }

    const std::wstring userAgent =
        L"Aidiediepaste/" + utf8ToWide(core::kAppVersion) +
        L" (+https://github.com/happyJonychen/Aidiediepaste-win)";

    ScopedWinHttpHandle session(::WinHttpOpen(
        userAgent.c_str(),
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (session.handle == nullptr) {
        session.reset(::WinHttpOpen(
            userAgent.c_str(),
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0));
    }
    if (session.handle == nullptr) {
        outcome.errorKind = UpdateErrorKind::NetworkUnavailable;
        outcome.errorDetail = "WinHttpOpen failed: " + std::to_string(::GetLastError());
        return outcome;
    }

    // Bounded timeouts (Safeguard 2).
    ::WinHttpSetTimeouts(
        session.handle, kResolveTimeoutMs, kConnectTimeoutMs, kSendTimeoutMs, kReceiveTimeoutMs);

    // Enforce TLS 1.2+ (preferring TLS 1.2 | TLS 1.3 where supported by Windows 10/11).
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!::WinHttpSetOption(
            session.handle, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        ::WinHttpSetOption(
            session.handle, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }

    // Disable automatic redirects so EVERY hop is validated against our HTTPS GitHub allowlist.
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    ::WinHttpSetOption(
        session.handle, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    std::string currentUrl(initialUrl);

    for (int hop = 0; hop <= kMaxRedirects; ++hop) {
        if (cancelFlag.load(std::memory_order_relaxed)) {
            outcome.errorKind = UpdateErrorKind::Cancelled;
            outcome.errorDetail = "Request cancelled.";
            return outcome;
        }

        const auto cracked = crackHttpsUrl(currentUrl);
        if (!cracked.has_value()) {
            outcome.errorKind = UpdateErrorKind::DisallowedUrl;
            outcome.errorDetail = "Disallowed or non-HTTPS URL: " + currentUrl;
            return outcome;
        }

        ScopedWinHttpHandle connect(
            ::WinHttpConnect(session.handle, cracked->host.c_str(), cracked->port, 0));
        if (connect.handle == nullptr) {
            const DWORD err = ::GetLastError();
            outcome.errorKind = classifyWinHttpError(err, cancelFlag);
            outcome.errorDetail = "WinHttpConnect failed: " + std::to_string(err);
            return outcome;
        }

        HINTERNET rawReq = ::WinHttpOpenRequest(
            connect.handle,
            L"GET",
            cracked->objectPath.c_str(),
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH);
        if (rawReq == nullptr) {
            const DWORD err = ::GetLastError();
            outcome.errorKind = classifyWinHttpError(err, cancelFlag);
            outcome.errorDetail = "WinHttpOpenRequest failed: " + std::to_string(err);
            return outcome;
        }

        // Register request handle for immediate cross-thread close on Cancel / app exit.
        registerReq(rawReq, &cancelFlag);
        struct ReqGuard {
            const std::function<void()>& fn;
            ~ReqGuard() { fn(); }
        } reqGuard{unregisterReq};

        if (cancelFlag.load(std::memory_order_relaxed)) {
            outcome.errorKind = UpdateErrorKind::Cancelled;
            outcome.errorDetail = "Request cancelled.";
            return outcome;
        }

        // Safeguard 1: send GitHub API headers ONLY on api.github.com (never on redirected asset hosts).
        if (::_wcsicmp(cracked->host.c_str(), L"api.github.com") == 0) {
            constexpr wchar_t kApiHeaders[] =
                L"Accept: application/vnd.github+json\r\n"
                L"X-GitHub-Api-Version: 2022-11-28\r\n";
            ::WinHttpAddRequestHeaders(
                rawReq, kApiHeaders, static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
        }

        if (!::WinHttpSendRequest(
                rawReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
            const DWORD err = ::GetLastError();
            outcome.errorKind = classifyWinHttpError(err, cancelFlag);
            outcome.errorDetail = "WinHttpSendRequest failed: " + std::to_string(err);
            return outcome;
        }

        if (!::WinHttpReceiveResponse(rawReq, nullptr)) {
            const DWORD err = ::GetLastError();
            outcome.errorKind = classifyWinHttpError(err, cancelFlag);
            outcome.errorDetail = "WinHttpReceiveResponse failed: " + std::to_string(err);
            return outcome;
        }

        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        if (!::WinHttpQueryHeaders(rawReq,
                                   WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                   WINHTTP_HEADER_NAME_BY_INDEX,
                                   &statusCode,
                                   &statusSize,
                                   WINHTTP_NO_HEADER_INDEX)) {
            const DWORD err = ::GetLastError();
            outcome.errorKind = classifyWinHttpError(err, cancelFlag);
            outcome.errorDetail = "WinHttpQueryHeaders(status) failed: " + std::to_string(err);
            return outcome;
        }
        outcome.httpStatusCode = static_cast<int>(statusCode);

        // Handle HTTP 301/302/303/307/308 redirects manually with host allowlist validation.
        if (statusCode == 301 || statusCode == 302 || statusCode == 303 ||
            statusCode == 307 || statusCode == 308) {
            if (hop >= kMaxRedirects) {
                outcome.errorKind = UpdateErrorKind::TooManyRedirects;
                outcome.errorDetail = "Exceeded maximum redirect hops.";
                return outcome;
            }
            const std::wstring wLocation = queryHeaderString(rawReq, WINHTTP_QUERY_LOCATION);
            const std::string nextUrl = resolveRedirectUrl(currentUrl, wideToUtf8(wLocation));
            if (nextUrl.empty() || !core::isAllowedUpdateDownloadUrl(nextUrl)) {
                outcome.errorKind = UpdateErrorKind::DisallowedUrl;
                outcome.errorDetail = "Disallowed redirect Location: " + nextUrl;
                return outcome;
            }
            currentUrl = nextUrl;
            continue;
        }

        if (statusCode == 403 || statusCode == 429) {
            const std::wstring remaining =
                queryHeaderString(rawReq, WINHTTP_QUERY_CUSTOM, L"X-RateLimit-Remaining");
            if (statusCode == 429 || remaining == L"0") {
                outcome.errorKind = UpdateErrorKind::RateLimited;
                outcome.errorDetail = "GitHub API rate limit exceeded.";
                return outcome;
            }
        }

        if (statusCode < 200 || statusCode >= 300) {
            outcome.errorKind = UpdateErrorKind::HttpError;
            outcome.errorDetail = "HTTP status " + std::to_string(statusCode);
            return outcome;
        }

        std::uint64_t totalBytes = 0;
        const std::wstring contentLenStr = queryHeaderString(rawReq, WINHTTP_QUERY_CONTENT_LENGTH);
        if (!contentLenStr.empty()) {
            try {
                totalBytes = std::stoull(contentLenStr);
            } catch (...) {
                totalBytes = 0;
            }
        }
        if (totalBytes > maxBytes) {
            outcome.errorKind = UpdateErrorKind::IoError;
            outcome.errorDetail = "Remote response exceeds safety size limit.";
            return outcome;
        }

        std::vector<char> chunk(kStreamChunkBytes);
        std::uint64_t received = 0;

        for (;;) {
            if (cancelFlag.load(std::memory_order_relaxed)) {
                outcome.errorKind = UpdateErrorKind::Cancelled;
                outcome.errorDetail = "Download cancelled.";
                return outcome;
            }

            DWORD bytesRead = 0;
            if (!::WinHttpReadData(
                    rawReq, chunk.data(), static_cast<DWORD>(chunk.size()), &bytesRead)) {
                const DWORD err = ::GetLastError();
                outcome.errorKind = classifyWinHttpError(err, cancelFlag);
                outcome.errorDetail = "WinHttpReadData failed: " + std::to_string(err);
                return outcome;
            }
            if (bytesRead == 0) {
                break;
            }
            received += bytesRead;
            if (received > maxBytes) {
                outcome.errorKind = UpdateErrorKind::IoError;
                outcome.errorDetail = "Response body exceeded maximum allowed bytes.";
                return outcome;
            }
            if (!onChunk(chunk.data(), static_cast<std::size_t>(bytesRead), received, totalBytes)) {
                outcome.errorKind = cancelFlag.load(std::memory_order_relaxed)
                    ? UpdateErrorKind::Cancelled
                    : UpdateErrorKind::IoError;
                outcome.errorDetail = cancelFlag.load(std::memory_order_relaxed)
                    ? "Download cancelled."
                    : "Failed writing received bytes.";
                return outcome;
            }
        }

        outcome.ok = true;
        outcome.bytesReceived = received;
        return outcome;
    }

    outcome.errorKind = UpdateErrorKind::TooManyRedirects;
    outcome.errorDetail = "Exceeded redirect limit.";
    return outcome;
}

} // namespace

UpdateCheckResult WinUpdateService::checkLatestRelease(std::string_view currentVersion,
                                                       const std::atomic_bool& cancelFlag) {
    UpdateCheckResult res;
    const auto parsedCurrent = core::parseSemVer(currentVersion);
    if (!parsedCurrent.has_value()) {
        res.errorKind = UpdateErrorKind::ParseError;
        res.errorDetail = "Current version string is not valid SemVer.";
        return res;
    }

    std::string bodyUtf8;
    bodyUtf8.reserve(16U * 1024U);

    ActiveHandleSlot slot{};
    const auto fetchRes = performHttpsGet(
        core::kGitHubReleasesLatestApiUrl,
        kMaxMetadataResponseBytes,
        cancelFlag,
        [this, &slot](void* h, const std::atomic_bool* flag) {
            slot.handle = h;
            slot.cancelFlag = flag;
            registerActiveHandle(&slot);
        },
        [this, &slot]() { unregisterAndCloseHandle(&slot); },
        [&bodyUtf8](const char* data, std::size_t len, std::uint64_t, std::uint64_t) {
            bodyUtf8.append(data, len);
            return true;
        });

    if (!fetchRes.ok) {
        res.errorKind = fetchRes.errorKind;
        res.httpStatusCode = fetchRes.httpStatusCode;
        res.errorDetail = fetchRes.errorDetail;
        return res;
    }

    const auto parsed = core::parseGitHubLatestReleaseJson(bodyUtf8);
    switch (parsed.status) {
    case core::ReleaseJsonParseStatus::Ok: {
        const auto candidateVer = core::parseSemVer(parsed.release.version);
        if (!candidateVer.has_value()) {
            res.errorKind = UpdateErrorKind::ParseError;
            res.errorDetail = "Parsed release version is invalid.";
            return res;
        }
        res.ok = true;
        res.release = parsed.release;
        res.updateAvailable = core::isNewerStableVersion(*parsedCurrent, *candidateVer);
        return res;
    }
    case core::ReleaseJsonParseStatus::SkippedDraftOrPrerelease:
        res.ok = true;
        res.updateAvailable = false;
        return res;
    case core::ReleaseJsonParseStatus::MissingPortableZipAsset:
    case core::ReleaseJsonParseStatus::MissingSha256SumsAsset:
        res.errorKind = UpdateErrorKind::MissingAsset;
        res.errorDetail = parsed.errorDetail;
        return res;
    case core::ReleaseJsonParseStatus::DisallowedAssetUrl:
        res.errorKind = UpdateErrorKind::DisallowedUrl;
        res.errorDetail = parsed.errorDetail;
        return res;
    case core::ReleaseJsonParseStatus::InvalidJson:
    case core::ReleaseJsonParseStatus::InvalidVersionTag:
        res.errorKind = UpdateErrorKind::ParseError;
        res.errorDetail = parsed.errorDetail;
        return res;
    }
    return res;
}

std::optional<std::string> WinUpdateService::computeFileSha256Hex(
    const std::filesystem::path& filePath,
    const std::atomic_bool* cancelFlag,
    std::string* errorDetailOut) {
    std::ifstream in(filePath, std::ios::binary);
    if (!in.is_open()) {
        if (errorDetailOut != nullptr) {
            *errorDetailOut = "Could not open file for SHA-256 verification.";
        }
        return std::nullopt;
    }

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    struct BcryptGuard {
        BCRYPT_ALG_HANDLE* alg;
        BCRYPT_HASH_HANDLE* hash;
        ~BcryptGuard() {
            if (*hash != nullptr) {
                ::BCryptDestroyHash(*hash);
            }
            if (*alg != nullptr) {
                ::BCryptCloseAlgorithmProvider(*alg, 0);
            }
        }
    } guard{&hAlg, &hHash};

    if (::BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        if (errorDetailOut != nullptr) {
            *errorDetailOut = "BCryptOpenAlgorithmProvider(SHA256) failed.";
        }
        return std::nullopt;
    }

    DWORD hashObjSize = 0;
    DWORD cbData = 0;
    if (::BCryptGetProperty(hAlg,
                            BCRYPT_OBJECT_LENGTH,
                            reinterpret_cast<PUCHAR>(&hashObjSize),
                            sizeof(hashObjSize),
                            &cbData,
                            0) != 0 ||
        hashObjSize == 0) {
        if (errorDetailOut != nullptr) {
            *errorDetailOut = "BCryptGetProperty(OBJECT_LENGTH) failed.";
        }
        return std::nullopt;
    }

    DWORD hashLen = 0;
    if (::BCryptGetProperty(hAlg,
                            BCRYPT_HASH_LENGTH,
                            reinterpret_cast<PUCHAR>(&hashLen),
                            sizeof(hashLen),
                            &cbData,
                            0) != 0 ||
        hashLen != 32U) {
        if (errorDetailOut != nullptr) {
            *errorDetailOut = "Unexpected SHA-256 digest length.";
        }
        return std::nullopt;
    }

    std::vector<UCHAR> hashObj(hashObjSize);
    if (::BCryptCreateHash(hAlg, &hHash, hashObj.data(), hashObjSize, nullptr, 0, 0) != 0) {
        if (errorDetailOut != nullptr) {
            *errorDetailOut = "BCryptCreateHash failed.";
        }
        return std::nullopt;
    }

    std::vector<char> chunk(kStreamChunkBytes);
    while (in.good()) {
        if (cancelFlag != nullptr && cancelFlag->load(std::memory_order_relaxed)) {
            if (errorDetailOut != nullptr) {
                *errorDetailOut = "SHA-256 verification cancelled.";
            }
            return std::nullopt;
        }
        in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) {
            if (::BCryptHashData(hHash,
                                 reinterpret_cast<PUCHAR>(chunk.data()),
                                 static_cast<ULONG>(got),
                                 0) != 0) {
                if (errorDetailOut != nullptr) {
                    *errorDetailOut = "BCryptHashData failed.";
                }
                return std::nullopt;
            }
        }
    }
    if (!in.eof()) {
        if (errorDetailOut != nullptr) {
            *errorDetailOut = "File read error during SHA-256 verification.";
        }
        return std::nullopt;
    }

    std::array<UCHAR, 32> digest{};
    if (::BCryptFinishHash(hHash, digest.data(), static_cast<ULONG>(digest.size()), 0) != 0) {
        if (errorDetailOut != nullptr) {
            *errorDetailOut = "BCryptFinishHash failed.";
        }
        return std::nullopt;
    }

    static constexpr char kHex[] = "0123456789abcdef";
    std::string hex(64U, '0');
    for (std::size_t i = 0; i < digest.size(); ++i) {
        hex[i * 2U] = kHex[(digest[i] >> 4U) & 0x0FU];
        hex[i * 2U + 1U] = kHex[digest[i] & 0x0FU];
    }
    return hex;
}

ZipExtractResult WinUpdateService::extractPortableZipSecurely(
    const std::filesystem::path& zipPath,
    const std::filesystem::path& extractDir,
    const std::atomic_bool* cancelFlag) {
    ZipExtractResult result;

    // Safeguard 4: open via _wfopen + mz_zip_reader_init_cfile for full UTF-16 Unicode path safety.
    FILE* fp = nullptr;
    if (::_wfopen_s(&fp, zipPath.c_str(), L"rb") != 0 || fp == nullptr) {
        result.errorKind = UpdateErrorKind::ExtractionFailed;
        result.errorDetail = "Could not open downloaded ZIP archive.";
        return result;
    }
    struct FileGuard {
        FILE* f;
        ~FileGuard() {
            if (f != nullptr) {
                std::fclose(f);
            }
        }
    } fileGuard{fp};

    if (::_fseeki64(fp, 0, SEEK_END) != 0) {
        result.errorKind = UpdateErrorKind::ExtractionFailed;
        result.errorDetail = "Failed seeking ZIP archive.";
        return result;
    }
    const __int64 fileSize = ::_ftelli64(fp);
    if (fileSize <= 0 || ::_fseeki64(fp, 0, SEEK_SET) != 0) {
        result.errorKind = UpdateErrorKind::ExtractionFailed;
        result.errorDetail = "Downloaded ZIP archive is empty or unreadable.";
        return result;
    }

    mz_zip_archive zip{};
    if (!mz_zip_reader_init_cfile(&zip, fp, static_cast<mz_uint64>(fileSize), 0)) {
        result.errorKind = UpdateErrorKind::ExtractionFailed;
        result.errorDetail = "Invalid or corrupted ZIP archive header.";
        return result;
    }
    struct ZipGuard {
        mz_zip_archive* z;
        ~ZipGuard() { mz_zip_reader_end(z); }
    } zipGuard{&zip};

    const mz_uint entryCount = mz_zip_reader_get_num_files(&zip);
    if (entryCount == 0 || entryCount > kMaxZipEntries) {
        result.errorKind = UpdateErrorKind::ExtractionFailed;
        result.errorDetail = "ZIP archive entry count is empty or exceeds safety limit.";
        return result;
    }

    std::error_code ec;
    std::filesystem::create_directories(extractDir, ec);
    if (ec) {
        result.errorKind = UpdateErrorKind::IoError;
        result.errorDetail = "Failed creating extraction directory: " + ec.message();
        return result;
    }

    std::uint64_t totalExtractedBytes = 0;

    for (mz_uint i = 0; i < entryCount; ++i) {
        if (cancelFlag != nullptr && cancelFlag->load(std::memory_order_relaxed)) {
            result.errorKind = UpdateErrorKind::Cancelled;
            result.errorDetail = "Extraction cancelled.";
            return result;
        }

        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&zip, i, &stat)) {
            result.errorKind = UpdateErrorKind::ExtractionFailed;
            result.errorDetail = "Failed reading ZIP entry metadata.";
            return result;
        }

        const std::string_view rawEntryName(stat.m_filename);
        const auto safeRel = core::validateZipEntryRelativePath(rawEntryName);
        if (!safeRel.has_value()) {
            result.errorKind = UpdateErrorKind::ZipSlipDetected;
            result.errorDetail = "Rejected unsafe ZIP entry path: " + std::string(rawEntryName);
            return result;
        }

        // Reject Unix symlinks encoded in external attributes (S_IFLNK == 0120000).
        const mz_uint32 unixMode = (stat.m_external_attr >> 16U) & 0xFFFFU;
        if ((unixMode & 0170000U) == 0120000U) {
            result.errorKind = UpdateErrorKind::ZipSlipDetected;
            result.errorDetail = "Rejected symlink entry in ZIP: " + *safeRel;
            return result;
        }

        const std::filesystem::path destPath = extractDir / std::filesystem::path(utf8ToWide(*safeRel));

        if (mz_zip_reader_is_file_a_directory(&zip, i)) {
            std::filesystem::create_directories(destPath, ec);
            if (ec) {
                result.errorKind = UpdateErrorKind::IoError;
                result.errorDetail = "Failed creating extracted directory: " + ec.message();
                return result;
            }
            continue;
        }

        if (stat.m_uncomp_size > kMaxSingleExtractedFileBytes ||
            totalExtractedBytes + stat.m_uncomp_size > kMaxTotalExtractedBytes) {
            result.errorKind = UpdateErrorKind::ExtractionFailed;
            result.errorDetail = "ZIP archive uncompressed size exceeds safety limit.";
            return result;
        }

        std::filesystem::create_directories(destPath.parent_path(), ec);
        if (ec) {
            result.errorKind = UpdateErrorKind::IoError;
            result.errorDetail = "Failed creating parent directory for extracted file: " + ec.message();
            return result;
        }

        std::ofstream outFile(destPath, std::ios::binary | std::ios::trunc);
        if (!outFile.is_open()) {
            result.errorKind = UpdateErrorKind::IoError;
            result.errorDetail = "Could not open output file for extraction.";
            return result;
        }

        ZipWriteCallbackContext ctx{};
        ctx.stream = &outFile;
        ctx.cancelFlag = cancelFlag;
        ctx.totalBytesWritten = &totalExtractedBytes;

        const mz_bool ok =
            mz_zip_reader_extract_to_callback(&zip, i, &zipWriteCallback, &ctx, 0);
        outFile.flush();
        outFile.close();

        if (!ok || ctx.cancelled || ctx.limitExceeded || ctx.writeError) {
            if (ctx.cancelled) {
                result.errorKind = UpdateErrorKind::Cancelled;
                result.errorDetail = "Extraction cancelled.";
            } else if (ctx.limitExceeded) {
                result.errorKind = UpdateErrorKind::ExtractionFailed;
                result.errorDetail = "Decompressed stream exceeded safety size limit.";
            } else {
                result.errorKind = UpdateErrorKind::ExtractionFailed;
                result.errorDetail = "Failed extracting ZIP entry: " + *safeRel;
            }
            return result;
        }
    }

    // Resolve staged package root:
    // 1. Flat layout: <extractDir>/Aidiediepaste.exe + Qt6Core.dll
    // 2. Single top-level folder (scripts/package-portable.ps1 layout):
    //    <extractDir>/Aidiediepaste-<ver>-win64-portable/Aidiediepaste.exe + Qt6Core.dll
    if (isValidStagedAppRoot(extractDir)) {
        result.ok = true;
        result.stagedRootDir = extractDir;
        return result;
    }

    std::vector<std::filesystem::path> topDirs;
    std::size_t topFiles = 0;
    for (const auto& entry : std::filesystem::directory_iterator(extractDir, ec)) {
        if (ec) {
            break;
        }
        if (entry.is_directory(ec) && !ec) {
            topDirs.push_back(entry.path());
        } else {
            ++topFiles;
        }
    }

    if (topFiles == 0 && topDirs.size() == 1U && isValidStagedAppRoot(topDirs.front())) {
        result.ok = true;
        result.stagedRootDir = topDirs.front();
        return result;
    }

    result.errorKind = UpdateErrorKind::InvalidPackageLayout;
    result.errorDetail = "Extracted ZIP does not contain a valid Aidiediepaste portable layout.";
    return result;
}

UpdateStageResult WinUpdateService::downloadVerifyAndStage(
    const core::UpdateReleaseInfo& release,
    const std::atomic_bool& cancelFlag,
    ProgressCallback onProgress) {
    UpdateStageResult result;
    result.version = release.version;

    resetUpdateDiagnosticsLog("stage_begin version=" + release.version +
                              " asset=" + release.zipAssetName);

    if (!core::isAllowedUpdateDownloadUrl(release.sha256SumsUrl) ||
        !core::isAllowedUpdateDownloadUrl(release.zipDownloadUrl)) {
        result.errorKind = UpdateErrorKind::DisallowedUrl;
        result.errorDetail = "Release download URL failed host allowlist validation.";
        appendUpdateDiagnosticsLog("stage_error disallowed_url");
        return result;
    }

    const std::filesystem::path updateTempBase = defaultUpdateTempRoot();
    if (updateTempBase.empty()) {
        result.errorKind = UpdateErrorKind::IoError;
        result.errorDetail = "Unable to resolve Windows temporary directory.";
        return result;
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::wstring verSafe = utf8ToWide(core::normalizeVersionTag(release.version));
    const std::filesystem::path sessionDir =
        updateTempBase / (L"v" + verSafe + L"_" + std::to_wstring(stamp));
    const std::filesystem::path downloadDir = sessionDir / L"download";
    const std::filesystem::path extractDir = sessionDir / L"extracted";

    std::error_code ec;
    std::filesystem::create_directories(downloadDir, ec);
    if (ec) {
        result.errorKind = UpdateErrorKind::IoError;
        result.errorDetail = "Could not create temp update staging folder: " + ec.message();
        return result;
    }

    auto cleanupOnFailure = [&sessionDir]() {
        std::error_code rmEc;
        std::filesystem::remove_all(sessionDir, rmEc);
    };

    // 1. Download SHA256SUMS.txt
    if (onProgress) {
        onProgress({UpdateStagePhase::FetchingChecksums, 0, 0});
    }
    std::string shaSumsText;
    shaSumsText.reserve(4096U);
    {
        ActiveHandleSlot slot{};
        const auto shaFetch = performHttpsGet(
            release.sha256SumsUrl,
            kMaxSha256SumsBytes,
            cancelFlag,
            [this, &slot](void* h, const std::atomic_bool* flag) {
                slot.handle = h;
                slot.cancelFlag = flag;
                registerActiveHandle(&slot);
            },
            [this, &slot]() { unregisterAndCloseHandle(&slot); },
            [&shaSumsText](const char* data, std::size_t len, std::uint64_t, std::uint64_t) {
                shaSumsText.append(data, len);
                return true;
            });
        if (!shaFetch.ok) {
            cleanupOnFailure();
            result.errorKind = shaFetch.errorKind;
            result.httpStatusCode = shaFetch.httpStatusCode;
            result.errorDetail = shaFetch.errorDetail;
            appendUpdateDiagnosticsLog("stage_error sha256sums_fetch detail=" +
                                       result.errorDetail);
            return result;
        }
    }

    const auto expectedSha256 = core::parseSha256SumsText(shaSumsText, release.zipAssetName);
    if (!expectedSha256.has_value()) {
        cleanupOnFailure();
        result.errorKind = UpdateErrorKind::Sha256Mismatch;
        result.errorDetail = "SHA256SUMS.txt does not contain a valid digest for " + release.zipAssetName;
        appendUpdateDiagnosticsLog("stage_error sha256sums_missing_entry");
        return result;
    }
    appendUpdateDiagnosticsLog("stage_checksums_ok");

    // 2. Stream portable ZIP directly to disk (64 KiB chunks, zero full-file RAM buffer).
    const auto safeZipFile = core::validateZipEntryRelativePath(release.zipAssetName);
    const std::filesystem::path zipFilePath =
        downloadDir / std::filesystem::path(utf8ToWide(
                          safeZipFile.has_value() ? *safeZipFile : std::string("update.zip")));

    if (onProgress) {
        onProgress({UpdateStagePhase::DownloadingZip, 0, release.zipSizeBytes});
    }
    {
        std::ofstream zipOut(zipFilePath, std::ios::binary | std::ios::trunc);
        if (!zipOut.is_open()) {
            cleanupOnFailure();
            result.errorKind = UpdateErrorKind::IoError;
            result.errorDetail = "Could not open temporary ZIP file for writing.";
            return result;
        }

        auto lastReport = std::chrono::steady_clock::now();
        ActiveHandleSlot slot{};
        const auto zipFetch = performHttpsGet(
            release.zipDownloadUrl,
            kMaxZipDownloadBytes,
            cancelFlag,
            [this, &slot](void* h, const std::atomic_bool* flag) {
                slot.handle = h;
                slot.cancelFlag = flag;
                registerActiveHandle(&slot);
            },
            [this, &slot]() { unregisterAndCloseHandle(&slot); },
            [&zipOut, &onProgress, &lastReport, knownSize = release.zipSizeBytes](
                const char* data,
                std::size_t len,
                std::uint64_t received,
                std::uint64_t headerTotal) {
                zipOut.write(data, static_cast<std::streamsize>(len));
                if (!zipOut.good()) {
                    return false;
                }
                const auto now = std::chrono::steady_clock::now();
                const std::uint64_t total = (headerTotal > 0) ? headerTotal : knownSize;
                if (onProgress &&
                    (now - lastReport >= std::chrono::milliseconds(60) ||
                     (total > 0 && received >= total))) {
                    lastReport = now;
                    onProgress({UpdateStagePhase::DownloadingZip, received, total});
                }
                return true;
            });

        zipOut.flush();
        zipOut.close();

        if (!zipFetch.ok) {
            cleanupOnFailure();
            result.errorKind = zipFetch.errorKind;
            result.httpStatusCode = zipFetch.httpStatusCode;
            result.errorDetail = zipFetch.errorDetail;
            appendUpdateDiagnosticsLog("stage_error zip_download detail=" + result.errorDetail);
            return result;
        }
        appendUpdateDiagnosticsLog("stage_zip_downloaded bytes=" +
                                   std::to_string(zipFetch.bytesReceived));
    }

    // 3. Streaming BCrypt SHA-256 verification — hard abort & delete temp file on mismatch.
    if (onProgress) {
        onProgress({UpdateStagePhase::VerifyingSha256, 0, 0});
    }
    std::string shaErr;
    const auto actualSha256 = computeFileSha256Hex(zipFilePath, &cancelFlag, &shaErr);
    if (!actualSha256.has_value()) {
        cleanupOnFailure();
        result.errorKind = cancelFlag.load(std::memory_order_relaxed)
            ? UpdateErrorKind::Cancelled
            : UpdateErrorKind::Sha256Mismatch;
        result.errorDetail = shaErr;
        appendUpdateDiagnosticsLog("stage_error sha256_compute detail=" + result.errorDetail);
        return result;
    }
    if (*actualSha256 != *expectedSha256) {
        cleanupOnFailure();
        result.errorKind = UpdateErrorKind::Sha256Mismatch;
        result.errorDetail =
            "SHA-256 mismatch: expected " + *expectedSha256 + ", got " + *actualSha256;
        appendUpdateDiagnosticsLog("stage_error sha256_mismatch");
        return result;
    }
    appendUpdateDiagnosticsLog("stage_sha256_verified");

    // 4. Zip-Slip-guarded in-process miniz extraction.
    if (onProgress) {
        onProgress({UpdateStagePhase::ExtractingZip, 0, 0});
    }
    const ZipExtractResult extracted =
        extractPortableZipSecurely(zipFilePath, extractDir, &cancelFlag);
    if (!extracted.ok) {
        cleanupOnFailure();
        result.errorKind = extracted.errorKind;
        result.errorDetail = extracted.errorDetail;
        appendUpdateDiagnosticsLog("stage_error extract detail=" + result.errorDetail);
        return result;
    }

    // Delete the downloaded ZIP immediately to save disk space once extraction succeeds.
    std::error_code rmZipEc;
    std::filesystem::remove(zipFilePath, rmZipEc);

    result.ok = true;
    result.stagedRootDir = std::filesystem::path(extracted.stagedRootDir).make_preferred();
    result.cleanupRootDir = std::filesystem::path(sessionDir).make_preferred();
    appendUpdateDiagnosticsLog("stage_ready stagedRoot=" +
                               wideToUtf8(result.stagedRootDir.wstring()));
    return result;
}

UpdateLaunchResult WinUpdateService::launchStagedUpdater(
    const UpdateStageResult& staged,
    const std::filesystem::path& targetDir,
    std::uint32_t currentPid) {
    UpdateLaunchResult res;
    const std::filesystem::path normStagedRoot =
        std::filesystem::path(staged.stagedRootDir).make_preferred();
    const std::filesystem::path normTargetDir =
        std::filesystem::path(targetDir).make_preferred();
    const std::filesystem::path normCleanupRoot =
        std::filesystem::path(staged.cleanupRootDir).make_preferred();

    const std::filesystem::path helperExe = normStagedRoot / L"Aidiediepaste.exe";
    appendUpdateDiagnosticsLog("launch_updater_begin waitPid=" + std::to_string(currentPid) +
                               " version=" + staged.version +
                               " stagedRoot=" + wideToUtf8(normStagedRoot.wstring()) +
                               " targetDir=" + wideToUtf8(normTargetDir.wstring()));

    std::error_code ec;
    if (!std::filesystem::is_regular_file(helperExe, ec) || ec) {
        res.errorKind = UpdateErrorKind::LaunchHelperFailed;
        res.errorDetail = "Staged updater executable not found.";
        appendUpdateDiagnosticsLog("launch_updater_error detail=" + res.errorDetail);
        return res;
    }

    std::wstring cmdLine = quoteWindowsCommandLineArg(helperExe.wstring());
    cmdLine += L" --apply-update";
    cmdLine += L" --wait-pid " + std::to_wstring(currentPid);
    cmdLine += L" --source-dir " + quoteWindowsCommandLineArg(normStagedRoot.wstring());
    cmdLine += L" --target-dir " + quoteWindowsCommandLineArg(normTargetDir.wstring());
    cmdLine += L" --cleanup-root " + quoteWindowsCommandLineArg(normCleanupRoot.wstring());
    cmdLine += L" --updated-version " + quoteWindowsCommandLineArg(utf8ToWide(staged.version));

    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    const BOOL ok = ::CreateProcessW(
        helperExe.c_str(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        0,
        nullptr,
        normStagedRoot.c_str(),
        &si,
        &pi);
    if (!ok) {
        const DWORD winErr = ::GetLastError();
        res.errorKind = UpdateErrorKind::LaunchHelperFailed;
        res.errorDetail = "CreateProcessW failed: " + std::to_string(winErr);
        appendUpdateDiagnosticsLog("launch_updater_error detail=" + res.errorDetail);
        return res;
    }

    const DWORD childPid = pi.dwProcessId;
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    res.ok = true;
    appendUpdateDiagnosticsLog("launch_updater_ok childPid=" + std::to_string(childPid));
    return res;
}

void WinUpdateService::cleanupStaleTempUpdates(
    const std::filesystem::path& explicitCleanupDir,
    const std::filesystem::path& explicitBackupDir) {
    // 1. Clean explicit backup directory inside <exe_dir> (only if named _update_backup_*).
    if (!explicitBackupDir.empty()) {
        const std::wstring fname = explicitBackupDir.filename().wstring();
        if (fname.rfind(L"_update_backup_", 0) == 0) {
            removePathWithBriefRetry(explicitBackupDir);
        }
    }

    // 2. Clean explicit staged cleanup root only if strictly inside %TEMP%\Aidiediepaste\update\.
    const std::filesystem::path tempRoot = defaultUpdateTempRoot();
    if (!explicitCleanupDir.empty() && !tempRoot.empty()) {
        std::error_code ec1;
        std::error_code ec2;
        const auto normRoot = std::filesystem::weakly_canonical(tempRoot, ec1);
        const auto normCleanup = std::filesystem::weakly_canonical(explicitCleanupDir, ec2);
        if (!ec1 && !ec2 && normCleanup != normRoot) {
            const std::wstring rootStr = normRoot.wstring();
            const std::wstring cleanStr = normCleanup.wstring();
            if (cleanStr.size() > rootStr.size() &&
                ::_wcsnicmp(cleanStr.c_str(), rootStr.c_str(), rootStr.size()) == 0 &&
                (cleanStr[rootStr.size()] == L'\\' || cleanStr[rootStr.size()] == L'/')) {
                removePathWithBriefRetry(normCleanup);
            }
        }
    }

    // 3. Prune stale (> 24 h) leftover folders under %TEMP%\Aidiediepaste\update\.
    if (tempRoot.empty()) {
        return;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(tempRoot, ec) || ec) {
        return;
    }

    const auto now = std::filesystem::file_time_type::clock::now();
    constexpr auto kMaxAge = std::chrono::hours(24);
    for (const auto& entry : std::filesystem::directory_iterator(tempRoot, ec)) {
        if (ec) {
            break;
        }
        std::error_code timeEc;
        const auto mtime = entry.last_write_time(timeEc);
        if (timeEc) {
            continue;
        }
        if (mtime < now && (now - mtime) > kMaxAge) {
            std::error_code rmEc;
            std::filesystem::remove_all(entry.path(), rmEc);
        }
    }
}

} // namespace aidiediepaste::platform
