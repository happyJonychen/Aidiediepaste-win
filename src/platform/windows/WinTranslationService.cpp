#include "platform/windows/WinTranslationService.h"

#include "core/translation/TranslationProtocol.h"
#include "core/version/AppInfo.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

namespace aidiediepaste::platform {
namespace {

constexpr int kResolveTimeoutMs = 5000;
constexpr int kConnectTimeoutMs = 8000;
constexpr int kSendTimeoutMs = 10000;
constexpr int kReceiveTimeoutMs = 30000;
constexpr std::size_t kMaxResponseBytes = 2U * 1024U * 1024U;
constexpr std::size_t kReadChunkBytes = 16U * 1024U;

std::string_view trimAscii(std::string_view sv) noexcept {
    while (!sv.empty() && static_cast<unsigned char>(sv.front()) <= 0x20U) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && static_cast<unsigned char>(sv.back()) <= 0x20U) {
        sv.remove_suffix(1);
    }
    return sv;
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

std::string bytesToLowerHex(const std::uint8_t* data, std::size_t size) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(size * 2U);
    for (std::size_t i = 0; i < size; ++i) {
        const std::uint8_t b = data[i];
        out.push_back(kHexDigits[(b >> 4U) & 0x0FU]);
        out.push_back(kHexDigits[b & 0x0FU]);
    }
    return out;
}

std::string computeBcryptHashHex(LPCWSTR algorithmId, std::string_view data) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (::BCryptOpenAlgorithmProvider(&hAlg, algorithmId, nullptr, 0) < 0) {
        return {};
    }
    struct AlgGuard {
        BCRYPT_ALG_HANDLE h = nullptr;
        ~AlgGuard() {
            if (h != nullptr) {
                ::BCryptCloseAlgorithmProvider(h, 0);
            }
        }
    } algGuard{hAlg};

    DWORD hashObjectSize = 0;
    DWORD cbData = 0;
    if (::BCryptGetProperty(hAlg,
                            BCRYPT_OBJECT_LENGTH,
                            reinterpret_cast<PUCHAR>(&hashObjectSize),
                            sizeof(hashObjectSize),
                            &cbData,
                            0) < 0 ||
        hashObjectSize == 0) {
        return {};
    }

    DWORD hashLength = 0;
    if (::BCryptGetProperty(hAlg,
                            BCRYPT_HASH_LENGTH,
                            reinterpret_cast<PUCHAR>(&hashLength),
                            sizeof(hashLength),
                            &cbData,
                            0) < 0 ||
        hashLength == 0) {
        return {};
    }

    std::vector<std::uint8_t> hashObject(hashObjectSize);
    std::vector<std::uint8_t> digest(hashLength);

    BCRYPT_HASH_HANDLE hHash = nullptr;
    if (::BCryptCreateHash(
            hAlg, &hHash, hashObject.data(), hashObjectSize, nullptr, 0, 0) < 0) {
        return {};
    }
    struct HashGuard {
        BCRYPT_HASH_HANDLE h = nullptr;
        ~HashGuard() {
            if (h != nullptr) {
                ::BCryptDestroyHash(h);
            }
        }
    } hashGuard{hHash};

    if (!data.empty()) {
        if (::BCryptHashData(
                hHash,
                reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())),
                static_cast<ULONG>(data.size()),
                0) < 0) {
            return {};
        }
    }

    if (::BCryptFinishHash(hHash, digest.data(), hashLength, 0) < 0) {
        return {};
    }

    return bytesToLowerHex(digest.data(), digest.size());
}

