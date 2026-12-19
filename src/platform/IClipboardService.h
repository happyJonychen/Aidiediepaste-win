#pragma once

#include <QImage>

#include <string>

namespace aidiediepaste::platform {

enum class ClipboardErrorKind {
    None,
    EmptyImage,
    NormalizeFailed,
    PngEncodeFailed,
    ClipboardLocked,
    EmptyClipboardFailed,
    WriteImageFailed,
    InvalidFilePath,
    PathEncodingFailed,
    AllocateBufferFailed,
    LockBufferFailed,
    WriteFileDropFailed,
    NoImageInClipboard,
};

struct ClipboardResult {
    bool ok = false;
    ClipboardErrorKind errorKind = ClipboardErrorKind::None;
    std::string errorMessage;
};

struct ClipboardReadResult {
    bool ok = false;
    QImage image;
    ClipboardErrorKind errorKind = ClipboardErrorKind::None;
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
