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

# Ensure Qt6Core runtime DLL is discoverable when running CTest from build dir.
set_tests_properties(
    portable_config_tests
    capture_session_tests
    annotation_tests
    pin_and_hotkeys_tests
    floating_ui_tests
    startup_command_tests
    temp_file_cleanup_tests
    capture_history_tests
    PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
)
