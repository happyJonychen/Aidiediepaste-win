#include "platform/windows/WinClipboardService.h"

#include <QBuffer>
#include <QByteArray>
#include <QClipboard>
#include <QGuiApplication>

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

#include <windows.h>
#include <shlobj.h>

namespace aidiediepaste::platform {
namespace {

constexpr int kMaxClipboardImageDim = 32768;

struct ScopedClipboard {
    bool opened = false;
    ScopedClipboard() {
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (::OpenClipboard(nullptr) != FALSE) {
                opened = true;
                return;
            }
            ::Sleep(10);
        }
    }
    ~ScopedClipboard() {
        if (opened) {
            ::CloseClipboard();
        }
    }
    ScopedClipboard(const ScopedClipboard&) = delete;
    ScopedClipboard& operator=(const ScopedClipboard&) = delete;
};

QImage normalizeToArgb32(const QImage& source) {
    if (source.format() == QImage::Format_RGB32) {
        QImage normalized(source.size(), QImage::Format_ARGB32);
        const int w = source.width();
        const int h = source.height();
        for (int y = 0; y < h; ++y) {
            const auto* srcRow = reinterpret_cast<const std::uint32_t*>(source.constScanLine(y));
            auto* dstRow = reinterpret_cast<std::uint32_t*>(normalized.scanLine(y));
            for (int x = 0; x < w; ++x) {
                dstRow[x] = srcRow[x] | 0xFF000000u;
            }
        }
        return normalized;
    }

    if (source.format() == QImage::Format_ARGB32) {
        return source;
    }

    return source.convertToFormat(QImage::Format_ARGB32);
}

bool setClipboardBytes(UINT format, const void* data, std::size_t sizeBytes) {
    HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, sizeBytes);
    if (mem == nullptr) {
        return false;
    }
    void* locked = ::GlobalLock(mem);
    if (locked == nullptr) {
        ::GlobalFree(mem);
        return false;
    }
    std::memcpy(locked, data, sizeBytes);
    ::GlobalUnlock(mem);

    if (::SetClipboardData(format, mem) == nullptr) {
        ::GlobalFree(mem);
        return false;
    }
    return true;
}

HGLOBAL buildDibV5Handle(const QImage& argbImage) {
    const int w = argbImage.width();
    const int h = argbImage.height();
    const std::size_t rowBytes = static_cast<std::size_t>(w) * 4u;
    const std::size_t pixelBytes = rowBytes * static_cast<std::size_t>(h);
    const std::size_t totalBytes = sizeof(BITMAPV5HEADER) + pixelBytes;

    HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, totalBytes);
    if (mem == nullptr) {
        return nullptr;
    }
    auto* dst = static_cast<unsigned char*>(::GlobalLock(mem));
    if (dst == nullptr) {
        ::GlobalFree(mem);
        return nullptr;
    }

    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(BITMAPV5HEADER);
    header.bV5Width = w;
    header.bV5Height = h;
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5SizeImage = static_cast<DWORD>(pixelBytes);
    header.bV5RedMask = 0x00FF0000u;
    header.bV5GreenMask = 0x0000FF00u;
    header.bV5BlueMask = 0x000000FFu;
    header.bV5AlphaMask = 0xFF000000u;
    header.bV5CSType = LCS_sRGB;
    header.bV5Intent = LCS_GM_IMAGES;

    std::memcpy(dst, &header, sizeof(header));
    unsigned char* pixelDst = dst + sizeof(header);
    for (int y = 0; y < h; ++y) {
        const int srcY = h - 1 - y;
        std::memcpy(pixelDst + static_cast<std::size_t>(y) * rowBytes,
                    argbImage.constScanLine(srcY),
                    rowBytes);
    }

    ::GlobalUnlock(mem);
    return mem;
}

HGLOBAL buildDibHandle(const QImage& argbImage) {
    const int w = argbImage.width();
    const int h = argbImage.height();
    const std::size_t rowBytes = static_cast<std::size_t>(w) * 4u;
    const std::size_t pixelBytes = rowBytes * static_cast<std::size_t>(h);
    const std::size_t totalBytes = sizeof(BITMAPINFOHEADER) + pixelBytes;

    HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, totalBytes);
    if (mem == nullptr) {
        return nullptr;
    }
    auto* dst = static_cast<unsigned char*>(::GlobalLock(mem));
    if (dst == nullptr) {
        ::GlobalFree(mem);
        return nullptr;
    }

    BITMAPINFOHEADER header{};
    header.biSize = sizeof(BITMAPINFOHEADER);
    header.biWidth = w;
    header.biHeight = h;
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    header.biSizeImage = static_cast<DWORD>(pixelBytes);

    std::memcpy(dst, &header, sizeof(header));
    unsigned char* pixelDst = dst + sizeof(header);
    for (int y = 0; y < h; ++y) {
        const int srcY = h - 1 - y;
        std::memcpy(pixelDst + static_cast<std::size_t>(y) * rowBytes,
                    argbImage.constScanLine(srcY),
                    rowBytes);
    }

    ::GlobalUnlock(mem);
    return mem;
}

