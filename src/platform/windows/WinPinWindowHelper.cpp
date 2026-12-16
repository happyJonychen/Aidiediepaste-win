#include "platform/windows/WinPinWindowHelper.h"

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
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

} // namespace aidiediepaste::platform
