add_executable(test_portable_config
    test_portable_config.cpp
)

target_link_libraries(test_portable_config
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME portable_config_tests COMMAND test_portable_config)

add_executable(test_capture_session
    test_capture_session.cpp
)

target_link_libraries(test_capture_session
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME capture_session_tests COMMAND test_capture_session)

add_executable(test_annotations
    test_annotations.cpp
)

target_link_libraries(test_annotations
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME annotation_tests COMMAND test_annotations)

add_executable(test_pin_and_hotkeys
    test_pin_and_hotkeys.cpp
)

target_link_libraries(test_pin_and_hotkeys
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME pin_and_hotkeys_tests COMMAND test_pin_and_hotkeys)

add_executable(test_floating_ui
    test_floating_ui.cpp
)

target_link_libraries(test_floating_ui
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME floating_ui_tests COMMAND test_floating_ui)

add_executable(test_startup_command
    test_startup_command.cpp
)

target_link_libraries(test_startup_command
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME startup_command_tests COMMAND test_startup_command)

add_executable(test_temp_file_cleanup
    test_temp_file_cleanup.cpp
)

target_link_libraries(test_temp_file_cleanup
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME temp_file_cleanup_tests COMMAND test_temp_file_cleanup)

add_executable(test_capture_history
    test_capture_history.cpp
)

target_link_libraries(test_capture_history
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME capture_history_tests COMMAND test_capture_history)

add_executable(test_scroll_stitcher
    test_scroll_stitcher.cpp
)

target_link_libraries(test_scroll_stitcher
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME scroll_stitcher_tests COMMAND test_scroll_stitcher)

add_executable(test_i18n
    test_i18n.cpp
)

target_link_libraries(test_i18n
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME i18n_tests COMMAND test_i18n)

add_executable(test_ocr
    test_ocr.cpp
)

target_link_libraries(test_ocr
    PRIVATE
        aidiediepaste_core
        aidiediepaste_compiler_options
)

add_test(NAME ocr_tests COMMAND test_ocr)

add_executable(test_app_icon
    test_app_icon.cpp
    "${CMAKE_SOURCE_DIR}/src/ui/AppIcon.cpp"
)

target_include_directories(test_app_icon
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
)

target_compile_definitions(test_app_icon
    PRIVATE
        AIDIEDIEPASTE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

target_link_libraries(test_app_icon
    PRIVATE
        Qt6::Core
        Qt6::Gui
        aidiediepaste_compiler_options
)

add_test(NAME app_icon_tests COMMAND test_app_icon)

add_executable(test_rapid_ocr_e2e
    test_rapid_ocr_e2e.cpp
    "${CMAKE_SOURCE_DIR}/src/ui/AnnotationRenderer.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/MosaicCache.cpp"
)

target_include_directories(test_rapid_ocr_e2e
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
)

target_compile_definitions(test_rapid_ocr_e2e
    PRIVATE
        AIDIEDIEPASTE_OCR_CACHE_DIR="${AIDIEDIEPASTE_OCR_CACHE_DIR}"
)

target_link_libraries(test_rapid_ocr_e2e
    PRIVATE
        aidiediepaste_platform
        aidiediepaste_core
        Qt6::Core
        Qt6::Gui
        aidiediepaste_compiler_options
)

add_test(NAME rapid_ocr_e2e_tests COMMAND test_rapid_ocr_e2e)

add_executable(test_update
    test_update.cpp
)

target_link_libraries(test_update
    PRIVATE
        aidiediepaste_ui
        aidiediepaste_platform
        aidiediepaste_core
        aidiediepaste_miniz
        Qt6::Core
        Qt6::Widgets
        aidiediepaste_compiler_options
)

add_test(NAME update_tests COMMAND test_update)

add_executable(test_user_guide
    test_user_guide.cpp
)

target_link_libraries(test_user_guide
    PRIVATE
        aidiediepaste_ui
        aidiediepaste_platform
        aidiediepaste_core
        Qt6::Core
        Qt6::Widgets
        aidiediepaste_compiler_options
)

add_test(NAME user_guide_tests COMMAND test_user_guide)

add_executable(test_translation
    test_translation.cpp
    "${CMAKE_SOURCE_DIR}/src/ui/OverlayTranslationRenderer.cpp"
)

target_include_directories(test_translation
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(test_translation
    PRIVATE
        aidiediepaste_platform
        aidiediepaste_core
        Qt6::Core
        Qt6::Gui
        aidiediepaste_compiler_options
)

add_test(NAME translation_tests COMMAND test_translation)

add_executable(test_scroll_capture
    test_scroll_capture.cpp
)

target_link_libraries(test_scroll_capture
    PRIVATE
        aidiediepaste_ui
        aidiediepaste_platform
        aidiediepaste_core
        Qt6::Core
        Qt6::Widgets
        user32
        aidiediepaste_compiler_options
)

add_test(NAME scroll_capture_tests COMMAND test_scroll_capture)

# Ensure Qt6Core runtime DLL (and QPA plugins for QGuiApplication font rendering) are discoverable.
set_tests_properties(
    portable_config_tests
    capture_session_tests
    annotation_tests
    pin_and_hotkeys_tests
    floating_ui_tests
    startup_command_tests
    temp_file_cleanup_tests
    capture_history_tests
    scroll_stitcher_tests
    i18n_tests
    ocr_tests
    app_icon_tests
    PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
)

set_tests_properties(
    rapid_ocr_e2e_tests
    PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_PLUGIN_PATH=set:$<TARGET_FILE_DIR:Qt6::Core>/../plugins"
)

set_tests_properties(
    update_tests
    user_guide_tests
    translation_tests
    scroll_capture_tests
    PROPERTIES
        ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_PLUGIN_PATH=set:$<TARGET_FILE_DIR:Qt6::Core>/../plugins;QT_QPA_PLATFORM=set:offscreen"
)
