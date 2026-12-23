#include "platform/windows/HybridOcrService.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>

namespace aidiediepaste::platform {
namespace {

[[nodiscard]] std::string toLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

} // namespace

HybridOcrService::HybridOcrService(std::filesystem::path rapidAssetRootOverride)
    : rapidOcr_(std::move(rapidAssetRootOverride)) {}

HybridOcrService::~HybridOcrService() {
    shutdown();
}

bool HybridOcrService::shouldPreferRapidOcr(const std::string& languageTag) noexcept {
    if (languageTag.empty()) {
        return true;
    }
    const std::string lower = toLowerAscii(languageTag);
    if (lower == "auto") {
        return true;
    }
    // PP-OCRv4 ch model handles Chinese (Simplified/Traditional) + English + digits + punctuation.
    if (lower == "zh" || lower.rfind("zh-", 0) == 0 ||
        lower == "en" || lower.rfind("en-", 0) == 0) {
        return true;
    }
    return false;
}

std::vector<OcrLanguageInfo> HybridOcrService::availableLanguages() const {
    {
        std::lock_guard<std::mutex> lock(langMutex_);
        if (!cachedWinLanguages_.empty()) {
            return cachedWinLanguages_;
        }
    }
    return winOcr_.availableLanguages();
}

bool HybridOcrService::isRapidOcrAvailable() const {
    return rapidOcr_.isRapidOcrAvailable();
}

std::vector<OcrLanguageInfo> HybridOcrService::ensureWindowsLanguagesOnWorkerThread() {
    {
        std::lock_guard<std::mutex> lock(langMutex_);
        if (winLanguagesQueried_) {
            return cachedWinLanguages_;
        }
    }

    auto langs = WinOcrService::queryInstalledLanguagesOnWorkerThread();
    {
        std::lock_guard<std::mutex> lock(langMutex_);
        if (!winLanguagesQueried_) {
            cachedWinLanguages_ = langs;
            winLanguagesQueried_ = true;
        }
        return cachedWinLanguages_;
    }
}

void HybridOcrService::recognizeAsync(OcrRequest request, OcrCallback onDone) {
    if (!onDone) {
        return;
    }

    const std::uint64_t hybridToken =
        activeHybridToken_.fetch_add(1U, std::memory_order_acq_rel) + 1U;

    const bool useRapid =
        shouldPreferRapidOcr(request.languageTag) && rapidOcr_.isRapidOcrAvailable();
    if (!useRapid) {
        // Cancel any stale job on RapidOCR so backend engines never race.
        rapidOcr_.cancelPending(request.requestGeneration);
        winOcr_.recognizeAsync(
            std::move(request),
            [this, cb = std::move(onDone)](std::uint64_t gen, OcrResultData result) mutable {
                if (!result.availableLanguages.empty()) {
                    std::lock_guard<std::mutex> lock(langMutex_);
                    cachedWinLanguages_ = result.availableLanguages;
                    winLanguagesQueried_ = true;
                }
                cb(gen, std::move(result));
            });
        return;
    }

    // Keep a lightweight copy of the request metadata + QImage ref (Qt implicit sharing = zero copy)
    // in case RapidOCR fails to initialize at runtime and needs automatic Windows OCR fallback.
    OcrRequest fallbackRequest = request;
    winOcr_.cancelPending(request.requestGeneration);

    rapidOcr_.recognizeAsync(
        std::move(request),
        [this, hybridToken, fallback = std::move(fallbackRequest), cb = std::move(onDone)](
            std::uint64_t gen, OcrResultData result) mutable {
            if (!result.ok && result.errorKind == OcrErrorKind::Cancelled) {
                cb(gen, std::move(result));
                return;
            }

            if (!result.ok && result.errorKind == OcrErrorKind::InitFailed) {
                if (activeHybridToken_.load(std::memory_order_acquire) != hybridToken) {
                    OcrResultData cancelled;
                    cancelled.ok = false;
                    cancelled.errorKind = OcrErrorKind::Cancelled;
                    cancelled.engineKind = OcrEngineKind::RapidOcr;
                    cb(gen, std::move(cancelled));
                    return;
                }
                // Transparent runtime fallback to Windows.Media.Ocr when RapidOCR DLL/model fails.
                winOcr_.recognizeAsync(std::move(fallback), std::move(cb));
                return;
            }

            // Safeguard 4: populate installed Windows OCR languages once on this worker thread
            // so OcrResultDialog's language selector stays populated alongside Auto.
            if (result.availableLanguages.empty()) {
                result.availableLanguages = ensureWindowsLanguagesOnWorkerThread();
            }
            cb(gen, std::move(result));
        });
}

void HybridOcrService::cancelPending(std::uint64_t newGeneration) {
    activeHybridToken_.fetch_add(1U, std::memory_order_acq_rel);
    rapidOcr_.cancelPending(newGeneration);
    winOcr_.cancelPending(newGeneration);
}

void HybridOcrService::releaseIdleResources() {
    rapidOcr_.releaseIdleResources();
}

void HybridOcrService::shutdown() {
    activeHybridToken_.fetch_add(1U, std::memory_order_acq_rel);
    rapidOcr_.shutdown();
    winOcr_.shutdown();
}

} // namespace aidiediepaste::platform
