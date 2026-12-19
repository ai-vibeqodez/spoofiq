cmake_minimum_required(VERSION 3.25)

enable_testing()

# Fetch Catch2 v3 for testing
include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.4.0
)
FetchContent_MakeAvailable(Catch2)

# Test executable
add_executable(spoofiq_tests
    config_manager_tests.cpp
    panel_registry_tests.cpp
    overlay_canvas_tests.cpp
    i18n_tests.cpp
    font_manager_tests.cpp
    ui_i18n_tests.cpp
)

target_link_libraries(spoofiq_tests PRIVATE
    spoofiq_core
    spoofiq_ui
    Catch2::Catch2WithMain
    Threads::Threads
)

set_target_properties(spoofiq_tests PROPERTIES CXX_STANDARD 23)

# Register tests with CMake (manual registration)
add_test(NAME spoofiq_tests COMMAND spoofiq_tests)
