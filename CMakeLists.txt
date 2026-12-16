cmake_minimum_required(VERSION 3.24)

project(Aidiediepaste
    VERSION 0.1.0
    DESCRIPTION "Ultra-fast, lightweight, portable screenshot and screen-pinning utility for Windows"
    LANGUAGES CXX
)

if(NOT WIN32)
    message(FATAL_ERROR "Aidiediepaste V1 targets Windows 10 (1903+) / Windows 11 x64 only.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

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
if(MSVC)
    target_compile_options(aidiediepaste_compiler_options INTERFACE
        /W4
        /permissive-
        /Zc:__cplusplus
        /utf-8
        /external:anglebrackets
        /external:W0
    )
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
endif()

add_subdirectory(src/core)
add_subdirectory(src/platform)
add_subdirectory(src/ui)

qt_add_executable(Aidiediepaste WIN32
    src/main.cpp
    resources/Aidiediepaste.manifest
    resources/Aidiediepaste.rc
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