QImage decodeDibV5(const unsigned char* data, std::size_t totalBytes) {
    if (totalBytes < sizeof(BITMAPV5HEADER)) {
        return {};
    }
    BITMAPV5HEADER hdr{};
    std::memcpy(&hdr, data, sizeof(hdr));

    const int w = hdr.bV5Width;
    const int h = std::abs(hdr.bV5Height);
    const bool topDown = (hdr.bV5Height < 0);
    if (w <= 0 || h <= 0 || w > kMaxClipboardImageDim || h > kMaxClipboardImageDim) {
        return {};
    }
    if (hdr.bV5BitCount != 32 ||
        (hdr.bV5Compression != BI_BITFIELDS && hdr.bV5Compression != BI_RGB)) {
        return {};
    }
    if (hdr.bV5Size < sizeof(BITMAPV5HEADER)) {
        return {};
    }

    const std::size_t rowBytes = static_cast<std::size_t>(w) * 4u;
    const std::size_t pixelBytes = rowBytes * static_cast<std::size_t>(h);
    const std::size_t offset = static_cast<std::size_t>(hdr.bV5Size);
    if (offset > totalBytes || pixelBytes > totalBytes - offset) {
        return {};
    }

    QImage img(w, h, QImage::Format_ARGB32);
    if (img.isNull()) {
        return {};
    }

    const unsigned char* srcBase = data + offset;
    bool anyNonZeroAlpha = false;
    for (int y = 0; y < h; ++y) {
        const int srcY = topDown ? y : (h - 1 - y);
        const auto* srcRow =
            reinterpret_cast<const std::uint32_t*>(srcBase + static_cast<std::size_t>(srcY) * rowBytes);
        auto* dstRow = reinterpret_cast<std::uint32_t*>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const std::uint32_t px = srcRow[x];
            if ((px & 0xFF000000u) != 0u) {
                anyNonZeroAlpha = true;
            }
            dstRow[x] = px;
        }
    }

    // If an external app wrote an opaque 32bpp DIBV5 with all-zero alpha bytes, force 0xFF.
    if (!anyNonZeroAlpha) {
        for (int y = 0; y < h; ++y) {
            auto* dstRow = reinterpret_cast<std::uint32_t*>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                dstRow[x] |= 0xFF000000u;
            }
        }
    }

    return img;
}

QImage decodeDib(const unsigned char* data, std::size_t totalBytes) {
    if (totalBytes < sizeof(BITMAPINFOHEADER)) {
        return {};
    }
    BITMAPINFOHEADER hdr{};
    std::memcpy(&hdr, data, sizeof(hdr));

    const int w = hdr.biWidth;
    const int h = std::abs(hdr.biHeight);
    const bool topDown = (hdr.biHeight < 0);
    if (w <= 0 || h <= 0 || w > kMaxClipboardImageDim || h > kMaxClipboardImageDim) {
        return {};
    }
    if (hdr.biCompression != BI_RGB || (hdr.biBitCount != 32 && hdr.biBitCount != 24)) {
        return {};
    }
    if (hdr.biSize < sizeof(BITMAPINFOHEADER)) {
        return {};
    }

    const std::size_t offset = static_cast<std::size_t>(hdr.biSize) +
                               static_cast<std::size_t>(hdr.biClrUsed) * sizeof(RGBQUAD);
    const std::size_t srcStride =
        (hdr.biBitCount == 32) ? (static_cast<std::size_t>(w) * 4u)
                               : ((static_cast<std::size_t>(w) * 3u + 3u) & ~std::size_t{3u});
    const std::size_t pixelBytes = srcStride * static_cast<std::size_t>(h);
    if (offset > totalBytes || pixelBytes > totalBytes - offset) {
        return {};
    }

    QImage img(w, h, QImage::Format_RGB32);
    if (img.isNull()) {
        return {};
    }

    const unsigned char* srcBase = data + offset;
    for (int y = 0; y < h; ++y) {
        const int srcY = topDown ? y : (h - 1 - y);
        const unsigned char* srcRow = srcBase + static_cast<std::size_t>(srcY) * srcStride;
        auto* dstRow = reinterpret_cast<std::uint32_t*>(img.scanLine(y));
        if (hdr.biBitCount == 32) {
            const auto* src32 = reinterpret_cast<const std::uint32_t*>(srcRow);
            for (int x = 0; x < w; ++x) {
                dstRow[x] = src32[x] | 0xFF000000u;
            }
        } else {
            for (int x = 0; x < w; ++x) {
                const std::uint32_t b = srcRow[x * 3 + 0];
                const std::uint32_t g = srcRow[x * 3 + 1];
                const std::uint32_t r = srcRow[x * 3 + 2];
                dstRow[x] = 0xFF000000u | (r << 16u) | (g << 8u) | b;
            }
        }
    }

    return img;
}

} // namespace