std::string generateRandomSaltHex() {
    std::array<std::uint8_t, 16> bytes{};
    if (::BCryptGenRandom(nullptr,
                          bytes.data(),
                          static_cast<ULONG>(bytes.size()),
                          BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0) {
        return bytesToLowerHex(bytes.data(), bytes.size());
    }
    const auto nowTicks =
        static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    return std::to_string(nowTicks);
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

struct CrackedTranslationUrl {
    bool isHttps = true;
    bool isLoopback = false;
    std::wstring host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    std::wstring objectPath; // lpszUrlPath + lpszExtraInfo (Safeguard 3: preserves query params!)
};

std::optional<CrackedTranslationUrl> crackTranslationUrl(std::string_view urlUtf8) {
    if (!core::isAllowedTranslationEndpointUrl(urlUtf8)) {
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
    if (comps.lpszHostName == nullptr || comps.dwHostNameLength == 0) {
        return std::nullopt;
    }

    const bool isHttps = (comps.nScheme == INTERNET_SCHEME_HTTPS);
    const bool isHttp = (comps.nScheme == INTERNET_SCHEME_HTTP);
    if (!isHttps && !isHttp) {
        return std::nullopt;
    }

    CrackedTranslationUrl out;
    out.isHttps = isHttps;
    out.host.assign(comps.lpszHostName, comps.dwHostNameLength);
    out.isLoopback = core::isLoopbackTranslationHost(wideToUtf8(out.host));
    if (!out.isHttps && !out.isLoopback) {
        return std::nullopt;
    }

    out.port = (comps.nPort != 0)
                   ? comps.nPort
                   : (out.isHttps ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);

    // Safeguard 3: concatenate lpszUrlPath + lpszExtraInfo so custom endpoints with query
    // parameters (e.g. ?api-version=...) are preserved verbatim.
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

TranslationErrorKind classifyWinHttpError(DWORD winErr,
                                          const std::shared_ptr<std::atomic_bool>& cancelFlag,
                                          bool shuttingDown) noexcept {
    if (shuttingDown || (cancelFlag && cancelFlag->load(std::memory_order_acquire)) ||
        winErr == ERROR_WINHTTP_OPERATION_CANCELLED || winErr == ERROR_INVALID_HANDLE) {
        return TranslationErrorKind::Cancelled;
    }
    if (winErr == ERROR_WINHTTP_TIMEOUT) {
        return TranslationErrorKind::Timeout;
    }
    return TranslationErrorKind::NetworkUnavailable;
}

void classifyHttpFailure(int httpStatus,
                         const core::TranslationProtocolParseResult& parsed,
                         TranslationResult& out) {
    out.ok = false;
    out.httpStatus = httpStatus;
    out.providerErrorCode = parsed.providerErrorCode;
    out.errorDetail = parsed.errorDetail;

    if (httpStatus == 401 || httpStatus == 403 || parsed.isAuthError) {
        out.errorKind = TranslationErrorKind::AuthFailed;
    } else if (httpStatus == 429 || httpStatus == 456 || parsed.isRateLimitError) {
        out.errorKind = TranslationErrorKind::RateLimited;
    } else if (!parsed.providerErrorCode.empty()) {
        out.errorKind = TranslationErrorKind::ProviderError;
    } else {
        out.errorKind = TranslationErrorKind::HttpError;
    }
}

void classifyBatchHttpFailure(int httpStatus,
                              const core::BatchTranslationProtocolParseResult& parsed,
                              BatchTranslationResult& out) {
    out.ok = false;
    out.httpStatus = httpStatus;
    out.providerErrorCode = parsed.providerErrorCode;
    out.errorDetail = parsed.errorDetail;

    if (httpStatus == 401 || httpStatus == 403 || parsed.isAuthError) {
        out.errorKind = TranslationErrorKind::AuthFailed;
    } else if (httpStatus == 429 || httpStatus == 456 || parsed.isRateLimitError) {
        out.errorKind = TranslationErrorKind::RateLimited;
    } else if (!parsed.providerErrorCode.empty()) {
        out.errorKind = TranslationErrorKind::ProviderError;
    } else {
        out.errorKind = TranslationErrorKind::HttpError;
    }
}

void classifyBatchParseFailure(int httpStatus,
                               const core::BatchTranslationProtocolParseResult& parsed,
                               BatchTranslationResult& out) {
    out.ok = false;
    out.httpStatus = httpStatus;
    out.providerErrorCode = parsed.providerErrorCode;
    out.errorDetail = parsed.errorDetail;
    if (parsed.isAuthError) {
        out.errorKind = TranslationErrorKind::AuthFailed;
    } else if (parsed.isRateLimitError) {
        out.errorKind = TranslationErrorKind::RateLimited;
    } else if (!parsed.providerErrorCode.empty()) {
        out.errorKind = TranslationErrorKind::ProviderError;
    } else {
        out.errorKind = TranslationErrorKind::ParseError;
    }
}

struct ChunkRange {
    std::size_t start = 0;
    std::size_t count = 0;
};

std::vector<ChunkRange> computeBatchChunks(std::span<const std::string> blocks,
                                           std::size_t maxChunkBytes,
                                           std::size_t maxChunkCount) {
    std::vector<ChunkRange> chunks;
    std::size_t i = 0;
    while (i < blocks.size()) {
        std::size_t count = 0;
        std::size_t bytes = 0;
        while (i + count < blocks.size()) {
            const std::size_t blockBytes = blocks[i + count].size() + 2U;
            if (count > 0U && (count >= maxChunkCount || bytes + blockBytes > maxChunkBytes)) {
                break;
            }
            bytes += blockBytes;
            ++count;
        }
        chunks.push_back(ChunkRange{i, count});
        i += count;
    }
    return chunks;
}

} // namespace

WinTranslationService::~WinTranslationService() {
    shutdown();
}

std::string WinTranslationService::computeSha256Hex(std::string_view data) {
    return computeBcryptHashHex(BCRYPT_SHA256_ALGORITHM, data);
}

std::string WinTranslationService::computeMd5Hex(std::string_view data) {
    return computeBcryptHashHex(BCRYPT_MD5_ALGORITHM, data);
}

void WinTranslationService::ensureWorkerStartedLocked() {
    if (!workerStarted_ && !shutdownRequested_.load(std::memory_order_acquire)) {
        workerStarted_ = true;
        workerThread_ = std::thread([this]() { workerLoop(); });
    }
}

void WinTranslationService::translateAsync(TranslationRequest request, TranslationCallback onDone) {
    if (!onDone) {
        return;
    }
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return;
    }

    PendingJob job;
    job.kind = PendingJob::Kind::Translate;
    job.callerGen = request.requestGeneration;
    job.cancelled = std::make_shared<std::atomic_bool>(false);
    job.translateRequest = std::move(request);
    job.translateCallback = std::move(onDone);

    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (shutdownRequested_.load(std::memory_order_acquire)) {
            return;
        }
        job.internalToken = ++currentToken_;
        queue_.push_back(std::move(job));
        ensureWorkerStartedLocked();
    }
    queueCv_.notify_one();
}

void WinTranslationService::translateBatchAsync(BatchTranslationRequest request,
                                                BatchTranslationCallback onDone) {
    if (!onDone) {
        return;
    }
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return;
    }

    PendingJob job;
    job.kind = PendingJob::Kind::TranslateBatch;
    job.callerGen = request.requestGeneration;
    job.cancelled = std::make_shared<std::atomic_bool>(false);
    job.batchRequest = std::move(request);
    job.batchCallback = std::move(onDone);

    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (shutdownRequested_.load(std::memory_order_acquire)) {
            return;
        }
        job.internalToken = ++currentToken_;
        queue_.push_back(std::move(job));
        ensureWorkerStartedLocked();
    }
    queueCv_.notify_one();
}

void WinTranslationService::fetchOpenAiModelsAsync(std::uint64_t requestGeneration,
                                                   std::string baseUrl,
                                                   std::string apiKey,
                                                   ModelsCallback onDone) {
    if (!onDone) {
        return;
    }
    if (shutdownRequested_.load(std::memory_order_acquire)) {
        return;
    }

    PendingJob job;
    job.kind = PendingJob::Kind::FetchModels;
    job.callerGen = requestGeneration;
    job.cancelled = std::make_shared<std::atomic_bool>(false);
    job.modelsBaseUrl = std::move(baseUrl);
    job.modelsApiKey = std::move(apiKey);
    job.modelsCallback = std::move(onDone);

    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (shutdownRequested_.load(std::memory_order_acquire)) {
            return;
        }
        job.internalToken = ++currentToken_;
        queue_.push_back(std::move(job));
        ensureWorkerStartedLocked();
    }
    queueCv_.notify_one();
}

