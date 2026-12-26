#pragma once

#include "platform/ITranslationService.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace aidiediepaste::platform {

// Native Windows WinHTTP + CNG BCrypt translation engine.
// Zero Qt6Network dependency, zero new shipped DLLs, lazy background worker thread,
// non-colliding per-caller request queue, and single-close WinHTTP handle cancellation.
class WinTranslationService final : public ITranslationService {
public:
    WinTranslationService() = default;
    ~WinTranslationService() override;

    WinTranslationService(const WinTranslationService&) = delete;
    WinTranslationService& operator=(const WinTranslationService&) = delete;

    void translateAsync(TranslationRequest request, TranslationCallback onDone) override;
    void translateBatchAsync(BatchTranslationRequest request,
                             BatchTranslationCallback onDone) override;
    void fetchOpenAiModelsAsync(std::uint64_t requestGeneration,
                                std::string baseUrl,
                                std::string apiKey,
                                ModelsCallback onDone) override;
    void cancelPending(std::uint64_t callerGen) override;
    void shutdown() override;

    // Offline-testable Windows CNG BCrypt hash helpers (lowercase hex).
    [[nodiscard]] static std::string computeSha256Hex(std::string_view data);
    [[nodiscard]] static std::string computeMd5Hex(std::string_view data);

private:
    struct PendingJob {
        enum class Kind { Translate, TranslateBatch, FetchModels };
        Kind kind = Kind::Translate;
        std::uint64_t internalToken = 0;
        std::uint64_t callerGen = 0;
        std::shared_ptr<std::atomic_bool> cancelled;

        TranslationRequest translateRequest;
        TranslationCallback translateCallback;

        BatchTranslationRequest batchRequest;
        BatchTranslationCallback batchCallback;

        std::string modelsBaseUrl;
        std::string modelsApiKey;
        ModelsCallback modelsCallback;
    };

    struct HttpResponseData {
        bool transportOk = false;
        TranslationErrorKind transportError = TranslationErrorKind::None;
        int httpStatus = 0;
        std::string bodyUtf8;
        std::string errorDetail;
    };

    void ensureWorkerStartedLocked();
    void workerLoop();

    [[nodiscard]] TranslationResult executeTranslate(const TranslationRequest& req,
                                                     const std::shared_ptr<std::atomic_bool>& cancelFlag);
    [[nodiscard]] BatchTranslationResult executeBatchTranslate(
        const BatchTranslationRequest& req,
        const std::shared_ptr<std::atomic_bool>& cancelFlag);
    [[nodiscard]] ModelsFetchResult executeFetchModels(std::string_view baseUrl,
                                                       std::string_view apiKey,
                                                       const std::shared_ptr<std::atomic_bool>& cancelFlag);
    [[nodiscard]] HttpResponseData performHttpRequest(std::string_view urlUtf8,
                                                      bool isPost,
                                                      std::string_view contentType,
                                                      std::string_view authorizationHeader,
                                                      std::string_view requestBodyUtf8,
                                                      const std::shared_ptr<std::atomic_bool>& cancelFlag);

    void closeActiveRequestHandleIfPresent() noexcept;

    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<PendingJob> queue_;
    std::uint64_t currentToken_ = 0;
    std::atomic_bool shutdownRequested_{false};
    bool workerStarted_ = false;
    std::thread workerThread_;

    // Guards the currently executing WinHTTP request handle for single-close cancellation.
    std::mutex activeHandleMutex_;
    std::uint64_t activeCallerGen_ = 0;
    std::shared_ptr<std::atomic_bool> activeCancelFlag_;
    void* activeRequestHandle_ = nullptr; // HINTERNET
};

} // namespace aidiediepaste::platform
