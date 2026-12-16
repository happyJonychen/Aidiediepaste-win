add_library(aidiediepaste_platform STATIC
    IScreenCapturer.h
    IHotkeyManager.h
    IClipboardService.h
    IPinWindowHelper.h
    windows/SingleInstanceGuard.h
    windows/SingleInstanceGuard.cpp
    windows/WinHotkeyManager.h
    windows/WinHotkeyManager.cpp
    windows/GdiScreenCapturer.h
    windows/GdiScreenCapturer.cpp
    windows/WinClipboardService.h
    windows/WinClipboardService.cpp
    windows/WinPinWindowHelper.h
    windows/WinPinWindowHelper.cpp
)

target_include_directories(aidiediepaste_platform
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

target_link_libraries(aidiediepaste_platform
    PUBLIC
        aidiediepaste_core
        Qt6::Gui
    PRIVATE
        aidiediepaste_compiler_options
        gdi32
        user32
)
