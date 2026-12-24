#include "platform/windows/WinScrollHelper.h"

#include <windows.h>
#include <dwmapi.h>

namespace aidiediepaste::platform {
namespace {

// Windows 10 2004+ / Windows 11 display affinity flag excluding a window from BitBlt(CAPTUREBLT).
// Defined explicitly so compilation succeeds regardless of older SDK header versions.
constexpr DWORD kWdaExcludeFromCapture = 0x00000011U;

} // namespace

bool WinScrollHelper::moveCursorPhysical(core::PhysicalPoint pt) {
    return ::SetCursorPos(pt.x, pt.y) != FALSE;
}

std::optional<core::PhysicalPoint> WinScrollHelper::cursorPhysicalPosition() const {
    POINT pt{};
    if (::GetCursorPos(&pt) != FALSE) {
        return core::PhysicalPoint{pt.x, pt.y};
    }
    return std::nullopt;
}

bool WinScrollHelper::sendMouseWheel(int wheelDelta) {
    if (wheelDelta == 0) {
        return false;
    }

    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_WHEEL;
    input.mi.mouseData = static_cast<DWORD>(wheelDelta);
    return ::SendInput(1, &input, sizeof(INPUT)) == 1U;
}

void WinScrollHelper::applyClickThroughBorderStyles(std::uintptr_t nativeWinId) {
    if (nativeWinId == 0) {
        return;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return;
    }

    LONG_PTR exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    exStyle |= (WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT |
                WS_EX_LAYERED | WS_EX_NOACTIVATE);
    exStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);

    // Explicit layered alpha ensures non-WA_TranslucentBackground border strips remain crisp
    // and visible while passing 100% of mouse clicks and wheel events straight through.
    ::SetLayeredWindowAttributes(hwnd, 0, 235, LWA_ALPHA);

    ::SetWindowPos(hwnd,
                   HWND_TOPMOST,
                   0,
                   0,
                   0,
                   0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER |
                       SWP_FRAMECHANGED);
}

void WinScrollHelper::applyNonActivatingHudStyles(std::uintptr_t nativeWinId) {
    if (nativeWinId == 0) {
        return;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return;
    }

    LONG_PTR exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    exStyle |= (WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
    exStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW | WS_EX_TRANSPARENT);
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

bool WinScrollHelper::setWindowPhysicalRect(std::uintptr_t nativeWinId, core::PhysicalRect rect) {
    if (nativeWinId == 0 || rect.isEmpty()) {
        return false;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return false;
    }

    return ::SetWindowPos(hwnd,
                          HWND_TOPMOST,
                          rect.x,
                          rect.y,
                          rect.width,
                          rect.height,
                          SWP_NOACTIVATE | SWP_NOOWNERZORDER) != FALSE;
}

std::optional<core::PhysicalRect> WinScrollHelper::windowPhysicalRect(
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

    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        return std::nullopt;
    }
    return core::PhysicalRect{rc.left, rc.top, w, h};
}

bool WinScrollHelper::setExcludedFromCapture(std::uintptr_t nativeWinId) {
    if (nativeWinId == 0) {
        return false;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return false;
    }

    return ::SetWindowDisplayAffinity(hwnd, kWdaExcludeFromCapture) != FALSE;
}

bool WinScrollHelper::disableWindowTransitions(std::uintptr_t nativeWinId) {
    if (nativeWinId == 0) {
        return false;
    }

    HWND hwnd = reinterpret_cast<HWND>(nativeWinId);
    if (::IsWindow(hwnd) == FALSE) {
        return false;
    }

    BOOL disable = TRUE;
    return SUCCEEDED(::DwmSetWindowAttribute(
        hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disable, sizeof(disable)));
}

void WinScrollHelper::flushDwmComposition() {
    BOOL compositionEnabled = FALSE;
    if (SUCCEEDED(::DwmIsCompositionEnabled(&compositionEnabled)) && compositionEnabled != FALSE) {
        (void)::DwmFlush();
    }
}

bool WinScrollHelper::consumeEscapeKeyPressed() {
    return (::GetAsyncKeyState(VK_ESCAPE) & 0x8001) != 0;
}

} // namespace aidiediepaste::platform
