cmake_minimum_required(VERSION 3.25)

enable_testing()

# Catch2 comes from the top-level CMakeLists.txt (one fetch, one version: CODE-22 had a second
# one here, v3.4.0 next to the root's v3.6.0). tests/ is only added when SPOOFIQ_BUILD_TESTS is ON.
if(NOT TARGET Catch2::Catch2WithMain)
    message(FATAL_ERROR "spoofiq_tests needs Catch2::Catch2WithMain, which the top-level CMakeLists.txt fetches")
endif()

# Test executable
add_executable(spoofiq_tests
    config_manager_tests.cpp
    panel_registry_tests.cpp
    overlay_canvas_tests.cpp
)

target_link_libraries(spoofiq_tests PRIVATE
    spoofiq_core
    Catch2::Catch2WithMain
    Threads::Threads
)

# The tests are code of this project too: they get its warning flags, and when
# SPOOFIQ_WARNINGS_AS_ERRORS is on they treat warnings as errors like every other target
# (CODE-19). A plain add_executable() had neither, not even -Wall.
if(SPOOFIQ_WARNINGS_AS_ERRORS)
    aw_configure_compiler(TARGET spoofiq_tests STRICT_WARNINGS)
else()
    aw_configure_compiler(TARGET spoofiq_tests)
endif()

# Catch2 names its per-TEST_CASE registration objects with the predefined macro __COUNTER__,
# which is not standard C++ yet: Clang 22 reports it as an extension under -Wpedantic, once
# per TEST_CASE and SECTION, and that is an error above. This switches Catch2 to __LINE__,
# its other way of making those names unique. Same tests, same names in the output.
target_compile_definitions(spoofiq_tests PRIVATE CATCH_CONFIG_NO_COUNTER)

set_target_properties(spoofiq_tests PROPERTIES CXX_STANDARD 23)

# Register tests with CMake (manual registration)
add_test(NAME spoofiq_tests COMMAND spoofiq_tests)

# ── EXIF writer and image pipeline tests (CODE-9, CODE-13, CODE-21; TEST-1, TEST-2, TEST-11, TEST-9) ──
# Self-contained: adds two sources and one compile definition to spoofiq_tests.
target_sources(spoofiq_tests PRIVATE
    metadata_io_tests.cpp
    image_processor_tests.cpp
)
target_compile_definitions(spoofiq_tests PRIVATE
    SPOOFIQ_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")

# ── Batch pipeline tests (TEST-3, TEST-10): orchestrator numbering policy and the async batch path ──
# and the CLI / config tests (TEST-4, TEST-9 config part): tests/cli_tests.cpp, tests/config_load_tests.cpp.
# Self-contained block appended at the end of this file. The tests generate their images in code
# (tests/batch_test_support.hpp), so they need no fixtures and no extra targets.
target_sources(spoofiq_tests PRIVATE
    batch_orchestrator_tests.cpp
    batch_pipeline_tests.cpp
    cli_tests.cpp
    config_load_tests.cpp
)

# ── Appearance tests (CODE-24): tests/appearance_tests.cpp, the saved theme, accent color and
# UI scale applied to an ImGui context. The look is set in spoofiq_ui, so the tests link it
# (and with it ImGui); a style needs no window and no renderer.
target_sources(spoofiq_tests PRIVATE appearance_tests.cpp)
target_link_libraries(spoofiq_tests PRIVATE spoofiq_ui)

# ── UI text guard (CODE-27): tests/ui_ascii_tests.cpp. ImGui's default font draws ASCII only, so
# the test reads the string literals of the UI sources under SPOOFIQ_SOURCE_DIR and the built-in
# presets, and fails on a character outside printable ASCII. Needs nothing but spoofiq_core.
target_sources(spoofiq_tests PRIVATE ui_ascii_tests.cpp)

# ── Localization tests (todo/i18n.md): tests/i18n_tests.cpp reads the embedded locales through
# the I18n core, tests/ui_i18n_tests.cpp draws the translated widgets in an ImGui context and
# tests/font_manager_tests.cpp builds the atlas of every language from the bundled fonts
# (assets/fonts/) and fails on a translation its font has no glyph for; the last two need
# spoofiq_ui, linked above, and no system font. "[fonts-real]" is opt-in: with SPOOFIQ_FONT_PATH
# and/or SPOOFIQ_CJK_FONT_PATH set it goes through those files instead.
target_sources(spoofiq_tests PRIVATE
    i18n_tests.cpp
    font_manager_tests.cpp
    ui_i18n_tests.cpp
)

# The tests are sources of this project too: on MSVC they read and write UTF-8 like every
# other target of it (CMakeLists.txt, "Character set of the sources"); tests/cli_tests.cpp and
# tests/font_manager_tests.cpp hold non-ASCII text.
if(MSVC)
    target_compile_options(spoofiq_tests PRIVATE /utf-8)
endif()

# ── Input of the batch panel (F-4): tests/dropped_input_tests.cpp sorts the paths of a drop
# without a window, tests/batch_panel_input_tests.cpp draws the panel into an ImGui context,
# presses its buttons through their ImGui IDs and starts a batch from dropped files. The folder
# dialog is a scripted FolderPicker: the real one needs a display and is never opened here.
target_sources(spoofiq_tests PRIVATE
    dropped_input_tests.cpp
    batch_panel_input_tests.cpp
)

# ── The layout of the Batch Spoofer tab (the "Metadata variation" block): tests/metadata_variation_layout_tests.cpp
# renders the tab through UiRoot at three window sizes and in two narrow ones with text at 130 %, and reads the ink
# of the tab's content back from the draw lists: nothing runs over the window border, text keeps a margin from it,
# no hint sits on an input, and the hint under "Base time" is whole and keeps more than a row spacing from its field.
target_sources(spoofiq_tests PRIVATE metadata_variation_layout_tests.cpp)

# ── The scopes of the ui tests: tests/ui_test_support.hpp (header-only, so nothing is added here).
# HeadlessUi is an ImGui context with the atlas of English, ImGuiContextScope a context without it,
# SharedStateScope none: each puts the state the application keeps in statics (the notice of the error
# dialog, the language and locales of I18n, the last language of FontManager, the console mirror and
# buffer of the logger) back as at startup, before the case and after it, so that no case depends on
# the one before it: the suite passes with --order rand (todo/testing-qa.md, TEST-13).