void WinTranslationService::cancelPending(std::uint64_t callerGen) {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        for (auto it = queue_.begin(); it != queue_.end();) {
            if (callerGen == 0 || it->callerGen == callerGen) {
                if (it->cancelled) {
                    it->cancelled->store(true, std::memory_order_release);
                }
                it = queue_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // Safeguard 3: mutex + std::exchange guarantees WinHttpCloseHandle is invoked strictly once.
    void* handleToClose = nullptr;
    {
        std::lock_guard<std::mutex> lock(activeHandleMutex_);
        if (activeCancelFlag_ && (callerGen == 0 || activeCallerGen_ == callerGen)) {
            activeCancelFlag_->store(true, std::memory_order_release);
            handleToClose = std::exchange(activeRequestHandle_, nullptr);
        }
    }
    if (handleToClose != nullptr) {
        ::WinHttpCloseHandle(static_cast<HINTERNET>(handleToClose));
    }
}

void WinTranslationService::shutdown() {
    shutdownRequested_.store(true, std::memory_order_release);
    cancelPending(0);
    queueCv_.notify_all();

    std::thread threadToJoin;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (workerThread_.joinable()) {
            threadToJoin = std::move(workerThread_);
        }
        workerStarted_ = false;
    }
    if (threadToJoin.joinable()) {
        threadToJoin.join();
    }
}

void WinTranslationService::closeActiveRequestHandleIfPresent() noexcept {
    void* rawHandle = nullptr;
    {
        std::lock_guard<std::mutex> lock(activeHandleMutex_);
        rawHandle = std::exchange(activeRequestHandle_, nullptr);
    }
    if (rawHandle != nullptr) {
        ::WinHttpCloseHandle(static_cast<HINTERNET>(rawHandle));
    }
}

void WinTranslationService::workerLoop() {
    while (true) {
        PendingJob job;
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCv_.wait(lock, [this]() {
                return shutdownRequested_.load(std::memory_order_acquire) || !queue_.empty();
            });
            if (shutdownRequested_.load(std::memory_order_acquire)) {
                queue_.clear();
                return;
            }
            job = std::move(queue_.front());
            queue_.pop_front();
        }

        if (!job.cancelled || job.cancelled->load(std::memory_order_acquire) ||
            shutdownRequested_.load(std::memory_order_acquire)) {
            continue;
        }

        {
            std::lock_guard<std::mutex> lock(activeHandleMutex_);
            activeCallerGen_ = job.callerGen;
            activeCancelFlag_ = job.cancelled;
            activeRequestHandle_ = nullptr;
        }

        struct ActiveSlotCleaner {
            WinTranslationService* self = nullptr;
            ~ActiveSlotCleaner() {
                if (self != nullptr) {
                    self->closeActiveRequestHandleIfPresent();
                    std::lock_guard<std::mutex> lock(self->activeHandleMutex_);
                    self->activeCallerGen_ = 0;
                    self->activeCancelFlag_.reset();
                }
            }
        } activeCleaner{this};

        if (job.kind == PendingJob::Kind::Translate) {
            TranslationResult result = executeTranslate(job.translateRequest, job.cancelled);
            if (!job.cancelled->load(std::memory_order_acquire) &&
                !shutdownRequested_.load(std::memory_order_acquire) &&
                result.errorKind != TranslationErrorKind::Cancelled && job.translateCallback) {
                job.translateCallback(job.callerGen, std::move(result));
            }
        } else if (job.kind == PendingJob::Kind::TranslateBatch) {
            BatchTranslationResult result = executeBatchTranslate(job.batchRequest, job.cancelled);
            if (!job.cancelled->load(std::memory_order_acquire) &&
                !shutdownRequested_.load(std::memory_order_acquire) &&
                result.errorKind != TranslationErrorKind::Cancelled && job.batchCallback) {
                job.batchCallback(job.callerGen, std::move(result));
            }
        } else {
            ModelsFetchResult result =
                executeFetchModels(job.modelsBaseUrl, job.modelsApiKey, job.cancelled);
            if (!job.cancelled->load(std::memory_order_acquire) &&
                !shutdownRequested_.load(std::memory_order_acquire) &&
                result.errorKind != TranslationErrorKind::Cancelled && job.modelsCallback) {
                job.modelsCallback(job.callerGen, std::move(result));
            }
        }
    }
}