ClipboardResult WinClipboardService::copyImage(const QImage& image) {
    if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::EmptyImage,
            .errorMessage = "Cannot copy empty image to clipboard.",
        };
    }

    const QImage argb = normalizeToArgb32(image);
    if (argb.isNull()) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::NormalizeFailed,
            .errorMessage = "Failed to normalize image format for clipboard.",
        };
    }

    QByteArray pngBytes;
    {
        QBuffer buffer(&pngBytes);
        buffer.open(QIODevice::WriteOnly);
        if (!argb.save(&buffer, "PNG")) {
            return {
                .ok = false,
                .errorKind = ClipboardErrorKind::PngEncodeFailed,
                .errorMessage = "Failed to encode PNG payload for clipboard.",
            };
        }
    }

    ScopedClipboard clipboard;
    if (!clipboard.opened) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::ClipboardLocked,
            .errorMessage = "Unable to open the Windows clipboard (locked by another app).",
        };
    }

    if (::EmptyClipboard() == FALSE) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::EmptyClipboardFailed,
            .errorMessage = "Failed to clear existing Windows clipboard data.",
        };
    }

    const UINT pngFormat = ::RegisterClipboardFormatW(L"PNG");
    bool pngOk = false;
    if (pngFormat != 0 && !pngBytes.isEmpty()) {
        pngOk = setClipboardBytes(pngFormat,
                                  pngBytes.constData(),
                                  static_cast<std::size_t>(pngBytes.size()));
    }

    bool dibV5Ok = false;
    if (HGLOBAL dibV5 = buildDibV5Handle(argb)) {
        if (::SetClipboardData(CF_DIBV5, dibV5) != nullptr) {
            dibV5Ok = true;
        } else {
            ::GlobalFree(dibV5);
        }
    }

    bool dibOk = false;
    if (HGLOBAL dib = buildDibHandle(argb)) {
        if (::SetClipboardData(CF_DIB, dib) != nullptr) {
            dibOk = true;
        } else {
            ::GlobalFree(dib);
        }
    }

    if (!pngOk && !dibV5Ok && !dibOk) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::WriteImageFailed,
            .errorMessage = "Failed to write PNG, CF_DIBV5, and CF_DIB formats to clipboard.",
        };
    }

    return {.ok = true};
}

