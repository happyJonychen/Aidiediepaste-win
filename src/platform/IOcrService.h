#pragma once

#include <QImage>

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

struct OcrResultData {
    bool ok = false;
    OcrErrorKind errorKind = OcrErrorKind::None;
    std::string recognizedText;
    std::string usedLanguageTag;
    std::vector<OcrLanguageInfo> availableLanguages;
    std::string detail;
};

struct OcrRequest {
    std::uint64_t requestGeneration = 0;
    QImage image;
    std::string languageTag; // "auto" or empty -> Windows user profile languages
};

// Invoked on the background OCR worker thread when recognition completes for an active generation.
// Callers must marshal UI updates onto the GUI thread.
using OcrCallback = std::function<void(std::uint64_t requestGeneration, OcrResultData result)>;

// Abstract boundary for 100% offline Windows built-in OCR (zero WinRT/Win32 headers exposed).
class IOcrService {
public:
    virtual ~IOcrService() = default;

    [[nodiscard]] virtual std::vector<OcrLanguageInfo> availableLanguages() const = 0;
    virtual void recognizeAsync(OcrRequest request, OcrCallback onDone) = 0;
    virtual void cancelPending(std::uint64_t newGeneration) = 0;
    virtual void shutdown() = 0;
};

} // namespace aidiediepaste::platform