WinTranslationService::HttpResponseData WinTranslationService::performHttpRequest(
    std::string_view urlUtf8,
    bool isPost,
    std::string_view contentType,
    std::string_view authorizationHeader,
    std::string_view requestBodyUtf8,
    const std::shared_ptr<std::atomic_bool>& cancelFlag) {
    HttpResponseData out;

    const auto cracked = crackTranslationUrl(urlUtf8);
    if (!cracked.has_value()) {
        out.transportError = TranslationErrorKind::InvalidEndpointUrl;
        out.errorDetail = "Invalid or disallowed endpoint URL";
        return out;
    }

    if (shutdownRequested_.load(std::memory_order_acquire) ||
        (cancelFlag && cancelFlag->load(std::memory_order_acquire))) {
        out.transportError = TranslationErrorKind::Cancelled;
        return out;
    }

    const std::wstring userAgent =
        L"Aidiediepaste/" + utf8ToWide(core::kAppVersion);

    // Loopback (127.0.0.1 / localhost / [::1]) bypasses Windows system proxies/VPNs so local
    // Ollama and LM Studio endpoints work reliably; remote HTTPS respects AUTOMATIC_PROXY.
    HINTERNET rawSession = nullptr;
    if (cracked->isLoopback) {
        rawSession = ::WinHttpOpen(userAgent.c_str(),
                                   WINHTTP_ACCESS_TYPE_NO_PROXY,
                                   WINHTTP_NO_PROXY_NAME,
                                   WINHTTP_NO_PROXY_BYPASS,
                                   0);
    } else {
        rawSession = ::WinHttpOpen(userAgent.c_str(),
                                   WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                   WINHTTP_NO_PROXY_NAME,
                                   WINHTTP_NO_PROXY_BYPASS,
                                   0);
        if (rawSession == nullptr) {
            rawSession = ::WinHttpOpen(userAgent.c_str(),
                                       WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                       WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS,
                                       0);
        }
    }
    if (rawSession == nullptr) {
        out.transportError = classifyWinHttpError(
            ::GetLastError(), cancelFlag, shutdownRequested_.load(std::memory_order_acquire));
        out.errorDetail = "WinHttpOpen failed";
        return out;
    }
    ScopedWinHttpHandle hSession(rawSession);

    ::WinHttpSetTimeouts(
        hSession.handle, kResolveTimeoutMs, kConnectTimeoutMs, kSendTimeoutMs, kReceiveTimeoutMs);

    if (cracked->isHttps) {
        DWORD secureProtocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
        secureProtocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
        if (!::WinHttpSetOption(hSession.handle,
                                WINHTTP_OPTION_SECURE_PROTOCOLS,
                                &secureProtocols,
                                sizeof(secureProtocols))) {
            DWORD tls12Only = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            ::WinHttpSetOption(hSession.handle,
                               WINHTTP_OPTION_SECURE_PROTOCOLS,
                               &tls12Only,
                               sizeof(tls12Only));
        }
    }

    ScopedWinHttpHandle hConnect(::WinHttpConnect(
        hSession.handle, cracked->host.c_str(), cracked->port, 0));
    if (hConnect.handle == nullptr) {
        out.transportError = classifyWinHttpError(
            ::GetLastError(), cancelFlag, shutdownRequested_.load(std::memory_order_acquire));
        out.errorDetail = "WinHttpConnect failed";
        return out;
    }

    const DWORD requestFlags = cracked->isHttps ? WINHTTP_FLAG_SECURE : 0U;
    HINTERNET hRequest = ::WinHttpOpenRequest(hConnect.handle,
                                              isPost ? L"POST" : L"GET",
                                              cracked->objectPath.c_str(),
                                              nullptr,
                                              WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              requestFlags);
    if (hRequest == nullptr) {
        out.transportError = classifyWinHttpError(
            ::GetLastError(), cancelFlag, shutdownRequested_.load(std::memory_order_acquire));
        out.errorDetail = "WinHttpOpenRequest failed";
        return out;
    }

    // Register hRequest for single-close cooperative cancellation (Safeguard 3).
    bool abortedBeforeRegister = false;
    {
        std::lock_guard<std::mutex> lock(activeHandleMutex_);
        if (shutdownRequested_.load(std::memory_order_acquire) ||
            (cancelFlag && cancelFlag->load(std::memory_order_acquire))) {
            abortedBeforeRegister = true;
        } else {
            activeRequestHandle_ = hRequest;
        }
    }
    if (abortedBeforeRegister) {
        ::WinHttpCloseHandle(hRequest);
        out.transportError = TranslationErrorKind::Cancelled;
        return out;
    }

    struct ActiveHandleGuard {
        WinTranslationService* self = nullptr;
        ~ActiveHandleGuard() {
            if (self != nullptr) {
                self->closeActiveRequestHandleIfPresent();
            }
        }
    } requestGuard{this};

    // Never follow HTTP redirects automatically (prevents leaking Authorization headers).
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    ::WinHttpSetOption(
        hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    std::wstring headers = L"Accept: application/json\r\n";
    if (!contentType.empty()) {
        headers += L"Content-Type: " + utf8ToWide(contentType) + L"\r\n";
    }
    if (!authorizationHeader.empty()) {
        headers += L"Authorization: " + utf8ToWide(authorizationHeader) + L"\r\n";
    }

    const BOOL sendOk = ::WinHttpSendRequest(
        hRequest,
        headers.c_str(),
        static_cast<DWORD>(headers.size()),
        requestBodyUtf8.empty()
            ? WINHTTP_NO_REQUEST_DATA
            : const_cast<char*>(requestBodyUtf8.data()),
        static_cast<DWORD>(requestBodyUtf8.size()),
        static_cast<DWORD>(requestBodyUtf8.size()),
        0);

    // Scrub sensitive Authorization header from stack string immediately after sending.
    if (!headers.empty()) {
        ::SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
    }

    if (!sendOk) {
        out.transportError = classifyWinHttpError(
            ::GetLastError(), cancelFlag, shutdownRequested_.load(std::memory_order_acquire));
        out.errorDetail = "WinHttpSendRequest failed";
        return out;
    }

    if (!::WinHttpReceiveResponse(hRequest, nullptr)) {
        out.transportError = classifyWinHttpError(
            ::GetLastError(), cancelFlag, shutdownRequested_.load(std::memory_order_acquire));
        out.errorDetail = "WinHttpReceiveResponse failed";
        return out;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (!::WinHttpQueryHeaders(hRequest,
                               WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX,
                               &statusCode,
                               &statusSize,
                               WINHTTP_NO_HEADER_INDEX)) {
        out.transportError = classifyWinHttpError(
            ::GetLastError(), cancelFlag, shutdownRequested_.load(std::memory_order_acquire));
        out.errorDetail = "WinHttpQueryHeaders failed";
        return out;
    }

    std::string body;
    std::vector<char> chunk(kReadChunkBytes);
    while (true) {
        if (shutdownRequested_.load(std::memory_order_acquire) ||
            (cancelFlag && cancelFlag->load(std::memory_order_acquire))) {
            out.transportError = TranslationErrorKind::Cancelled;
            return out;
        }

        DWORD available = 0;
        if (!::WinHttpQueryDataAvailable(hRequest, &available)) {
            out.transportError = classifyWinHttpError(
                ::GetLastError(), cancelFlag, shutdownRequested_.load(std::memory_order_acquire));
            out.errorDetail = "WinHttpQueryDataAvailable failed";
            return out;
        }
        if (available == 0) {
            break;
        }

        const DWORD toRead = static_cast<DWORD>(
            (std::min<std::size_t>)(static_cast<std::size_t>(available), chunk.size()));
        DWORD bytesRead = 0;
        if (!::WinHttpReadData(hRequest, chunk.data(), toRead, &bytesRead)) {
            out.transportError = classifyWinHttpError(
                ::GetLastError(), cancelFlag, shutdownRequested_.load(std::memory_order_acquire));
            out.errorDetail = "WinHttpReadData failed";
            return out;
        }
        if (bytesRead == 0) {
            break;
        }
        if (body.size() + static_cast<std::size_t>(bytesRead) > kMaxResponseBytes) {
            out.transportError = TranslationErrorKind::ParseError;
            out.errorDetail = "Response exceeded maximum allowed size";
            return out;
        }
        body.append(chunk.data(), static_cast<std::size_t>(bytesRead));
    }

    out.transportOk = true;
    out.httpStatus = static_cast<int>(statusCode);
    out.bodyUtf8 = std::move(body);
    return out;
}

TranslationResult WinTranslationService::executeTranslate(
    const TranslationRequest& req,
    const std::shared_ptr<std::atomic_bool>& cancelFlag) {
    TranslationResult out;

    const std::string_view trimmedSource = trimAscii(req.sourceText);
    if (trimmedSource.empty()) {
        out.errorKind = TranslationErrorKind::EmptyText;
        return out;
    }

    const core::TranslationTargetLanguage effectiveTarget =
        core::resolveEffectiveTargetLanguage(req.targetLanguage, trimmedSource);
    out.resolvedTargetLanguage = effectiveTarget;

    switch (req.provider) {
    case core::TranslationProvider::OpenAiCompatible: {
        const std::string_view baseUrl = trimAscii(req.openAiBaseUrl);
        const std::string_view model = trimAscii(req.openAiModel);
        const std::string_view apiKey = trimAscii(req.openAiApiKey);
        if (baseUrl.empty() || model.empty() || (!req.openAiApiKeyOptional && apiKey.empty())) {
            out.errorKind = TranslationErrorKind::NotConfigured;
            return out;
        }

        const std::string endpoint = core::buildOpenAiChatCompletionsUrl(baseUrl);
        if (endpoint.empty()) {
            out.errorKind = TranslationErrorKind::InvalidEndpointUrl;
            return out;
        }

        const std::string body =
            core::buildOpenAiChatRequestJson(model, trimmedSource, effectiveTarget);
        std::string authHeader;
        if (!apiKey.empty()) {
            authHeader = "Bearer " + std::string(apiKey);
        }

        const HttpResponseData http = performHttpRequest(
            endpoint, true, "application/json; charset=utf-8", authHeader, body, cancelFlag);
        if (!authHeader.empty()) {
            ::SecureZeroMemory(authHeader.data(), authHeader.size());
        }
        if (!http.transportOk) {
            out.errorKind = http.transportError;
            out.errorDetail = http.errorDetail;
            return out;
        }

        const core::TranslationProtocolParseResult parsed =
            core::parseOpenAiChatResponseJson(http.bodyUtf8);
        if (http.httpStatus < 200 || http.httpStatus >= 300) {
            classifyHttpFailure(http.httpStatus, parsed, out);
            return out;
        }
        if (!parsed.ok) {
            out.httpStatus = http.httpStatus;
            out.providerErrorCode = parsed.providerErrorCode;
            out.errorDetail = parsed.errorDetail;
            out.errorKind = parsed.isAuthError
                                ? TranslationErrorKind::AuthFailed
                                : (parsed.isRateLimitError
                                       ? TranslationErrorKind::RateLimited
                                       : TranslationErrorKind::ParseError);
            return out;
        }

        out.ok = true;
        out.httpStatus = http.httpStatus;
        out.translatedText = parsed.translatedText;
        return out;
    }

    case core::TranslationProvider::Youdao: {
        const std::string_view appKey = trimAscii(req.youdaoAppKey);
        const std::string_view appSecret = trimAscii(req.youdaoAppSecret);
        if (appKey.empty() || appSecret.empty()) {
            out.errorKind = TranslationErrorKind::NotConfigured;
            return out;
        }

        const std::string salt = generateRandomSaltHex();
        const auto curtimeNum = std::chrono::duration_cast<std::chrono::seconds>(
                                    std::chrono::system_clock::now().time_since_epoch())
                                    .count();
        const std::string curtimeSec = std::to_string(curtimeNum);

        // Safeguard 2: hash raw un-encoded UTF-8 source text; percent-encode strictly in form body.
        std::string signPlaintext = core::buildYoudaoSignPlaintext(
            appKey, trimmedSource, salt, curtimeSec, appSecret);
        const std::string signHex = computeSha256Hex(signPlaintext);
        if (!signPlaintext.empty()) {
            ::SecureZeroMemory(signPlaintext.data(), signPlaintext.size());
        }
        if (signHex.empty()) {
            out.errorKind = TranslationErrorKind::ProviderError;
            out.errorDetail = "SHA-256 signing failed";
            return out;
        }

        const std::string formBody = core::buildYoudaoFormBody(
            trimmedSource, effectiveTarget, appKey, salt, curtimeSec, signHex);

        const HttpResponseData http =
            performHttpRequest(core::kYoudaoTranslateEndpointUrl,
                               true,
                               "application/x-www-form-urlencoded; charset=utf-8",
                               {},
                               formBody,
                               cancelFlag);
        if (!http.transportOk) {
            out.errorKind = http.transportError;
            out.errorDetail = http.errorDetail;
            return out;
        }

        const core::TranslationProtocolParseResult parsed =
            core::parseYoudaoResponseJson(http.bodyUtf8);
        if (http.httpStatus < 200 || http.httpStatus >= 300) {
            classifyHttpFailure(http.httpStatus, parsed, out);
            return out;
        }
        if (!parsed.ok) {
            out.httpStatus = http.httpStatus;
            out.providerErrorCode = parsed.providerErrorCode;
            out.errorDetail = parsed.errorDetail;
            if (parsed.isAuthError) {
                out.errorKind = TranslationErrorKind::AuthFailed;
            } else if (parsed.isRateLimitError) {
                out.errorKind = TranslationErrorKind::RateLimited;
            } else if (!parsed.providerErrorCode.empty()) {
                out.errorKind = TranslationErrorKind::ProviderError;
            } else {
                out.errorKind = TranslationErrorKind::ParseError;
            }
            return out;
        }

        out.ok = true;
        out.httpStatus = http.httpStatus;
        out.translatedText = parsed.translatedText;
        return out;
    }

    case core::TranslationProvider::Baidu: {
        const std::string_view appId = trimAscii(req.baiduAppId);
        const std::string_view secretKey = trimAscii(req.baiduSecretKey);
        if (appId.empty() || secretKey.empty()) {
            out.errorKind = TranslationErrorKind::NotConfigured;
            return out;
        }

        const std::string salt = generateRandomSaltHex();

        // Safeguard 2: hash raw un-encoded UTF-8 source text; percent-encode strictly in form body.
        std::string signPlaintext =
            core::buildBaiduSignPlaintext(appId, trimmedSource, salt, secretKey);
        const std::string signHex = computeMd5Hex(signPlaintext);
        if (!signPlaintext.empty()) {
            ::SecureZeroMemory(signPlaintext.data(), signPlaintext.size());
        }
        if (signHex.empty()) {
            out.errorKind = TranslationErrorKind::ProviderError;
            out.errorDetail = "MD5 signing failed";
            return out;
        }

        const std::string formBody =
            core::buildBaiduFormBody(trimmedSource, effectiveTarget, appId, salt, signHex);

        const HttpResponseData http =
            performHttpRequest(core::kBaiduTranslateEndpointUrl,
                               true,
                               "application/x-www-form-urlencoded; charset=utf-8",
                               {},
                               formBody,
                               cancelFlag);
        if (!http.transportOk) {
            out.errorKind = http.transportError;
            out.errorDetail = http.errorDetail;
            return out;
        }

        const core::TranslationProtocolParseResult parsed =
            core::parseBaiduResponseJson(http.bodyUtf8);
        if (http.httpStatus < 200 || http.httpStatus >= 300) {
            classifyHttpFailure(http.httpStatus, parsed, out);
            return out;
        }
        if (!parsed.ok) {
            out.httpStatus = http.httpStatus;
            out.providerErrorCode = parsed.providerErrorCode;
            out.errorDetail = parsed.errorDetail;
            if (parsed.isAuthError) {
                out.errorKind = TranslationErrorKind::AuthFailed;
            } else if (parsed.isRateLimitError) {
                out.errorKind = TranslationErrorKind::RateLimited;
            } else if (!parsed.providerErrorCode.empty()) {
                out.errorKind = TranslationErrorKind::ProviderError;
            } else {
                out.errorKind = TranslationErrorKind::ParseError;
            }
            return out;
        }

        out.ok = true;
        out.httpStatus = http.httpStatus;
        out.translatedText = parsed.translatedText;
        return out;
    }

    case core::TranslationProvider::DeepL: {
        const std::string_view authKey = trimAscii(req.deepLAuthKey);
        if (authKey.empty()) {
            out.errorKind = TranslationErrorKind::NotConfigured;
            return out;
        }

        const std::string endpoint = core::resolveDeepLEndpointUrl(authKey);
        const std::string body = core::buildDeepLRequestJson(trimmedSource, effectiveTarget);
        std::string authHeader = "DeepL-Auth-Key " + std::string(authKey);

        const HttpResponseData http = performHttpRequest(
            endpoint, true, "application/json; charset=utf-8", authHeader, body, cancelFlag);
        if (!authHeader.empty()) {
            ::SecureZeroMemory(authHeader.data(), authHeader.size());
        }
        if (!http.transportOk) {
            out.errorKind = http.transportError;
            out.errorDetail = http.errorDetail;
            return out;
        }

        const core::TranslationProtocolParseResult parsed =
            core::parseDeepLResponseJson(http.bodyUtf8);
        if (http.httpStatus < 200 || http.httpStatus >= 300) {
            classifyHttpFailure(http.httpStatus, parsed, out);
            return out;
        }
        if (!parsed.ok) {
            out.httpStatus = http.httpStatus;
            out.errorDetail = parsed.errorDetail;
            out.errorKind = TranslationErrorKind::ParseError;
            return out;
        }

        out.ok = true;
        out.httpStatus = http.httpStatus;
        out.translatedText = parsed.translatedText;
        return out;
    }
    }

    out.errorKind = TranslationErrorKind::NotConfigured;
    return out;
}

BatchTranslationResult WinTranslationService::executeBatchTranslate(
    const BatchTranslationRequest& req,
    const std::shared_ptr<std::atomic_bool>& cancelFlag) {
    BatchTranslationResult out;

    bool hasAnyText = false;
    for (const auto& block : req.sourceBlocks) {
        if (!trimAscii(block).empty()) {
            hasAnyText = true;
            break;
        }
    }
    if (req.sourceBlocks.empty() || !hasAnyText) {
        out.errorKind = TranslationErrorKind::EmptyText;
        return out;
    }

    // Resolve AutoZhEn ONCE across combined block text so every overlay block shares one target.
    const core::TranslationTargetLanguage effectiveTarget =
        core::resolveEffectiveBatchTargetLanguage(req.targetLanguage, req.sourceBlocks);
    out.resolvedTargetLanguage = effectiveTarget;

    const auto isAborted = [&]() noexcept {
        return shutdownRequested_.load(std::memory_order_acquire) ||
               (cancelFlag && cancelFlag->load(std::memory_order_acquire));
    };

    constexpr std::size_t kMaxBatchPayloadBytes = 3800U;

    switch (req.provider) {
    case core::TranslationProvider::OpenAiCompatible: {
        const std::string_view baseUrl = trimAscii(req.openAiBaseUrl);
        const std::string_view model = trimAscii(req.openAiModel);
        const std::string_view apiKey = trimAscii(req.openAiApiKey);
        if (baseUrl.empty() || model.empty() || (!req.openAiApiKeyOptional && apiKey.empty())) {
            out.errorKind = TranslationErrorKind::NotConfigured;
            return out;
        }

        const std::string endpoint = core::buildOpenAiChatCompletionsUrl(baseUrl);
        if (endpoint.empty()) {
            out.errorKind = TranslationErrorKind::InvalidEndpointUrl;
            return out;
        }

        const auto chunks = computeBatchChunks(req.sourceBlocks, kMaxBatchPayloadBytes, 30U);
        out.translatedBlocks.reserve(req.sourceBlocks.size());

        for (const auto& chunk : chunks) {
            if (isAborted()) {
                out.errorKind = TranslationErrorKind::Cancelled;
                return out;
            }
            const std::span<const std::string> slice(
                req.sourceBlocks.data() + chunk.start, chunk.count);
            const std::string body =
                core::buildOpenAiBatchChatRequestJson(model, slice, effectiveTarget);
            std::string authHeader;
            if (!apiKey.empty()) {
                authHeader = "Bearer " + std::string(apiKey);
            }

            const HttpResponseData http = performHttpRequest(
                endpoint, true, "application/json; charset=utf-8", authHeader, body, cancelFlag);
            if (!authHeader.empty()) {
                ::SecureZeroMemory(authHeader.data(), authHeader.size());
            }
            if (!http.transportOk) {
                out.errorKind = http.transportError;
                out.errorDetail = http.errorDetail;
                return out;
            }

            const core::BatchTranslationProtocolParseResult parsed =
                core::parseOpenAiBatchChatResponseJson(http.bodyUtf8, chunk.count);
            if (http.httpStatus < 200 || http.httpStatus >= 300) {
                classifyBatchHttpFailure(http.httpStatus, parsed, out);
                return out;
            }
            if (!parsed.ok) {
                classifyBatchParseFailure(http.httpStatus, parsed, out);
                return out;
            }
            out.httpStatus = http.httpStatus;
            for (const auto& item : parsed.translations) {
                out.translatedBlocks.push_back(item);
            }
        }

        out.ok = (out.translatedBlocks.size() == req.sourceBlocks.size());
        if (!out.ok) {
            out.errorKind = TranslationErrorKind::ParseError;
        }
        return out;
    }

    case core::TranslationProvider::Youdao: {
        const std::string_view appKey = trimAscii(req.youdaoAppKey);
        const std::string_view appSecret = trimAscii(req.youdaoAppSecret);
        if (appKey.empty() || appSecret.empty()) {
            out.errorKind = TranslationErrorKind::NotConfigured;
            return out;
        }

        const auto chunks = computeBatchChunks(req.sourceBlocks, kMaxBatchPayloadBytes, 30U);
        out.translatedBlocks.reserve(req.sourceBlocks.size());

        for (const auto& chunk : chunks) {
            if (isAborted()) {
                out.errorKind = TranslationErrorKind::Cancelled;
                return out;
            }
            const std::span<const std::string> slice(
                req.sourceBlocks.data() + chunk.start, chunk.count);
            const std::string joinedPayload = core::prepareMultilineBatchPayload(slice);
            const std::string salt = generateRandomSaltHex();
            const auto curtimeNum = std::chrono::duration_cast<std::chrono::seconds>(
                                        std::chrono::system_clock::now().time_since_epoch())
                                        .count();
            const std::string curtimeSec = std::to_string(curtimeNum);

            std::string signPlaintext = core::buildYoudaoSignPlaintext(
                appKey, joinedPayload, salt, curtimeSec, appSecret);
            const std::string signHex = computeSha256Hex(signPlaintext);
            if (!signPlaintext.empty()) {
                ::SecureZeroMemory(signPlaintext.data(), signPlaintext.size());
            }
            if (signHex.empty()) {
                out.errorKind = TranslationErrorKind::ProviderError;
                out.errorDetail = "SHA-256 signing failed";
                return out;
            }

            const std::string formBody = core::buildYoudaoFormBody(
                joinedPayload, effectiveTarget, appKey, salt, curtimeSec, signHex);

            const HttpResponseData http = performHttpRequest(
                core::kYoudaoTranslateEndpointUrl,
                true,
                "application/x-www-form-urlencoded; charset=utf-8",
                {},
                formBody,
                cancelFlag);
            if (!http.transportOk) {
                out.errorKind = http.transportError;
                out.errorDetail = http.errorDetail;
                return out;
            }

            const core::BatchTranslationProtocolParseResult parsed =
                core::parseYoudaoBatchResponseJson(http.bodyUtf8, chunk.count);
            if (http.httpStatus < 200 || http.httpStatus >= 300) {
                classifyBatchHttpFailure(http.httpStatus, parsed, out);
                return out;
            }
            if (!parsed.ok) {
                classifyBatchParseFailure(http.httpStatus, parsed, out);
                return out;
            }
            out.httpStatus = http.httpStatus;
            for (const auto& item : parsed.translations) {
                out.translatedBlocks.push_back(item);
            }
        }

        out.ok = (out.translatedBlocks.size() == req.sourceBlocks.size());
        if (!out.ok) {
            out.errorKind = TranslationErrorKind::ParseError;
        }
        return out;
    }

    case core::TranslationProvider::Baidu: {
        const std::string_view appId = trimAscii(req.baiduAppId);
        const std::string_view secretKey = trimAscii(req.baiduSecretKey);
        if (appId.empty() || secretKey.empty()) {
            out.errorKind = TranslationErrorKind::NotConfigured;
            return out;
        }

        const auto chunks = computeBatchChunks(req.sourceBlocks, kMaxBatchPayloadBytes, 30U);
        out.translatedBlocks.reserve(req.sourceBlocks.size());

        for (const auto& chunk : chunks) {
            if (isAborted()) {
                out.errorKind = TranslationErrorKind::Cancelled;
                return out;
            }
            const std::span<const std::string> slice(
                req.sourceBlocks.data() + chunk.start, chunk.count);
            const std::string joinedPayload = core::prepareMultilineBatchPayload(slice);
            const std::string salt = generateRandomSaltHex();

            std::string signPlaintext =
                core::buildBaiduSignPlaintext(appId, joinedPayload, salt, secretKey);
            const std::string signHex = computeMd5Hex(signPlaintext);
            if (!signPlaintext.empty()) {
                ::SecureZeroMemory(signPlaintext.data(), signPlaintext.size());
            }
            if (signHex.empty()) {
                out.errorKind = TranslationErrorKind::ProviderError;
                out.errorDetail = "MD5 signing failed";
                return out;
            }

            const std::string formBody =
                core::buildBaiduFormBody(joinedPayload, effectiveTarget, appId, salt, signHex);

            const HttpResponseData http = performHttpRequest(
                core::kBaiduTranslateEndpointUrl,
                true,
                "application/x-www-form-urlencoded; charset=utf-8",
                {},
                formBody,
                cancelFlag);
            if (!http.transportOk) {
                out.errorKind = http.transportError;
                out.errorDetail = http.errorDetail;
                return out;
            }

            const core::BatchTranslationProtocolParseResult parsed =
                core::parseBaiduBatchResponseJson(http.bodyUtf8, chunk.count);
            if (http.httpStatus < 200 || http.httpStatus >= 300) {
                classifyBatchHttpFailure(http.httpStatus, parsed, out);
                return out;
            }
            if (!parsed.ok) {
                classifyBatchParseFailure(http.httpStatus, parsed, out);
                return out;
            }
            out.httpStatus = http.httpStatus;
            for (const auto& item : parsed.translations) {
                out.translatedBlocks.push_back(item);
            }
        }

        out.ok = (out.translatedBlocks.size() == req.sourceBlocks.size());
        if (!out.ok) {
            out.errorKind = TranslationErrorKind::ParseError;
        }
        return out;
    }

    case core::TranslationProvider::DeepL: {
        const std::string_view authKey = trimAscii(req.deepLAuthKey);
        if (authKey.empty()) {
            out.errorKind = TranslationErrorKind::NotConfigured;
            return out;
        }

        const std::string endpoint = core::resolveDeepLEndpointUrl(authKey);
        // DeepL allows up to 50 text items per request; cap safely at 40.
        const auto chunks = computeBatchChunks(req.sourceBlocks, 8192U, 40U);
        out.translatedBlocks.reserve(req.sourceBlocks.size());

        for (const auto& chunk : chunks) {
            if (isAborted()) {
                out.errorKind = TranslationErrorKind::Cancelled;
                return out;
            }
            const std::span<const std::string> slice(
                req.sourceBlocks.data() + chunk.start, chunk.count);
            const std::string body = core::buildDeepLBatchRequestJson(slice, effectiveTarget);
            std::string authHeader = "DeepL-Auth-Key " + std::string(authKey);

            const HttpResponseData http = performHttpRequest(
                endpoint, true, "application/json; charset=utf-8", authHeader, body, cancelFlag);
            if (!authHeader.empty()) {
                ::SecureZeroMemory(authHeader.data(), authHeader.size());
            }
            if (!http.transportOk) {
                out.errorKind = http.transportError;
                out.errorDetail = http.errorDetail;
                return out;
            }

            const core::BatchTranslationProtocolParseResult parsed =
                core::parseDeepLBatchResponseJson(http.bodyUtf8, chunk.count);
            if (http.httpStatus < 200 || http.httpStatus >= 300) {
                classifyBatchHttpFailure(http.httpStatus, parsed, out);
                return out;
            }
            if (!parsed.ok) {
                classifyBatchParseFailure(http.httpStatus, parsed, out);
                return out;
            }
            out.httpStatus = http.httpStatus;
            for (const auto& item : parsed.translations) {
                out.translatedBlocks.push_back(item);
            }
        }

        out.ok = (out.translatedBlocks.size() == req.sourceBlocks.size());
        if (!out.ok) {
            out.errorKind = TranslationErrorKind::ParseError;
        }
        return out;
    }
    }

    out.errorKind = TranslationErrorKind::NotConfigured;
    return out;
}

ModelsFetchResult WinTranslationService::executeFetchModels(
    std::string_view baseUrl,
    std::string_view apiKey,
    const std::shared_ptr<std::atomic_bool>& cancelFlag) {
    ModelsFetchResult out;

    const std::string_view trimmedBaseUrl = trimAscii(baseUrl);
    if (trimmedBaseUrl.empty()) {
        out.errorKind = TranslationErrorKind::NotConfigured;
        return out;
    }

    const std::string endpoint = core::buildOpenAiModelsUrl(trimmedBaseUrl);
    if (endpoint.empty()) {
        out.errorKind = TranslationErrorKind::InvalidEndpointUrl;
        return out;
    }

    const std::string_view trimmedKey = trimAscii(apiKey);
    std::string authHeader;
    if (!trimmedKey.empty()) {
        authHeader = "Bearer " + std::string(trimmedKey);
    }

    const HttpResponseData http =
        performHttpRequest(endpoint, false, {}, authHeader, {}, cancelFlag);
    if (!authHeader.empty()) {
        ::SecureZeroMemory(authHeader.data(), authHeader.size());
    }
    if (!http.transportOk) {
        out.errorKind = http.transportError;
        out.errorDetail = http.errorDetail;
        return out;
    }

    const core::OpenAiModelsParseResult parsed =
        core::parseOpenAiModelsResponseJson(http.bodyUtf8);
    if (http.httpStatus < 200 || http.httpStatus >= 300) {
        out.httpStatus = http.httpStatus;
        out.errorDetail = parsed.errorDetail;
        if (http.httpStatus == 401 || http.httpStatus == 403 || parsed.isAuthError) {
            out.errorKind = TranslationErrorKind::AuthFailed;
        } else if (http.httpStatus == 429) {
            out.errorKind = TranslationErrorKind::RateLimited;
        } else {
            out.errorKind = TranslationErrorKind::HttpError;
        }
        return out;
    }

    if (!parsed.ok) {
        out.httpStatus = http.httpStatus;
        out.errorDetail = parsed.errorDetail;
        out.errorKind = TranslationErrorKind::ParseError;
        return out;
    }

    out.ok = true;
    out.httpStatus = http.httpStatus;
    out.models = parsed.models;
    return out;
}

} // namespace aidiediepaste::platform