ClipboardResult WinClipboardService::copyFilePath(const std::string& utf8FilePath) {
    if (utf8FilePath.empty() || utf8FilePath.size() > static_cast<std::size_t>(INT_MAX)) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::InvalidFilePath,
            .errorMessage = "Cannot copy an empty or invalid file path to clipboard.",
        };
    }

    const int wideLen = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8FilePath.data(), static_cast<int>(utf8FilePath.size()), nullptr, 0);
    if (wideLen <= 0) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::PathEncodingFailed,
            .errorMessage = "Failed to convert staged file path to UTF-16.",
        };
    }

    std::wstring widePath(static_cast<std::size_t>(wideLen), L'\0');
    const int converted = ::MultiByteToWideChar(CP_UTF8,
                                                0,
                                                utf8FilePath.data(),
                                                static_cast<int>(utf8FilePath.size()),
                                                widePath.data(),
                                                wideLen);
    if (converted <= 0) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::PathEncodingFailed,
            .errorMessage = "Failed to convert staged file path to UTF-16.",
        };
    }
    widePath.resize(static_cast<std::size_t>(converted));
    for (wchar_t& ch : widePath) {
        if (ch == L'/') {
            ch = L'\\';
        }
    }

    ScopedClipboard clipboard;
    if (!clipboard.opened) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::ClipboardLocked,
            .errorMessage = "Unable to open the Windows clipboard (locked by another app).",
        };
    }

    if (::EmptyClipboard() == FALSE) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::EmptyClipboardFailed,
            .errorMessage = "Failed to clear existing Windows clipboard data.",
        };
    }

    const std::size_t totalBytes =
        sizeof(DROPFILES) + (widePath.size() + 2U) * sizeof(wchar_t);
    HGLOBAL hDrop = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, totalBytes);
    if (hDrop == nullptr) {
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::AllocateBufferFailed,
            .errorMessage = "Failed to allocate CF_HDROP clipboard buffer.",
        };
    }

    auto* dropFiles = static_cast<DROPFILES*>(::GlobalLock(hDrop));
    if (dropFiles == nullptr) {
        ::GlobalFree(hDrop);
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::LockBufferFailed,
            .errorMessage = "Failed to lock CF_HDROP clipboard buffer.",
        };
    }

    dropFiles->pFiles = sizeof(DROPFILES);
    dropFiles->pt.x = 0;
    dropFiles->pt.y = 0;
    dropFiles->fNC = FALSE;
    dropFiles->fWide = TRUE;
    auto* dstPath = reinterpret_cast<wchar_t*>(
        reinterpret_cast<unsigned char*>(dropFiles) + sizeof(DROPFILES));
    std::memcpy(dstPath, widePath.c_str(), widePath.size() * sizeof(wchar_t));
    dstPath[widePath.size()] = L'\0';
    dstPath[widePath.size() + 1U] = L'\0';
    ::GlobalUnlock(hDrop);

    if (::SetClipboardData(CF_HDROP, hDrop) == nullptr) {
        ::GlobalFree(hDrop);
        return {
            .ok = false,
            .errorKind = ClipboardErrorKind::WriteFileDropFailed,
            .errorMessage = "Failed to write CF_HDROP file path to clipboard.",
        };
    }

    const UINT dropEffectFormat = ::RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT);
    if (dropEffectFormat != 0) {
        const DWORD effect = DROPEFFECT_COPY;
        (void)setClipboardBytes(dropEffectFormat, &effect, sizeof(effect));
    }

    return {.ok = true};
}

ClipboardReadResult WinClipboardService::readImage() {
    {
        ScopedClipboard clipboard;
        if (clipboard.opened) {
            // Priority 1: Registered "PNG" (preserves full alpha transparency)
            const UINT pngFormat = ::RegisterClipboardFormatW(L"PNG");
            if (pngFormat != 0 && ::IsClipboardFormatAvailable(pngFormat) != FALSE) {
                if (HANDLE hData = ::GetClipboardData(pngFormat)) {
                    const SIZE_T size = ::GlobalSize(hData);
                    if (const auto* bytes = static_cast<const uchar*>(::GlobalLock(hData))) {
                        QImage img;
                        if (size > 0 && size <= static_cast<SIZE_T>(INT_MAX)) {
                            img = QImage::fromData(bytes, static_cast<int>(size), "PNG");
                        }
                        ::GlobalUnlock(hData);
                        if (!img.isNull()) {
                            return {.ok = true, .image = std::move(img), .errorMessage = {}};
                        }
                    }
                }
            }

            // Priority 2: CF_DIBV5
            if (::IsClipboardFormatAvailable(CF_DIBV5) != FALSE) {
                if (HANDLE hData = ::GetClipboardData(CF_DIBV5)) {
                    const SIZE_T size = ::GlobalSize(hData);
                    if (const auto* bytes = static_cast<const unsigned char*>(::GlobalLock(hData))) {
                        QImage img = decodeDibV5(bytes, static_cast<std::size_t>(size));
                        ::GlobalUnlock(hData);
                        if (!img.isNull()) {
                            return {.ok = true, .image = std::move(img), .errorMessage = {}};
                        }
                    }
                }
            }

            // Priority 3: CF_DIB
            if (::IsClipboardFormatAvailable(CF_DIB) != FALSE) {
                if (HANDLE hData = ::GetClipboardData(CF_DIB)) {
                    const SIZE_T size = ::GlobalSize(hData);
                    if (const auto* bytes = static_cast<const unsigned char*>(::GlobalLock(hData))) {
                        QImage img = decodeDib(bytes, static_cast<std::size_t>(size));
                        ::GlobalUnlock(hData);
                        if (!img.isNull()) {
                            return {.ok = true, .image = std::move(img), .errorMessage = {}};
                        }
                    }
                }
            }
        }
    }

    // Priority 4: QClipboard fallback (handles CF_BITMAP / exotic DIB bit depths cleanly)
    if (const QClipboard* qcb = QGuiApplication::clipboard()) {
        QImage img = qcb->image();
        if (!img.isNull()) {
            return {.ok = true, .image = std::move(img), .errorMessage = {}};
        }
    }

    return {
        .ok = false,
        .image = {},
        .errorKind = ClipboardErrorKind::NoImageInClipboard,
        .errorMessage = "Clipboard does not contain an image.",
    };
}

} // namespace aidiediepaste::platform
