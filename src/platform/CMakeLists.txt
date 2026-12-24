add_library(aidiediepaste_platform STATIC
    IScreenCapturer.h
    IHotkeyManager.h
    IClipboardService.h
    IPinWindowHelper.h
    IScrollHelper.h
    IStartupManager.h
    ISubElementDetector.h
    IWindowDetector.h
    IOcrService.h
    ISecretProtector.h
    ITranslationService.h
    IUpdateService.h
    windows/SingleInstanceGuard.h
    windows/SingleInstanceGuard.cpp
    windows/WinHotkeyManager.h
    windows/WinHotkeyManager.cpp
    windows/WinMonitorUtils.h
    windows/GdiScreenCapturer.h
    windows/GdiScreenCapturer.cpp
    windows/WinClipboardService.h
    windows/WinClipboardService.cpp
    windows/WinPinWindowHelper.h
    windows/WinPinWindowHelper.cpp
    windows/WinScrollHelper.h
    windows/WinScrollHelper.cpp
    windows/WinStartupManager.h
    windows/WinStartupManager.cpp
    windows/WinSubElementDetector.h
    windows/WinSubElementDetector.cpp
    windows/WinWindowDetector.h
    windows/WinWindowDetector.cpp
    windows/WinOcrService.h
    windows/WinOcrService.cpp
    windows/RapidOcrService.h
    windows/RapidOcrService.cpp
    windows/HybridOcrService.h
    windows/HybridOcrService.cpp
    windows/UpdateDiagnosticsLog.h
    windows/UpdateDiagnosticsLog.cpp
    windows/WinUpdateService.h
    windows/WinUpdateService.cpp
    windows/PortableUpdateApplier.h
    windows/PortableUpdateApplier.cpp
    windows/WinSecretProtector.h
    windows/WinSecretProtector.cpp
    windows/WinTranslationService.h
    windows/WinTranslationService.cpp
)

# Isolated MIT-licensed miniz static library (warning-suppressed so our /W4 /WX stays clean;
# keeps MINIZ_NO_STDIO undefined so _wfopen + mz_zip_reader_init_cfile supports UTF-16 paths).
add_library(aidiediepaste_miniz STATIC
    "${CMAKE_SOURCE_DIR}/third_party/miniz/miniz.c"
)

target_include_directories(aidiediepaste_miniz
    SYSTEM PUBLIC
        "${CMAKE_SOURCE_DIR}/third_party/miniz"
)

target_compile_definitions(aidiediepaste_miniz
    PUBLIC
        MINIZ_NO_ZLIB_COMPATIBLE_NAMES
)

if(MSVC)
    target_compile_options(aidiediepaste_miniz PRIVATE /W0 /utf-8)
else()
    target_compile_options(aidiediepaste_miniz PRIVATE -w)
endif()

set(_aidiediepaste_ort_include_dir "${AIDIEDIEPASTE_OCR_CACHE_DIR}/include")
if(EXISTS "${_aidiediepaste_ort_include_dir}/onnxruntime_c_api.h")
    message(STATUS "RapidOCR: found onnxruntime_c_api.h in '${_aidiediepaste_ort_include_dir}'")
    target_include_directories(aidiediepaste_platform
        SYSTEM PRIVATE
            "${_aidiediepaste_ort_include_dir}"
    )
    target_compile_definitions(aidiediepaste_platform
        PRIVATE
            AIDIEDIEPASTE_HAS_ORT_HEADER=1
    )
elseif(AIDIEDIEPASTE_REQUIRE_RAPIDOCR)
    message(FATAL_ERROR
        "AIDIEDIEPASTE_REQUIRE_RAPIDOCR=ON, but '${_aidiediepaste_ort_include_dir}/onnxruntime_c_api.h' was not found. "
        "Run scripts/fetch-ocr-assets.ps1 before configuring CMake.")
else()
    message(WARNING
        "RapidOCR: onnxruntime_c_api.h not found in '${_aidiediepaste_ort_include_dir}'. "
        "Building with Windows.Media.Ocr fallback only. Run scripts/fetch-ocr-assets.ps1 to enable RapidOCR.")
    target_compile_definitions(aidiediepaste_platform
        PRIVATE
            AIDIEDIEPASTE_HAS_ORT_HEADER=0
    )
endif()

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
        aidiediepaste_miniz
        advapi32
        bcrypt
        crypt32
        dwmapi
        gdi32
        ole32
        oleaut32
        runtimeobject
        shell32
        uiautomationcore
        user32
        winhttp
)
