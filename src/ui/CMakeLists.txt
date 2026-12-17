add_library(aidiediepaste_ui STATIC
    TrayController.h
    TrayController.cpp
    AboutDialog.h
    AboutDialog.cpp
    ImageSaveHelper.h
    ImageSaveHelper.cpp
    MosaicCache.h
    MosaicCache.cpp
    AnnotationRenderer.h
    AnnotationRenderer.cpp
    InlineTextEditor.h
    InlineTextEditor.cpp
    CaptureToolbarTheme.h
    ToolbarIconButton.h
    ToolbarIconButton.cpp
    ActionTooltip.h
    ActionTooltip.cpp
    AnnotationStyleBar.h
    AnnotationStyleBar.cpp
    CaptureOverlayWidget.h
    CaptureOverlayWidget.cpp
    CaptureActionBar.h
    CaptureActionBar.cpp
    CaptureController.h
    CaptureController.cpp
    PinWindow.h
    PinWindow.cpp
    PinManager.h
    PinManager.cpp
    HotkeyCoordinator.h
    HotkeyCoordinator.cpp
    HotkeyInputWidget.h
    HotkeyInputWidget.cpp
    SettingsDialog.h
    SettingsDialog.cpp
)

target_include_directories(aidiediepaste_ui
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

target_link_libraries(aidiediepaste_ui
    PUBLIC
        aidiediepaste_core
        aidiediepaste_platform
        Qt6::Gui
        Qt6::Widgets
    PRIVATE
        aidiediepaste_compiler_options
)

set_source_files_properties(
    AboutDialog.cpp
    PROPERTIES
        OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/generated/AppVersionGenerated.h"
)
