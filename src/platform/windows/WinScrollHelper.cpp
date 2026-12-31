#include "platform/windows/WinScrollHelper.h"

#include <algorithm>
#include <array>
#include <cwchar>

#include <windows.h>
#include <dwmapi.h>

namespace aidiediepaste::platform {
namespace {

// Windows 10 2004+ / Windows 11 display affinity flag excluding a window from BitBlt(CAPTUREBLT).
// Defined explicitly so compilation succeeds regardless of older SDK header versions.
constexpr DWORD kWdaExcludeFromCapture = 0x00000011U;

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

[[nodiscard]] bool isOwnProcessWindow(HWND hwnd, DWORD selfPid) noexcept {
    if (hwnd == nullptr) {
        return false;
    }
    DWORD pid = 0;
    ::GetWindowThreadProcessId(hwnd, &pid);
    return pid == selfPid;
}

[[nodiscard]] bool isDesktopOrShellRoot(HWND hwnd) noexcept {
    return hwnd == nullptr || hwnd == ::GetDesktopWindow() || hwnd == ::GetShellWindow();
}

[[nodiscard]] bool isDeniedWindowClass(HWND hwnd) noexcept {
    wchar_t className[256]{};
    const int len = ::GetClassNameW(hwnd, className, static_cast<int>(std::size(className)));
    if (len <= 0) {
        return false;
    }
    for (const wchar_t* denied : kDeniedShellClasses) {
        if (::_wcsicmp(className, denied) == 0) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool isTopLevelCloakedOrTransparent(HWND hwnd) noexcept {
    DWORD cloaked = 0;
    if (SUCCEEDED(::DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
        cloaked != 0) {
        return true;
    }

    const LONG_PTR exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TRANSPARENT) != 0) {
        return true;
    }
    if ((exStyle & WS_EX_LAYERED) != 0) {
        BYTE alpha = 255;
        DWORD flags = 0;
        if (::GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) != FALSE) {
            if ((flags & LWA_ALPHA) != 0 && alpha == 0) {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] bool queryTopLevelBounds(HWND hwnd, RECT& outRect) noexcept {
    if (SUCCEEDED(::DwmGetWindowAttribute(
            hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &outRect, sizeof(outRect))) &&
        outRect.right > outRect.left && outRect.bottom > outRect.top) {
        return true;
    }
    if (::GetWindowRect(hwnd, &outRect) != FALSE &&
        outRect.right > outRect.left && outRect.bottom > outRect.top) {
        return true;
    }
    return false;
}

[[nodiscard]] HWND descendToDeepestChild(HWND start, POINT screenPt, DWORD selfPid) noexcept {
    HWND cur = start;
    constexpr int kMaxChildDepth = 32;
    for (int depth = 0; depth < kMaxChildDepth; ++depth) {
        POINT clientPt = screenPt;
        if (::ScreenToClient(cur, &clientPt) == FALSE) {
            break;
        }
        HWND child = ::ChildWindowFromPointEx(
            cur,
            clientPt,
            CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
        if (child == nullptr || child == cur || ::IsWindow(child) == FALSE) {
            break;
        }
        if (isOwnProcessWindow(child, selfPid) || isDesktopOrShellRoot(child)) {
            break;
        }
        cur = child;
    }
    return cur;
}

struct EnumScrollTargetContext {
    POINT screenPt{};
    DWORD selfPid = 0;
    HWND found = nullptr;
};

BOOL CALLBACK findTopLevelScrollTargetProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumScrollTargetContext*>(lParam);
    if (ctx == nullptr || hwnd == nullptr) {
        return TRUE;
    }
    if (isDesktopOrShellRoot(hwnd) || isOwnProcessWindow(hwnd, ctx->selfPid)) {
        return TRUE;
    }
    if (::IsWindowVisible(hwnd) == FALSE || ::IsIconic(hwnd) != FALSE ||
        ::IsWindowEnabled(hwnd) == FALSE) {
        return TRUE;
    }
    if (isTopLevelCloakedOrTransparent(hwnd) || isDeniedWindowClass(hwnd)) {
        return TRUE;
    }

    RECT rc{};
    if (!queryTopLevelBounds(hwnd, rc) || ::PtInRect(&rc, ctx->screenPt) == FALSE) {
        return TRUE;
    }

    ctx->found = hwnd;
    return FALSE; // EnumWindows iterates Z-order topmost-first; stop at the first visible hit.
}

[[nodiscard]] HWND resolveScrollTargetWindow(POINT screenPt, bool preferParent) noexcept {
    const DWORD selfPid = ::GetCurrentProcessId();
    HWND target = nullptr;

    // Fast path: WindowFromPoint when it directly hits a visible, enabled external window.
    HWND hit = ::WindowFromPoint(screenPt);
    if (hit != nullptr && ::IsWindow(hit) != FALSE &&
        !isOwnProcessWindow(hit, selfPid) && !isDesktopOrShellRoot(hit) &&
        ::IsWindowVisible(hit) != FALSE && ::IsWindowEnabled(hit) != FALSE &&
        (::GetWindowLongPtrW(hit, GWL_EXSTYLE) & WS_EX_TRANSPARENT) == 0) {
        HWND root = ::GetAncestor(hit, GA_ROOT);
        if (root == nullptr) {
            root = hit;
        }
        if (!isDesktopOrShellRoot(root) && !isOwnProcessWindow(root, selfPid) &&
            ::IsWindowVisible(root) != FALSE && ::IsIconic(root) == FALSE &&
            ::IsWindowEnabled(root) != FALSE && !isTopLevelCloakedOrTransparent(root) &&
            !isDeniedWindowClass(root)) {
            target = descendToDeepestChild(hit, screenPt, selfPid);
        }
    }

    // Z-order EnumWindows fallback (e.g. when ScrollCaptureHud, a border strip, a PinWindow,
    // or a click-through overlay sits over `screenPt`).
    if (target == nullptr) {
        EnumScrollTargetContext ctx{
            .screenPt = screenPt,
            .selfPid = selfPid,
            .found = nullptr,
        };
        ::EnumWindows(findTopLevelScrollTargetProc, reinterpret_cast<LPARAM>(&ctx));
        if (ctx.found != nullptr) {
            target = descendToDeepestChild(ctx.found, screenPt, selfPid);
        }
    }

    if (target == nullptr || ::IsWindow(target) == FALSE ||
        isOwnProcessWindow(target, selfPid) || isDesktopOrShellRoot(target)) {
        return nullptr;
    }

    if (preferParent) {
        HWND root = ::GetAncestor(target, GA_ROOT);
        HWND parent = ::GetAncestor(target, GA_PARENT);
        if (parent != nullptr && parent != target &&
            !isDesktopOrShellRoot(parent) && !isOwnProcessWindow(parent, selfPid) &&
            ::IsWindow(parent) != FALSE && ::IsWindowVisible(parent) != FALSE &&
            ::IsWindowEnabled(parent) != FALSE &&
            (root == nullptr || ::GetAncestor(parent, GA_ROOT) == root)) {
            target = parent;
        }
    }

    return target;
}

} // namespace

ScrollPostStatus WinScrollHelper::postMouseWheelAtPhysicalPoint(core::PhysicalPoint pt,
                                                                int wheelDelta,
                                                                bool preferParent) {
    if (wheelDelta == 0) {
        return ScrollPostStatus::NoTargetWindow;
    }

    const POINT screenPt{pt.x, pt.y};
    HWND targetHwnd = resolveScrollTargetWindow(screenPt, preferParent);
    if (targetHwnd == nullptr) {
        return ScrollPostStatus::NoTargetWindow;
    }

    const SHORT clampedDelta = static_cast<SHORT>(std::clamp(wheelDelta, -32768, 32767));
    const SHORT clampedX = static_cast<SHORT>(std::clamp(pt.x, -32768, 32767));
    const SHORT clampedY = static_cast<SHORT>(std::clamp(pt.y, -32768, 32767));
    const WPARAM wParam = MAKEWPARAM(0, static_cast<WORD>(clampedDelta));
    const LPARAM lParam = MAKELPARAM(static_cast<WORD>(clampedX), static_cast<WORD>(clampedY));

    ::SetLastError(ERROR_SUCCESS);
    if (::PostMessageW(targetHwnd, WM_MOUSEWHEEL, wParam, lParam) == FALSE) {
        return (::GetLastError() == ERROR_ACCESS_DENIED)
                   ? ScrollPostStatus::AccessDeniedUipi
                   : ScrollPostStatus::NoTargetWindow;
    }

    return ScrollPostStatus::Posted;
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
