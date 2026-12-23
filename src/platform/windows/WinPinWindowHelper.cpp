#include "platform/windows/WinPinWindowHelper.h"

#include "platform/windows/WinMonitorUtils.h"

#include <QString>

#include <array>
#include <string>
#include <vector>

#include <windows.h>

namespace aidiediepaste::platform {

void WinPinWindowHelper::applyPinWindowStyles(std::uintptr_t nativeWinId) {
    if (nativeWinId == 0) {
        return;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return;
    }

    // Intentionally do NOT add WS_EX_NOACTIVATE so CaptureOverlayWidget (InlineTextEditor &
    // capture shortcuts) and PinWindow keyboard shortcuts retain normal activation/focus.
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
    const std::vector<core::MonitorScreenMatch> matched =
        win_monitor_utils::enumerateMatchedMonitors();
    std::vector<core::MonitorDescriptor> result;
    result.reserve(matched.size());
    for (const auto& entry : matched) {
        result.push_back(entry.descriptor);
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

    const std::string deviceId = QString::fromWCharArray(info.szDevice).toStdString();
    const core::PhysicalRect physBounds{info.rcMonitor.left, info.rcMonitor.top, width, height};

    // Resolve via full 1-to-1 monitor matching first so identical-resolution external monitors
    // always produce the exact same QScreen mapping as enumerateMonitors() and captureAllMonitors().
    const std::vector<core::MonitorScreenMatch> allMatched =
        win_monitor_utils::enumerateMatchedMonitors();
    for (const auto& entry : allMatched) {
        if (entry.descriptor.physicalBounds == physBounds &&
            (entry.descriptor.id == deviceId || deviceId.empty())) {
            return entry.descriptor;
        }
    }
    for (const auto& entry : allMatched) {
        if (entry.descriptor.physicalBounds == physBounds) {
            return entry.descriptor;
        }
    }

    const UINT winDpi = ::GetDpiForWindow(hwnd);
    const double fallbackDpr = (winDpi > 0u) ? static_cast<double>(winDpi) / 96.0 : 1.0;
    const std::array<core::PhysicalMonitorInput, 1> singleMon{{
        core::PhysicalMonitorInput{
            .deviceName = deviceId,
            .physicalBounds = physBounds,
            .nativeDpiScale = win_monitor_utils::queryMonitorNativeDpiScale(hMonitor, fallbackDpr),
            .isPrimary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0,
        },
    }};
    const std::vector<core::QtScreenSnapshot> qtScreens = win_monitor_utils::snapshotQtScreens();
    const auto matched = core::matchPhysicalMonitorsToQtScreens(singleMon, qtScreens);
    if (!matched.empty()) {
        return matched.front().descriptor;
    }
    return std::nullopt;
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
