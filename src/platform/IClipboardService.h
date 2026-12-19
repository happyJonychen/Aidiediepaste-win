#pragma once

#include <QImage>

#include <string>

namespace aidiediepaste::platform {

struct ClipboardResult {
    bool ok = false;
    std::string errorMessage;
};

struct ClipboardReadResult {
    bool ok = false;
    QImage image;
    std::string errorMessage;
};

// Abstract boundary for Windows clipboard I/O (dual-format PNG/DIB image copy & CF_HDROP file copy).
class IClipboardService {
public:
    virtual ~IClipboardService() = default;

    [[nodiscard]] virtual ClipboardResult copyImage(const QImage& image) = 0;
    [[nodiscard]] virtual ClipboardResult copyFilePath(const std::string& utf8FilePath) = 0;
    [[nodiscard]] virtual ClipboardReadResult readImage() = 0;
};

} // namespace aidiediepaste::platform
