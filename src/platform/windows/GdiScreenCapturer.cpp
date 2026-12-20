#include "platform/windows/GdiScreenCapturer.h"

#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <QString>

#include <cmath>
#include <cstring>
#include <vector>

#include <windows.h>

namespace aidiediepaste::platform {
namespace {

struct RawWinMonitor {
    std::wstring deviceName;
    core::PhysicalRect physicalBounds;
    bool isPrimary = false;
};

BOOL CALLBACK enumMonitorProc(HMONITOR hMonitor,
                              HDC /*hdcMonitor*/,
                              LPRECT /*lprcMonitor*/,
                              LPARAM dwData) {
    auto* monitors = reinterpret_cast<std::vector<RawWinMonitor>*>(dwData);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(MONITORINFOEXW);
    if (::GetMonitorInfoW(hMonitor, &info) != FALSE) {
        const int width = info.rcMonitor.right - info.rcMonitor.left;
        const int height = info.rcMonitor.bottom - info.rcMonitor.top;
        if (width > 0 && height > 0) {
            monitors->push_back(RawWinMonitor{
                .deviceName = std::wstring(info.szDevice),
                .physicalBounds = {info.rcMonitor.left, info.rcMonitor.top, width, height},
                .isPrimary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0,
            });
        }
    }
    return TRUE;
}

const QScreen* matchQtScreen(const RawWinMonitor& rawMonitor) {
    const QList<QScreen*> screens = QGuiApplication::screens();
    const QString devName = QString::fromStdWString(rawMonitor.deviceName);

    for (const QScreen* screen : screens) {
        if (screen != nullptr && screen->name().compare(devName, Qt::CaseInsensitive) == 0) {
            return screen;
        }
    }

    // Fallback: match by scaled geometry or primary flag if device name differs.
    for (const QScreen* screen : screens) {
        if (screen == nullptr) {
            continue;
        }
        const QRect g = screen->geometry();
        const double dpr = screen->devicePixelRatio();
        const int estW = static_cast<int>(std::lround(g.width() * dpr));
        const int estH = static_cast<int>(std::lround(g.height() * dpr));
        if (std::abs(estW - rawMonitor.physicalBounds.width) <= 2 &&
            std::abs(estH - rawMonitor.physicalBounds.height) <= 2) {
            return screen;
        }
    }

    return rawMonitor.isPrimary ? QGuiApplication::primaryScreen() : nullptr;
}

struct ScopedScreenDC {
    HDC hdc = nullptr;
    explicit ScopedScreenDC(HDC dc) : hdc(dc) {}
    ~ScopedScreenDC() {
        if (hdc != nullptr) {
            ::ReleaseDC(nullptr, hdc);
        }
    }
    ScopedScreenDC(const ScopedScreenDC&) = delete;
    ScopedScreenDC& operator=(const ScopedScreenDC&) = delete;
};

struct ScopedMemoryDC {
    HDC hdc = nullptr;
    explicit ScopedMemoryDC(HDC dc) : hdc(dc) {}
    ~ScopedMemoryDC() {
        if (hdc != nullptr) {
            ::DeleteDC(hdc);
        }
    }
    ScopedMemoryDC(const ScopedMemoryDC&) = delete;
    ScopedMemoryDC& operator=(const ScopedMemoryDC&) = delete;
};

struct ScopedGdiObject {
    HGDIOBJ obj = nullptr;
    explicit ScopedGdiObject(HGDIOBJ handle) : obj(handle) {}
    ~ScopedGdiObject() {
        if (obj != nullptr) {
            ::DeleteObject(obj);
        }
    }
    ScopedGdiObject(const ScopedGdiObject&) = delete;
    ScopedGdiObject& operator=(const ScopedGdiObject&) = delete;
};

} // namespace

ScreenCaptureResult GdiScreenCapturer::captureAllMonitors() {
    std::vector<RawWinMonitor> rawMonitors;
    if (::EnumDisplayMonitors(nullptr,
                              nullptr,
                              enumMonitorProc,
                              reinterpret_cast<LPARAM>(&rawMonitors)) == FALSE ||
        rawMonitors.empty()) {
        return {
            .ok = false,
            .monitors = {},
            .errorMessage = "Failed to enumerate active Windows display monitors.",
        };
    }

    ScopedScreenDC screenDC(::GetDC(nullptr));
    if (screenDC.hdc == nullptr) {
        return {
            .ok = false,
            .monitors = {},
            .errorMessage = "GetDC(nullptr) failed while acquiring virtual screen DC.",
        };
    }

    ScopedMemoryDC memDC(::CreateCompatibleDC(screenDC.hdc));
    if (memDC.hdc == nullptr) {
        return {
            .ok = false,
            .monitors = {},
            .errorMessage = "CreateCompatibleDC failed while preparing capture buffer.",
        };
    }

    ScreenCaptureResult result;
    result.monitors.reserve(rawMonitors.size());

    for (const auto& raw : rawMonitors) {
        const int physW = raw.physicalBounds.width;
        const int physH = raw.physicalBounds.height;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = physW;
        bmi.bmiHeader.biHeight = -physH; // Top-down DIB matches QImage scanline order
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* dibBits = nullptr;
        HBITMAP rawBitmap =
            ::CreateDIBSection(screenDC.hdc, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
        if (rawBitmap == nullptr || dibBits == nullptr) {
            return {
                .ok = false,
                .monitors = {},
                .errorMessage = "CreateDIBSection failed for display monitor.",
            };
        }
        ScopedGdiObject bitmapGuard(rawBitmap);

        HGDIOBJ previousObj = ::SelectObject(memDC.hdc, rawBitmap);
        const BOOL bltOk = ::BitBlt(memDC.hdc,
                                    0,
                                    0,
                                    physW,
                                    physH,
                                    screenDC.hdc,
                                    raw.physicalBounds.x,
                                    raw.physicalBounds.y,
                                    SRCCOPY | CAPTUREBLT);
        ::SelectObject(memDC.hdc, previousObj);

        if (bltOk == FALSE) {
            return {
                .ok = false,
                .monitors = {},
                .errorMessage = "BitBlt failed while capturing display monitor.",
            };
        }

        // Format_RGB32 matches 32bpp BGRA byte-for-byte with zero per-pixel conversion.
        QImage image(physW, physH, QImage::Format_RGB32);
        if (image.isNull()) {
            return {
                .ok = false,
                .monitors = {},
                .errorMessage = "Out of memory allocating QImage capture buffer.",
            };
        }

        const std::size_t rowBytes = static_cast<std::size_t>(physW) * 4u;
        if (static_cast<std::size_t>(image.bytesPerLine()) == rowBytes) {
            std::memcpy(image.bits(), dibBits, rowBytes * static_cast<std::size_t>(physH));
        } else {
            const auto* srcBytes = static_cast<const unsigned char*>(dibBits);
            for (int y = 0; y < physH; ++y) {
                std::memcpy(image.scanLine(y),
                            srcBytes + static_cast<std::size_t>(y) * rowBytes,
                            rowBytes);
            }
        }

        core::MonitorDescriptor desc;
        desc.id = QString::fromStdWString(raw.deviceName).toStdString();
        desc.physicalBounds = raw.physicalBounds;
        desc.isPrimary = raw.isPrimary;

        if (const QScreen* screen = matchQtScreen(raw)) {
            const QRect g = screen->geometry();
            desc.logicalBounds = {g.x(), g.y(), g.width(), g.height()};
            desc.devicePixelRatio = screen->devicePixelRatio();
        } else {
            desc.logicalBounds = {raw.physicalBounds.x,
                                  raw.physicalBounds.y,
                                  raw.physicalBounds.width,
                                  raw.physicalBounds.height};
            desc.devicePixelRatio = 1.0;
        }

        result.monitors.push_back(CapturedMonitor{
            .descriptor = std::move(desc),
            .image = std::move(image),
        });
    }

    result.ok = !result.monitors.empty();
    return result;
}

QImage GdiScreenCapturer::capturePhysicalRect(core::PhysicalRect rect) {
    if (rect.isEmpty()) {
        return {};
    }

    ScopedScreenDC screenDC(::GetDC(nullptr));
    if (screenDC.hdc == nullptr) {
        return {};
    }

    ScopedMemoryDC memDC(::CreateCompatibleDC(screenDC.hdc));
    if (memDC.hdc == nullptr) {
        return {};
    }

    const int physW = rect.width;
    const int physH = rect.height;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = physW;
    bmi.bmiHeader.biHeight = -physH; // Top-down DIB matches QImage scanline order
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* dibBits = nullptr;
    HBITMAP rawBitmap =
        ::CreateDIBSection(screenDC.hdc, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
    if (rawBitmap == nullptr || dibBits == nullptr) {
        return {};
    }
    ScopedGdiObject bitmapGuard(rawBitmap);

    HGDIOBJ previousObj = ::SelectObject(memDC.hdc, rawBitmap);
    const BOOL bltOk = ::BitBlt(memDC.hdc,
                                0,
                                0,
                                physW,
                                physH,
                                screenDC.hdc,
                                rect.x,
                                rect.y,
                                SRCCOPY | CAPTUREBLT);
    ::SelectObject(memDC.hdc, previousObj);

    if (bltOk == FALSE) {
        return {};
    }

    QImage image(physW, physH, QImage::Format_RGB32);
    if (image.isNull()) {
        return {};
    }

    const std::size_t rowBytes = static_cast<std::size_t>(physW) * 4u;
    if (static_cast<std::size_t>(image.bytesPerLine()) == rowBytes) {
        std::memcpy(image.bits(), dibBits, rowBytes * static_cast<std::size_t>(physH));
    } else {
        const auto* srcBytes = static_cast<const unsigned char*>(dibBits);
        for (int y = 0; y < physH; ++y) {
            std::memcpy(image.scanLine(y),
                        srcBytes + static_cast<std::size_t>(y) * rowBytes,
                        rowBytes);
        }
    }

    return image;
}

core::PhysicalPoint GdiScreenCapturer::currentCursorPhysicalPos() const {
    POINT pt{};
    if (::GetCursorPos(&pt) != FALSE) {
        return {pt.x, pt.y};
    }
    return {};
}

} // namespace aidiediepaste::platform
