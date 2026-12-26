#pragma once

#include "core/translation/TranslationTypes.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace aidiediepaste::platform {

enum class TranslationErrorKind {
    None,
    NotConfigured,
    EmptyText,
    InvalidEndpointUrl,
    NetworkUnavailable,
    Timeout,
    AuthFailed,
    RateLimited,
    HttpError,
    ParseError,
    ProviderError,
    Cancelled,
};

struct TranslationRequest {
    std::uint64_t requestGeneration = 0;
    core::TranslationProvider provider = core::TranslationProvider::OpenAiCompatible;
    core::TranslationTargetLanguage targetLanguage = core::TranslationTargetLanguage::AutoZhEn;
    std::string sourceText;

    // Provider credentials & endpoint parameters (decrypted in-memory only; never logged).
    std::string openAiBaseUrl;
    std::string openAiModel;
    std::string openAiApiKey;
    bool openAiApiKeyOptional = false;

    std::string youdaoAppKey;
    std::string youdaoAppSecret;

    std::string baiduAppId;
    std::string baiduSecretKey;

    std::string deepLAuthKey;
};

struct TranslationResult {
    bool ok = false;
    TranslationErrorKind errorKind = TranslationErrorKind::None;
    int httpStatus = 0;
    core::TranslationTargetLanguage resolvedTargetLanguage =
        core::TranslationTargetLanguage::SimplifiedChinese;
    std::string translatedText;
    std::string providerErrorCode;
    std::string errorDetail;
};

struct BatchTranslationRequest {
    std::uint64_t requestGeneration = 0;
    core::TranslationProvider provider = core::TranslationProvider::OpenAiCompatible;
    core::TranslationTargetLanguage targetLanguage = core::TranslationTargetLanguage::AutoZhEn;
    std::vector<std::string> sourceBlocks;

    // Provider credentials & endpoint parameters (decrypted in-memory only; never logged).
    std::string openAiBaseUrl;
    std::string openAiModel;
    std::string openAiApiKey;
    bool openAiApiKeyOptional = false;

    std::string youdaoAppKey;
    std::string youdaoAppSecret;

    std::string baiduAppId;
    std::string baiduSecretKey;

    std::string deepLAuthKey;
};

struct BatchTranslationResult {
    bool ok = false;
    TranslationErrorKind errorKind = TranslationErrorKind::None;
    int httpStatus = 0;
    core::TranslationTargetLanguage resolvedTargetLanguage =
        core::TranslationTargetLanguage::SimplifiedChinese;
    std::vector<std::string> translatedBlocks;
    std::string providerErrorCode;
    std::string errorDetail;
};

struct ModelsFetchResult {
    bool ok = false;
    TranslationErrorKind errorKind = TranslationErrorKind::None;
    int httpStatus = 0;
    std::vector<std::string> models;
    std::string errorDetail;
};

// Invoked on the background translation worker thread when a request completes.
// Callers must marshal UI updates onto the GUI thread.
using TranslationCallback =
    std::function<void(std::uint64_t requestGeneration, TranslationResult result)>;
using BatchTranslationCallback =
    std::function<void(std::uint64_t requestGeneration, BatchTranslationResult result)>;
using ModelsCallback =
    std::function<void(std::uint64_t requestGeneration, ModelsFetchResult result)>;

// Abstract boundary for BYOK / local sidebar translation (zero <windows.h> exposed).
class ITranslationService {
public:
    virtual ~ITranslationService() = default;

    // Allocates a strictly monotonic, service-wide request generation safe to share across
    // CaptureController, OcrResultDialog, and SettingsDialog without token collisions.
    [[nodiscard]] std::uint64_t nextRequestGeneration() noexcept {
        return nextGeneration_.fetch_add(1U, std::memory_order_acq_rel) + 1U;
    }

    virtual void translateAsync(TranslationRequest request, TranslationCallback onDone) = 0;
    virtual void translateBatchAsync(BatchTranslationRequest request,
                                     BatchTranslationCallback onDone) = 0;
    virtual void fetchOpenAiModelsAsync(std::uint64_t requestGeneration,
                                        std::string baseUrl,
                                        std::string apiKey,
                                        ModelsCallback onDone) = 0;

    // Cancels pending/in-flight requests for callerGen. Passing 0 cancels all requests.
    virtual void cancelPending(std::uint64_t callerGen) = 0;

    // Cancels all pending requests and joins the background worker thread cleanly.
    virtual void shutdown() = 0;

private:
    std::atomic<std::uint64_t> nextGeneration_{0};
};

} // namespace aidiediepaste::platform
