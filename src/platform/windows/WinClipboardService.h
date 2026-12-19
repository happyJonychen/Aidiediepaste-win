#pragma once

#include "platform/IClipboardService.h"

namespace aidiediepaste::platform {

// Writes registered "PNG" (alpha-preserving) + CF_DIBV5 + CF_DIB to the Windows clipboard,
// normalizing alpha bytes to 0xFF for opaque Format_RGB32 screenshots, and reads clipboard
// images back preferring PNG -> CF_DIBV5 -> CF_DIB -> QClipboard fallback.
class WinClipboardService final : public IClipboardService {
public:
    WinClipboardService() = default;
    ~WinClipboardService() override = default;

    [[nodiscard]] ClipboardResult copyImage(const QImage& image) override;
    [[nodiscard]] ClipboardResult copyFilePath(const std::string& utf8FilePath) override;
    [[nodiscard]] ClipboardReadResult readImage() override;
};

} // namespace aidiediepaste::platform
