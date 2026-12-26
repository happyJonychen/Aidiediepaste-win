#pragma once

#include "core/ocr/OcrOverlayLayout.h"

#include <QImage>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace aidiediepaste::platform {

struct OcrLanguageInfo {
    std::string tag;         // BCP-47 language tag (e.g. "zh-Hans-CN", "en-US")
    std::string displayName; // OS-localized display name
};

enum class OcrErrorKind {
    None,
    EmptyImage,
    NoLanguagePackInstalled,
    LanguageNotSupported,
    InitFailed,
    RecognitionFailed,
    Timeout,
    Cancelled,
};

enum class OcrEngineKind {
    None,
    RapidOcr,
    WindowsOcr,
};

struct OcrResultData {
    bool ok = false;
    OcrErrorKind errorKind = OcrErrorKind::None;
    OcrEngineKind engineKind = OcrEngineKind::None;
    std::string recognizedText;
    std::vector<core::OcrTextLineBox> textLines;
    std::string usedLanguageTag;
    std::vector<OcrLanguageInfo> availableLanguages;
    std::string detail;
};

struct OcrRequest {
    std::uint64_t requestGeneration = 0;
    QImage image;
    std::string languageTag; // "auto" or empty -> built-in RapidOCR (or Windows OCR fallback)
};

// Invoked on the background OCR worker thread when recognition completes for an active generation.
// Callers must marshal UI updates onto the GUI thread.
using OcrCallback = std::function<void(std::uint64_t requestGeneration, OcrResultData result)>;

// Abstract boundary for 100% offline OCR (zero WinRT/Win32/ONNX Runtime headers exposed).
class IOcrService {
public:
    virtual ~IOcrService() = default;

    // Allocates a strictly monotonic, service-wide request generation safe to share across
    // multiple UI callers (CaptureController, OcrResultDialog, ScrollPreviewDialog).
    [[nodiscard]] std::uint64_t nextRequestGeneration() noexcept {
        return nextGeneration_.fetch_add(1U, std::memory_order_acq_rel) + 1U;
    }

    [[nodiscard]] virtual std::vector<OcrLanguageInfo> availableLanguages() const = 0;
    [[nodiscard]] virtual bool isRapidOcrAvailable() const { return false; }
    virtual void recognizeAsync(OcrRequest request, OcrCallback onDone) = 0;
    virtual void cancelPending(std::uint64_t newGeneration) = 0;
    virtual void releaseIdleResources() {}
    virtual void shutdown() = 0;

private:
    std::atomic<std::uint64_t> nextGeneration_{0};
};

} // namespace aidiediepaste::platform
