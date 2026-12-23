#pragma once

#include "platform/IOcrService.h"
#include "platform/windows/RapidOcrService.h"
#include "platform/windows/WinOcrService.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <vector>

namespace aidiediepaste::platform {

// Composite offline OCR service:
// - Routes "auto" / Chinese / English requests to built-in RapidOcrService (PP-OCRv4 Mobile)
//   whenever `onnxruntime.dll` and `ocr/ch_PP-OCRv4_{det,rec}_infer.onnx` are present.
// - Automatically falls back to WinOcrService (`Windows.Media.Ocr`) if RapidOCR assets are absent
//   or fail to initialize at runtime, or when the user explicitly selects a non-zh/en Windows OCR
//   language pack (e.g. ja, ko, fr, de) in OcrResultDialog.
// - Lazily populates Windows OCR available languages on the background worker thread so
//   OcrResultDialog's language dropdown remains fully functional under RapidOCR (Safeguard 4).
class HybridOcrService final : public IOcrService {
public:
    explicit HybridOcrService(std::filesystem::path rapidAssetRootOverride = {});
    ~HybridOcrService() override;

    HybridOcrService(const HybridOcrService&) = delete;
    HybridOcrService& operator=(const HybridOcrService&) = delete;

    [[nodiscard]] std::vector<OcrLanguageInfo> availableLanguages() const override;
    [[nodiscard]] bool isRapidOcrAvailable() const override;
    void recognizeAsync(OcrRequest request, OcrCallback onDone) override;
    void cancelPending(std::uint64_t newGeneration) override;
    void releaseIdleResources() override;
    void shutdown() override;

private:
    [[nodiscard]] static bool shouldPreferRapidOcr(const std::string& languageTag) noexcept;
    [[nodiscard]] std::vector<OcrLanguageInfo> ensureWindowsLanguagesOnWorkerThread();

    RapidOcrService rapidOcr_;
    WinOcrService winOcr_;
    std::atomic<std::uint64_t> activeHybridToken_{0};

    mutable std::mutex langMutex_;
    std::vector<OcrLanguageInfo> cachedWinLanguages_;
    bool winLanguagesQueried_ = false;
};

} // namespace aidiediepaste::platform
