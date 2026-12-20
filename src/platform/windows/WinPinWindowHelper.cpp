#include "platform/windows/WinPinWindowHelper.h"

#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <QString>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <windows.h>

namespace aidiediepaste::platform {
namespace {

struct RawPinMonitor {
    std::wstring deviceName;
    core::PhysicalRect physicalBounds;
    bool isPrimary = false;
};

BOOL CALLBACK enumPinMonitorProc(HMONITOR hMonitor,
                                 HDC /*hdcMonitor*/,
                                 LPRECT /*lprcMonitor*/,
                                 LPARAM dwData) {
    auto* monitors = reinterpret_cast<std::vector<RawPinMonitor>*>(dwData);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(MONITORINFOEXW);
    if (::GetMonitorInfoW(hMonitor, &info) != FALSE) {
        const int width = info.rcMonitor.right - info.rcMonitor.left;
        const int height = info.rcMonitor.bottom - info.rcMonitor.top;
        if (width > 0 && height > 0) {
            monitors->push_back(RawPinMonitor{
                .deviceName = std::wstring(info.szDevice),
                .physicalBounds = {info.rcMonitor.left, info.rcMonitor.top, width, height},
                .isPrimary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0,
            });
        }
    }
    return TRUE;
}

const QScreen* matchQtScreenForMonitor(const RawPinMonitor& rawMonitor) {
    const QList<QScreen*> screens = QGuiApplication::screens();
    const QString devName = QString::fromStdWString(rawMonitor.deviceName);

    for (const QScreen* screen : screens) {
        if (screen != nullptr && screen->name().compare(devName, Qt::CaseInsensitive) == 0) {
            return screen;
        }
    }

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

core::MonitorDescriptor buildMonitorDescriptor(const RawPinMonitor& raw,
                                               double fallbackDpr = 1.0) {
    core::MonitorDescriptor desc;
    desc.id = QString::fromStdWString(raw.deviceName).toStdString();
    desc.physicalBounds = raw.physicalBounds;
    desc.isPrimary = raw.isPrimary;

    if (const QScreen* screen = matchQtScreenForMonitor(raw)) {
        const QRect g = screen->geometry();
        desc.logicalBounds = {g.x(), g.y(), g.width(), g.height()};
        desc.devicePixelRatio = screen->devicePixelRatio() > 0.1 ? screen->devicePixelRatio() : 1.0;
    } else {
        const double safeDpr = fallbackDpr > 0.1 ? fallbackDpr : 1.0;
        desc.logicalBounds = {
            raw.physicalBounds.x,
            raw.physicalBounds.y,
            std::max(1, static_cast<int>(std::lround(raw.physicalBounds.width / safeDpr))),
            std::max(1, static_cast<int>(std::lround(raw.physicalBounds.height / safeDpr))),
        };
        desc.devicePixelRatio = safeDpr;
    }
    return desc;
}

} // namespace

void WinPinWindowHelper::applyPinWindowStyles(std::uintptr_t nativeWinId) {
    if (nativeWinId == 0) {
        return;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return;
    }

    LONG_PTR exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    exStyle |= (WS_EX_TOPMOST | WS_EX_TOOLWINDOW);
    exStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);

