cmake_minimum_required(VERSION 3.24)

project(Aidiediepaste
    VERSION 0.10.0
    DESCRIPTION "Ultra-fast, lightweight, portable screenshot and screen-pinning utility for Windows"
    LANGUAGES C CXX
)

if(NOT WIN32)
    message(FATAL_ERROR "Aidiediepaste V1 targets Windows 10 (1903+) / Windows 11 x64 only.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(AIDIEDIEPASTE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors (/WX / -Werror)" OFF)
option(AIDIEDIEPASTE_REQUIRE_RAPIDOCR "Require fetched ONNX Runtime C API header during configure" OFF)
set(AIDIEDIEPASTE_OCR_CACHE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ocr-cache" CACHE PATH
    "Directory containing fetched offline RapidOCR assets (from scripts/fetch-ocr-assets.ps1)")
set(AIDIEDIEPASTE_VERSION "" CACHE STRING "Optional release version override (e.g. 1.0.0 or v1.0.0-rc.1)")

set(AIDIEDIEPASTE_EFFECTIVE_VERSION "${PROJECT_VERSION}")
if(NOT "${AIDIEDIEPASTE_VERSION}" STREQUAL "")
    string(REGEX REPLACE "^[vV]" "" AIDIEDIEPASTE_EFFECTIVE_VERSION "${AIDIEDIEPASTE_VERSION}")
endif()

if(AIDIEDIEPASTE_EFFECTIVE_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)([+.-][0-9A-Za-z.-]+)?$")
    set(AIDIEDIEPASTE_VER_MAJOR "${CMAKE_MATCH_1}")
    set(AIDIEDIEPASTE_VER_MINOR "${CMAKE_MATCH_2}")
    set(AIDIEDIEPASTE_VER_PATCH "${CMAKE_MATCH_3}")
else()
    message(FATAL_ERROR
        "Invalid AIDIEDIEPASTE_VERSION '${AIDIEDIEPASTE_VERSION}'. Expected semver format X.Y.Z or vX.Y.Z[-prerelease].")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/version/AppVersionGenerated.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/AppVersionGenerated.h"
    @ONLY
)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets)
qt_standard_project_setup()

# Commercial-safe LGPLv3 invariant: enforce dynamic Qt linking only.
foreach(_qt_target IN ITEMS Qt6::Core Qt6::Gui Qt6::Widgets)
    get_target_property(_qt_target_type ${_qt_target} TYPE)
    if(NOT _qt_target_type STREQUAL "SHARED_LIBRARY")
        message(FATAL_ERROR
            "${_qt_target} has target type '${_qt_target_type}'. "
            "Aidiediepaste requires dynamically linked Qt 6 shared libraries (LGPLv3 compliance).")
    endif()
endforeach()

add_library(aidiediepaste_compiler_options INTERFACE)
target_include_directories(aidiediepaste_compiler_options INTERFACE
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
)
if(MSVC)
    target_compile_options(aidiediepaste_compiler_options INTERFACE
        /W4
        /permissive-
        /Zc:__cplusplus
        /utf-8
        /external:anglebrackets
        /external:W0
    )
    if(AIDIEDIEPASTE_WARNINGS_AS_ERRORS)
        target_compile_options(aidiediepaste_compiler_options INTERFACE /WX)
    endif()
    target_compile_definitions(aidiediepaste_compiler_options INTERFACE
        UNICODE
        _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
else()
    target_compile_options(aidiediepaste_compiler_options INTERFACE
        -Wall
        -Wextra
        -Wpedantic
    )
    if(AIDIEDIEPASTE_WARNINGS_AS_ERRORS)
        target_compile_options(aidiediepaste_compiler_options INTERFACE -Werror)
    endif()
endif()

add_subdirectory(src/core)
add_subdirectory(src/platform)
add_subdirectory(src/ui)

qt_add_executable(Aidiediepaste WIN32
    src/main.cpp
    resources/Aidiediepaste.manifest
    resources/Aidiediepaste.rc
)

set_source_files_properties(
    src/main.cpp
    PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/AppVersionGenerated.h"
)

set_source_files_properties(
    resources/Aidiediepaste.rc
    PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/AppVersionGenerated.h;${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/Aidiediepaste.ico"
)

target_link_libraries(Aidiediepaste PRIVATE
    aidiediepaste_ui
    aidiediepaste_platform
    aidiediepaste_core
    aidiediepaste_compiler_options
)

if(MSVC)
    # Our Aidiediepaste.manifest explicitly declares asInvoker; disable MSVC's
    # auto-generated UAC fragment so mt.exe does not hit a duplicate element conflict.
    target_link_options(Aidiediepaste PRIVATE /MANIFESTUAC:NO)
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
