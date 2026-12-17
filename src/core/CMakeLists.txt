add_library(aidiediepaste_core STATIC
    version/AppInfo.h
    config/PortableConfig.h
    config/PortableConfig.cpp
    config/AppSettings.h
    config/AppSettings.cpp
    capture/GeometryTypes.h
    capture/FloatingUiPlacement.h
    capture/CaptureSession.h
    capture/CaptureSession.cpp
    annotation/AnnotationTypes.h
    annotation/AnnotationDocument.h
    annotation/AnnotationDocument.cpp
    annotation/AnnotationEditing.h
    annotation/AnnotationEditing.cpp
    annotation/CommandStack.h
    annotation/CommandStack.cpp
    pin/PinTransform.h
    pin/PinTransform.cpp
    hotkeys/HotkeyBinding.h
    hotkeys/HotkeyBinding.cpp
)

target_include_directories(aidiediepaste_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/.."
        "${CMAKE_BINARY_DIR}/generated"
)

target_link_libraries(aidiediepaste_core
    PUBLIC
        Qt6::Core
    PRIVATE
        aidiediepaste_compiler_options
)
