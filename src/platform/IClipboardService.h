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

// Abstract boundary for Windows dual-format (PNG + CF_DIBV5/CF_DIB) clipboard I/O.
class IClipboardService {
public:
    virtual ~IClipboardService() = default;

    [[nodiscard]] virtual ClipboardResult copyImage(const QImage& image) = 0;
    [[nodiscard]] virtual ClipboardReadResult readImage() = 0;
};

} // namespace aidiediepaste::platform
