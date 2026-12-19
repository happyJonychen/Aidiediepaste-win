#include "platform/windows/WinWindowDetector.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cwchar>

#include <windows.h>
#include <dwmapi.h>

namespace aidiediepaste::platform {
namespace {

constexpr int kMinWindowExtentPx = 16;

constexpr std::array<const wchar_t*, 11> kDeniedShellClasses = {{
    L"Progman",
    L"WorkerW",
    L"EdgeUiInputTopWndClass",
    L"Shell_InputSwitchTopLevelWindow",
    L"DummyDWMListenerWindow",
    L"MultitaskingViewFrame",
    L"ForegroundStaging",
    L"Windows.Internal.Shell.TabProxyWindow",
    L"Shell_LightDismissOverlay",
    L"SysShadow",
    L"tooltips_class32",
}};

bool isDeniedClassName(const wchar_t* className) noexcept {
    if (className == nullptr || className[0] == L'\0') {
        return false;
    }
    for (const wchar_t* denied : kDeniedShellClasses) {
        if (::_wcsicmp(className, denied) == 0) {
            return true;
        }
    }
    return false;
}

core::PhysicalRect toPhysicalRect(const RECT& r) noexcept {
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) {
        return {};
    }
    return {r.left, r.top, w, h};
}

core::PhysicalRect queryWindowFrameBounds(HWND hwnd) noexcept {
    RECT rect{};
    const HRESULT hr =
        ::DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect));
    if (SUCCEEDED(hr)) {
        const core::PhysicalRect dwmRect = toPhysicalRect(rect);
        if (!dwmRect.isEmpty()) {
            return dwmRect;
        }
    }

    if (::GetWindowRect(hwnd, &rect) != FALSE) {
        return toPhysicalRect(rect);
    }
    return {};
}

core::PhysicalRect clipToMonitors(core::PhysicalRect candidate,
                                  std::span<const core::MonitorDescriptor> monitors) noexcept {
    if (candidate.isEmpty() || monitors.empty()) {
        return {};
    }

    core::PhysicalRect clipped{};
    for (const auto& mon : monitors) {
        const core::PhysicalRect overlap = candidate.intersected(mon.physicalBounds);
        if (!overlap.isEmpty()) {
            clipped = clipped.united(overlap);
        }
    }
    return clipped;
}

struct EnumWindowsContext {
    std::span<const core::MonitorDescriptor> monitors;
    std::vector<core::WindowCandidate> candidates;
};

BOOL CALLBACK enumTopLevelWindowProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumWindowsContext*>(lParam);
    if (ctx == nullptr || hwnd == nullptr) {
        return TRUE;
    }

    // 1. Visible and non-minimized top-level windows only.
    if (::IsWindowVisible(hwnd) == FALSE || ::IsIconic(hwnd) != FALSE) {
        return TRUE;
    }

    // 2. Skip DWM-cloaked windows (suspended UWP apps, other Virtual Desktops, hidden shell).
    DWORD cloaked = 0;
    if (SUCCEEDED(::DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
        cloaked != 0) {
        return TRUE;
    }

    // 3. Skip click-through layered overlays and fully transparent LWA_ALPHA==0 windows.
    //    Preserve UpdateLayeredWindow per-pixel alpha windows (e.g. translucent PinWindows)
    //    where GetLayeredWindowAttributes returns FALSE.
    const LONG_PTR exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_LAYERED) != 0) {
        if ((exStyle & WS_EX_TRANSPARENT) != 0) {
            return TRUE;
        }
        BYTE alpha = 255;
        DWORD flags = 0;
        if (::GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) != FALSE) {
            if ((flags & LWA_ALPHA) != 0 && alpha == 0) {
                return TRUE;
            }
        }
    }

    // 4. Filter background desktop/shell/shadow/tooltip ghost classes while keeping taskbar,
    //    visible ApplicationFrameWindow (UWP), and visible PinWindows snappable.
    wchar_t className[256]{};
    const int classLen = ::GetClassNameW(hwnd, className, static_cast<int>(std::size(className)));
    if (classLen > 0 && isDeniedClassName(className)) {
        return TRUE;
    }

    // 5. Query exact DWM extended frame bounds (strips Windows 10/11 drop-shadow margins).
    core::PhysicalRect candidate = queryWindowFrameBounds(hwnd);
    if (candidate.isEmpty()) {
        return TRUE;
    }

    // 6. Maximized overflow guard: clamp maximized windows strictly to their nearest monitor
    //    so frame margins never bleed onto adjacent monitors.
    if (::IsZoomed(hwnd) != FALSE) {
        if (HMONITOR hMon = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)) {
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (::GetMonitorInfoW(hMon, &mi) != FALSE) {
                candidate = candidate.intersected(toPhysicalRect(mi.rcMonitor));
            }
        }
    }

    // 7. Clip against captured monitor bounds and discard tiny helper windows.
    candidate = clipToMonitors(candidate, ctx->monitors);
    if (candidate.width < kMinWindowExtentPx || candidate.height < kMinWindowExtentPx) {
        return TRUE;
    }

    const bool duplicateBounds =
        std::any_of(ctx->candidates.begin(),
                    ctx->candidates.end(),
                    [&candidate](const core::WindowCandidate& existing) {
                        return existing.bounds == candidate;
                    });
    if (!duplicateBounds) {
        ctx->candidates.push_back(core::WindowCandidate{
            .nativeHandle = reinterpret_cast<std::uintptr_t>(hwnd),
            .bounds = candidate,
        });
    }

    return TRUE;
}

} // namespace

std::vector<core::WindowCandidate> WinWindowDetector::snapshotVisibleWindows(
    std::span<const core::MonitorDescriptor> monitors) {
    if (monitors.empty()) {
        return {};
    }

    EnumWindowsContext ctx{
        .monitors = monitors,
        .candidates = {},
    };
    ctx.candidates.reserve(32);

    ::EnumWindows(enumTopLevelWindowProc, reinterpret_cast<LPARAM>(&ctx));
    return std::move(ctx.candidates);
}

} // namespace aidiediepaste::platform
