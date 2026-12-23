#pragma once

#include "core/capture/MonitorScreenMatcher.h"

#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <QString>

#include <cmath>
#include <string>
#include <vector>

#include <windows.h>

namespace aidiediepaste::platform::win_monitor_utils {

// Loads Shcore.dll strictly from System32 (DLL-hijack safe, cached once, zero new link libs)
// and queries MDT_EFFECTIVE_DPI for hMonitor, falling back cleanly to fallbackScale.
inline double queryMonitorNativeDpiScale(HMONITOR hMonitor, double fallbackScale = 1.0) noexcept {
    if (hMonitor != nullptr) {
        using GetDpiForMonitorFn =
            HRESULT(WINAPI*)(HMONITOR hmonitor, int dpiType, UINT* dpiX, UINT* dpiY);
        static const GetDpiForMonitorFn getDpiForMonitor = []() -> GetDpiForMonitorFn {
            HMODULE shcore =
                ::LoadLibraryExW(L"Shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (shcore == nullptr) {
                return nullptr;
            }
            return reinterpret_cast<GetDpiForMonitorFn>(
                ::GetProcAddress(shcore, "GetDpiForMonitor"));
        }();

        if (getDpiForMonitor != nullptr) {
            constexpr int kMdtEffectiveDpi = 0;
            UINT dpiX = 96U;
            UINT dpiY = 96U;
            if (SUCCEEDED(getDpiForMonitor(hMonitor, kMdtEffectiveDpi, &dpiX, &dpiY))) {
                const UINT effDpi = dpiX > 0U ? dpiX : dpiY;
                if (effDpi >= 48U && effDpi <= 960U) {
                    return static_cast<double>(effDpi) / 96.0;
                }
            }
        }
    }
    return (fallbackScale > 0.1 && std::isfinite(fallbackScale)) ? fallbackScale : 1.0;
}

inline std::vector<core::QtScreenSnapshot> snapshotQtScreens() {
    std::vector<core::QtScreenSnapshot> snapshots;
    if (QGuiApplication::instance() == nullptr) {
        return snapshots;
    }

    const QScreen* primaryScreen = QGuiApplication::primaryScreen();
    const QList<QScreen*> screens = QGuiApplication::screens();
    snapshots.reserve(static_cast<std::size_t>(screens.size()));
    for (const QScreen* screen : screens) {
        if (screen == nullptr) {
            continue;
        }
        const QRect g = screen->geometry();
        snapshots.push_back(core::QtScreenSnapshot{
            .name = screen->name().toStdString(),
            .logicalGeometry = {g.x(), g.y(), g.width(), g.height()},
            .devicePixelRatio = screen->devicePixelRatio(),
            .isPrimary = (screen == primaryScreen),
        });
    }
    return snapshots;
}

inline BOOL CALLBACK enumPhysicalMonitorProc(HMONITOR hMonitor,
                                             HDC /*hdcMonitor*/,
                                             LPRECT /*lprcMonitor*/,
                                             LPARAM dwData) {
    auto* monitors = reinterpret_cast<std::vector<core::PhysicalMonitorInput>*>(dwData);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(MONITORINFOEXW);
    if (::GetMonitorInfoW(hMonitor, &info) != FALSE) {
        const int width = info.rcMonitor.right - info.rcMonitor.left;
        const int height = info.rcMonitor.bottom - info.rcMonitor.top;
        if (width > 0 && height > 0) {
            monitors->push_back(core::PhysicalMonitorInput{
                .deviceName = QString::fromWCharArray(info.szDevice).toStdString(),
                .physicalBounds = {info.rcMonitor.left, info.rcMonitor.top, width, height},
                .nativeDpiScale = queryMonitorNativeDpiScale(hMonitor),
                .isPrimary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0,
            });
        }
    }
    return TRUE;
}

inline std::vector<core::PhysicalMonitorInput> enumeratePhysicalMonitors() {
    std::vector<core::PhysicalMonitorInput> monitors;
    if (::EnumDisplayMonitors(nullptr,
                              nullptr,
                              enumPhysicalMonitorProc,
                              reinterpret_cast<LPARAM>(&monitors)) == FALSE) {
        monitors.clear();
    }
    return monitors;
}

inline std::vector<core::MonitorScreenMatch> enumerateMatchedMonitors() {
    const std::vector<core::PhysicalMonitorInput> physical = enumeratePhysicalMonitors();
    if (physical.empty()) {
        return {};
    }
    const std::vector<core::QtScreenSnapshot> qtScreens = snapshotQtScreens();
    return core::matchPhysicalMonitorsToQtScreens(physical, qtScreens);
}

} // namespace aidiediepaste::platform::win_monitor_utils