    ::SetWindowPos(hwnd,
                   HWND_TOPMOST,
                   0,
                   0,
                   0,
                   0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER |
                       SWP_FRAMECHANGED);
}

std::optional<core::PhysicalPoint> WinPinWindowHelper::currentCursorPhysicalPos() const {
    POINT pt{};
    if (::GetCursorPos(&pt) != FALSE) {
        return core::PhysicalPoint{pt.x, pt.y};
    }
    return std::nullopt;
}

std::optional<core::PhysicalRect> WinPinWindowHelper::windowPhysicalRect(
    std::uintptr_t nativeWinId) const {
    if (nativeWinId == 0) {
        return std::nullopt;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return std::nullopt;
    }

    RECT rc{};
    if (::GetWindowRect(hwnd, &rc) == FALSE) {
        return std::nullopt;
    }

    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;
    if (width <= 0 || height <= 0) {
        return std::nullopt;
    }
    return core::PhysicalRect{rc.left, rc.top, width, height};
}

bool WinPinWindowHelper::setWindowPhysicalRect(std::uintptr_t nativeWinId,
                                               core::PhysicalRect rect,
                                               bool ensureTopmost) {
    if (nativeWinId == 0 || rect.isEmpty()) {
        return false;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return false;
    }

    const UINT flags =
        SWP_NOACTIVATE | SWP_NOOWNERZORDER | (ensureTopmost ? 0u : SWP_NOZORDER);
    return ::SetWindowPos(hwnd,
                          ensureTopmost ? HWND_TOPMOST : nullptr,
                          rect.x,
                          rect.y,
                          rect.width,
                          rect.height,
                          flags) != FALSE;
}

std::vector<core::MonitorDescriptor> WinPinWindowHelper::enumerateMonitors() const {
    std::vector<RawPinMonitor> rawMonitors;
    if (::EnumDisplayMonitors(nullptr,
                              nullptr,
                              enumPinMonitorProc,
                              reinterpret_cast<LPARAM>(&rawMonitors)) == FALSE) {
        return {};
    }

    std::vector<core::MonitorDescriptor> result;
    result.reserve(rawMonitors.size());
    for (const auto& raw : rawMonitors) {
        result.push_back(buildMonitorDescriptor(raw));
    }
    return result;
}

std::optional<core::MonitorDescriptor> WinPinWindowHelper::monitorForWindow(
    std::uintptr_t nativeWinId) const {
    if (nativeWinId == 0) {
        return std::nullopt;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return std::nullopt;
    }

    HMONITOR hMonitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (hMonitor == nullptr) {
        return std::nullopt;
    }

    MONITORINFOEXW info{};
    info.cbSize = sizeof(MONITORINFOEXW);
    if (::GetMonitorInfoW(hMonitor, &info) == FALSE) {
        return std::nullopt;
    }

    const int width = info.rcMonitor.right - info.rcMonitor.left;
    const int height = info.rcMonitor.bottom - info.rcMonitor.top;
    if (width <= 0 || height <= 0) {
        return std::nullopt;
    }

    const UINT winDpi = ::GetDpiForWindow(hwnd);
    const double fallbackDpr = (winDpi > 0u) ? static_cast<double>(winDpi) / 96.0 : 1.0;

    const RawPinMonitor raw{
        .deviceName = std::wstring(info.szDevice),
        .physicalBounds = {info.rcMonitor.left, info.rcMonitor.top, width, height},
        .isPrimary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0,
    };
    return buildMonitorDescriptor(raw, fallbackDpr);
}

bool WinPinWindowHelper::tryParseDpiChangedMessage(
    const void* nativeMsg,
    DpiChangedEvent& outEvent) const noexcept {
    if (nativeMsg == nullptr) {
        return false;
    }

    const auto* msg = static_cast<const MSG*>(nativeMsg);
    if (msg->message != WM_DPICHANGED) {
        return false;
    }

    const UINT dpiX = LOWORD(msg->wParam);
    const UINT dpiY = HIWORD(msg->wParam);
    const UINT effDpi = dpiX > 0u ? dpiX : dpiY;
    outEvent.newDpr = (effDpi > 0u) ? static_cast<double>(effDpi) / 96.0 : 1.0;

    if (msg->lParam != 0) {
        const auto* rc = reinterpret_cast<const RECT*>(msg->lParam);
        const int width = rc->right - rc->left;
        const int height = rc->bottom - rc->top;
        if (width > 0 && height > 0) {
            outEvent.suggestedPhysicalRect = {rc->left, rc->top, width, height};
        } else {
            outEvent.suggestedPhysicalRect = {};
        }
    } else {
        outEvent.suggestedPhysicalRect = {};
    }
    return true;
}

} // namespace aidiediepaste::platform
