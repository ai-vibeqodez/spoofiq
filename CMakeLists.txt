cmake_minimum_required(VERSION 3.23)

include(FetchContent)

# aw_cmake_modules: prefer local checkout, fallback to GitHub
set(AW_CMAKE_MODULES_LOCAL_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../template_cpp/cmake")
if(EXISTS "${AW_CMAKE_MODULES_LOCAL_PATH}/AWProject.cmake")
    message(STATUS "Using local aw_cmake_modules from ../template_cpp")
    list(APPEND CMAKE_MODULE_PATH "${AW_CMAKE_MODULES_LOCAL_PATH}")
else()
    message(STATUS "Local aw_cmake_modules not found, fetching from GitHub")
    FetchContent_Declare(
        aw_cmake_modules
        GIT_REPOSITORY https://github.com/ai-warevo/template_cpp.git
        GIT_TAG v0.6.10  # e34b2a0c2807769e07534cad0bce4a33bac91511
        GIT_SHALLOW ON
        SOURCE_SUBDIR cmake)
    FetchContent_MakeAvailable(aw_cmake_modules)
    list(APPEND CMAKE_MODULE_PATH "${aw_cmake_modules_SOURCE_DIR}/cmake")
endif()

include(AWProject)
aw_project_prepare(NAME spoofiq NAMESPACE aw::spoofiq)
project(${AW_PROJECT_NAME} VERSION ${AW_PROJECT_VERSION} LANGUAGES CXX)

# Declared before aw_project_setup(): its option() of the same name would otherwise create
# the cache entry with its own default (OFF), and a set(... CACHE ...) afterwards cannot
# change an entry that exists. option() leaves the entry made here alone, so a configure
# without -D shows ON, and -DSPOOFIQ_WARNINGS_AS_ERRORS=OFF on the command line stays OFF.
# A build tree configured before this keeps its OFF: pass -D...=ON once or delete it.
set(SPOOFIQ_WARNINGS_AS_ERRORS ON CACHE BOOL
    "Treat warnings as errors in every target of this project (-Wshadow -Wconversion -Werror, /WX with /W4)")
aw_project_setup(PREFIX SPOOFIQ BUILD_TESTS BUILD_APP BUILD_OVERLAY)

find_package(Threads REQUIRED)
find_package(OpenGL REQUIRED)
aw_check_cxx23_runtime()

include(DependencyCache)

# ── Core Dependencies ──────────────────────────────────────────────────────────
# All dependencies are pinned (revision noted next to each GIT_TAG) so that a
# fresh clone configures the same way everywhere. aw_fetch_dependency() always
# clones shallow, and a shallow clone only contains tags and branch tips, so
# anything fetched through it is pinned to a tag; a commit hash that is not a
# branch tip fails to check out ("unable to read tree").
# Its OPTIONS must be one quoted "VAR value" string per entry (DependencyCache.cmake
# matches "^(VAR) (value)$" against each list element): an unquoted `VAR value` is
# two elements, never matches, and is silently dropped.

# aw::tpl (TPL: Task Parallel Library)
# v4.2.8 is the last release that is consumable through FetchContent as-is.
# From v4.2.9 on tpl defaults AW_TPL_BUILD_TESTS / AW_TPL_INSTALL to ON and
# requires an installed Catch2 during configure.
if(NOT TARGET aw::tpl)
    aw_fetch_dependency(
        NAME aw_tpl
        GIT_REPOSITORY https://github.com/ai-warevo/tpl.git
        GIT_TAG v4.2.8  # 50e594d987bd4147d12ed9ce2d862b17e7408e22
        OPTIONS
            "AW_TPL_BUILD_TESTS OFF"
            "AW_TPL_BUILD_EXAMPLES OFF"
            "AW_TPL_INSTALL OFF")
endif()

# aw::tobus (Event Bus)
# v0.5.8 is the last release that resolves aw_tpl itself. From v0.5.9 on it
# calls find_package(aw_tpl REQUIRED) and links the installed aw::aw_tpl target,
# which a FetchContent build tree cannot provide.
if(NOT TARGET aw::tobus)
    aw_fetch_dependency(
        NAME aw_tobus
        GIT_REPOSITORY https://github.com/ai-warevo/tobus.git
        GIT_TAG v0.5.8  # 53a3afaf0aa9203b2e03e80c4f5fe46eda93f8a1
        OPTIONS
            "TOBUS_BUILD_TESTS OFF"
            "TOBUS_BUILD_EXAMPLES OFF"
            "TOBUS_INSTALL OFF")
endif()

# GLFW (windowing + input)
if(NOT TARGET glfw)
    # Platform-specific GLFW options
    set(_glfw_options
        "GLFW_BUILD_DOCS OFF"
        "GLFW_BUILD_TESTS OFF"
        "GLFW_BUILD_EXAMPLES OFF"
        "GLFW_INSTALL OFF")

    if(UNIX AND NOT APPLE)
        # Linux: use X11 only (disable Wayland to avoid wayland-scanner requirement)
        list(APPEND _glfw_options "GLFW_BUILD_X11 ON" "GLFW_BUILD_WAYLAND OFF")
    endif()

    aw_fetch_dependency(
        NAME glfw
        GIT_REPOSITORY https://github.com/glfw/glfw.git
        GIT_TAG 3.4
        OPTIONS ${_glfw_options})
endif()

# Dear ImGui (docking branch)
if(NOT TARGET imgui)
    aw_fetch_dependency(
        NAME imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG v1.91.8-docking)

    add_library(imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_demo.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)

    target_include_directories(imgui SYSTEM PUBLIC
        ${imgui_SOURCE_DIR}
        ${imgui_SOURCE_DIR}/backends)

    target_link_libraries(imgui PUBLIC glfw OpenGL::GL)
    set_target_properties(imgui PROPERTIES CXX_STANDARD 23)
endif()

# ── Future Dependencies (Alpha 2+) ─────────────────────────────────────────────
# nlohmann/json (v3.11.3) - Used in Alpha 2
if(NOT TARGET nlohmann_json)
    aw_fetch_dependency(
        NAME nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.3
        OPTIONS
            "JSON_BuildTests OFF"
            "JSON_Install OFF")
endif()

# spdlog
# v1.17.0 bundles fmt 12.1.0, which compiles with Clang 22. v1.14.1 (fmt 10.2.1) stopped in
# spdlog/fmt/bundled/format-inl.h with three "call to consteval function ... is not a constant
# expression" errors (CODE-7). v1.17.0 builds with GCC 15 and with Clang 22 on libstdc++ and libc++.
if(NOT TARGET spdlog)
    aw_fetch_dependency(
        NAME spdlog
        GIT_REPOSITORY https://github.com/gabime/spdlog.git
        GIT_TAG v1.17.0  # 79524ddd08a4ec981b7fea76afd08ee05f83755d
        OPTIONS
            "SPDLOG_BUILD_TESTS OFF"
            "SPDLOG_BUILD_EXAMPLE OFF"
            "SPDLOG_BUILD_SHARED OFF"
            "SPDLOG_INSTALL OFF")
endif()

# STB (single-header image library)
if(NOT TARGET stb)
    # Fetched directly, not through aw_fetch_dependency(): stb has no tags, so the
    # pin is a commit hash, and that needs the full history to stay checkout-able
    # once upstream master moves past it.
    FetchContent_Declare(
        stb
        GIT_REPOSITORY https://github.com/nothings/stb.git
        GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)  # master @ 2026-12-11
    FetchContent_MakeAvailable(stb)

    # Create interface library for STB (header-only)
    add_library(stb INTERFACE)
    target_include_directories(stb SYSTEM INTERFACE ${stb_SOURCE_DIR})
endif()

# tinyfiledialogs (the folder dialog behind the Browse button of the batch panel,
# src/ui/folder_picker.cpp). Two C files under the zlib license and no build requirement:
# Windows and macOS open the dialog of the system itself, Linux runs a dialog program at run
# time (zenity, kdialog, matedialog, qarma, ...), so nothing is linked there and the release
# archives are unchanged. Its home is the git repository on SourceForge that its own header
# names (git clone https://git.code.sf.net/p/tinyfiledialogs/code): that repository has no
# tags, and the GitHub mirrors are five years old (native-toolkit/libtinyfiledialogs holds
# 2.9.3 of 2020), so it is fetched like stb above: pinned to a commit, with the full history,
# because a shallow clone cannot check out a commit once upstream master has moved past it.
if(NOT TARGET tinyfiledialogs)
    FetchContent_Declare(
        tinyfiledialogs
        GIT_REPOSITORY https://git.code.sf.net/p/tinyfiledialogs/code
        GIT_TAG 5a93c0931fd3d298f9e045ce1d4cd37fa1ed8b2f)  # v3.22.2 [Nov 20, 2026], master
    FetchContent_MakeAvailable(tinyfiledialogs) # no CMakeLists.txt there: this only fetches

    # The dialog is C. Compiled as it is, under a name of its own: the strict warnings of this
    # project are for its own code (like imgui above).
    enable_language(C)
    add_library(tinyfiledialogs STATIC "${tinyfiledialogs_SOURCE_DIR}/tinyfiledialogs.c")
    target_include_directories(tinyfiledialogs SYSTEM PUBLIC "${tinyfiledialogs_SOURCE_DIR}")
    if(WIN32)
        # What tinyfiledialogs.c calls on Windows: the shell folder browser, COM, the common dialogs.
        target_link_libraries(tinyfiledialogs PUBLIC ole32 shell32 comdlg32 gdi32 user32)
    endif()
endif()

# ── Catch2 (v3) - Testing framework ────────────────────────────────────────────
# The only place Catch2 is fetched: tests/CMakeLists.txt uses the target created here (CODE-22
# had a second fetch of v3.4.0 there, next to this v3.6.0).
if(SPOOFIQ_BUILD_TESTS AND NOT TARGET Catch2::Catch2WithMain)
    aw_fetch_dependency(
        NAME Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.6.0
        OPTIONS
            "CATCH_INSTALL_DOCS OFF"
            "CATCH_INSTALL_EXTRAS OFF")
endif()

# ── Modular spoofiq_core: Core Types (zero external deps) ───────────────────────
aw_add_library(TARGET spoofiq_core_types TYPE OBJECT
    SOURCES
        src/core/types.cpp
    PUBLIC_INCLUDE_DIRS include)

# ── Modular spoofiq_core: I/O Metadata Layer ──────────────────────────────────
aw_add_library(TARGET spoofiq_core_io_metadata TYPE OBJECT
    SOURCES
        src/io/metadata_io.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types)

# ── Modular spoofiq_core: I/O Image Layer ───────────────────────────────────────
aw_add_library(TARGET spoofiq_core_io_image TYPE OBJECT
    SOURCES
        src/io/image_io.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types spoofiq_core_io_metadata stb)

# ── Modular spoofiq_core: Processing - Image ──────────────────────────────────
aw_add_library(TARGET spoofiq_core_proc_image TYPE OBJECT
    SOURCES
        src/proc/image_processor.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types spoofiq_core_io_image spoofiq_core_io_metadata spoofiq_core_logging)

# ── Modular spoofiq_core: Processing - Video (stub) ──────────────────────────
aw_add_library(TARGET spoofiq_core_proc_video TYPE OBJECT
    SOURCES
        src/proc/video_processor.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types)


# ── Modular spoofiq_core: Batch Orchestrator ──────────────────────────────────────
aw_add_library(TARGET spoofiq_core_batch_orchestrator TYPE OBJECT
    SOURCES
        src/proc/batch_orchestrator.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types spoofiq_core_proc_image spoofiq_core_proc_video spoofiq_core_logging spoofiq_core_config)

# ── Modular spoofiq_core: Async Batch Processor (aw::tpl + aw::tobus integration) ──
aw_add_library(TARGET spoofiq_core_async_batch_processor TYPE OBJECT
    SOURCES
        src/proc/async_batch_processor.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types spoofiq_core_batch_orchestrator spoofiq_core_logging aw::tpl aw::tobus)

# ── Modular spoofiq_core: Task Executor (aw::tpl lifecycle management) ──────────────
aw_add_library(TARGET spoofiq_core_task_executor TYPE OBJECT
    SOURCES
        src/proc/task_executor.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types spoofiq_core_logging aw::tpl)

# ── Modular spoofiq_core: I18n (the locales of locales/*.json, embedded) ──────
# cmake/embed_locales.cmake turns every locales/<code>.json into ASCII-escaped string
# literals (one byte, one \xNN), so the translation unit compiles to the same bytes with
# every compiler and MSVC needs no BOM or /utf-8 for it. The generated file is a source of
# the object library, so it is regenerated before anything compiles it.
file(GLOB SPOOFIQ_LOCALE_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/locales/*.json")
list(SORT SPOOFIQ_LOCALE_FILES)
set(SPOOFIQ_EMBEDDED_LOCALES_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_locales.cpp")
add_custom_command(
    OUTPUT "${SPOOFIQ_EMBEDDED_LOCALES_CPP}"
    COMMAND ${CMAKE_COMMAND}
        "-DLOCALE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/locales"
        "-DOUTPUT_FILE=${SPOOFIQ_EMBEDDED_LOCALES_CPP}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_locales.cmake"
    DEPENDS ${SPOOFIQ_LOCALE_FILES} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_locales.cmake"
    COMMENT "Embedding the locale files"
    VERBATIM)

aw_add_library(TARGET spoofiq_core_i18n TYPE OBJECT
    SOURCES
        src/core/i18n.cpp
        "${SPOOFIQ_EMBEDDED_LOCALES_CPP}"
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types nlohmann_json::nlohmann_json)

# ── Modular spoofiq_core: Config Manager (Alpha 2) ───────────────────────────
aw_add_library(TARGET spoofiq_core_config TYPE OBJECT
    SOURCES
        src/config/config_manager.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types spoofiq_core_i18n nlohmann_json::nlohmann_json)

# ── Modular spoofiq_core: CLI Parser and Runner ──────────────────────────────
aw_add_library(TARGET spoofiq_core_cli TYPE OBJECT
    SOURCES
        src/cli/cli_parser.cpp
        src/cli/cli_runner.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types spoofiq_core_config spoofiq_core_batch_orchestrator spoofiq_core_logging nlohmann_json::nlohmann_json)

# Pass version from VERSION file as compile definition
target_compile_definitions(spoofiq_core_cli PRIVATE
    APP_VERSION="${PROJECT_VERSION}")

# ── Modular spoofiq_core: Logging (Beta 1) ───────────────────────────────────
aw_add_library(TARGET spoofiq_core_logging TYPE OBJECT
    SOURCES
        src/logging/logger.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types spdlog::spdlog imgui)

# ── Modular spoofiq_core: Event Bus Manager (Beta 3) ──────────────────────────
aw_add_library(TARGET spoofiq_core_event_bus TYPE OBJECT
    SOURCES
        src/event_bus/event_bus_manager.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types aw::tobus)

# ── Modular spoofiq_core: Canvas (Overlay drawing state) ────────────────────────
aw_add_library(TARGET spoofiq_core_state TYPE OBJECT
    SOURCES
        src/core/overlay_canvas.cpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS spoofiq_core_types)

# ── Aggregate: spoofiq_core (static lib) ───────────────────────────────────────
aw_add_library(TARGET spoofiq_core TYPE STATIC ALIAS aw::spoofiq::core
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS
        spoofiq_core_types
        spoofiq_core_io_metadata
        spoofiq_core_io_image
        spoofiq_core_proc_image
        spoofiq_core_proc_video
        spoofiq_core_batch_orchestrator
        spoofiq_core_async_batch_processor
        spoofiq_core_task_executor
        spoofiq_core_config
        spoofiq_core_i18n
        spoofiq_core_cli
        spoofiq_core_logging
        spoofiq_core_event_bus
        spoofiq_core_state
        aw::tpl aw::tobus Threads::Threads stb)

# ── The bundled fonts (assets/fonts/*.otf, embedded) ──────────────────────────────
# The interface draws Japanese, Korean, Simplified Chinese and Russian from subsets of Noto
# Sans CJK that are compiled into the executable (assets/fonts/README.md; the owner's
# decision on I18N-6), so no font has to be on the machine and the archives carry none.
# cmake/embed_fonts.cmake turns each into a source with its bytes and its code points, as
# cmake/embed_locales.cmake does with the locales: a source of this object library, so it is
# regenerated before anything compiles it when a font changes. An asset with its license
# (OFL 1.1), not code, which is what the rule against vendored code is about.
set(SPOOFIQ_EMBEDDED_FONT_IDENTS LatnCyrl Jpan Kore Hans)
set(SPOOFIQ_EMBEDDED_FONT_SCRIPTS latn-cyrl jpan kore hans)
set(SPOOFIQ_EMBEDDED_FONT_CPP "")
foreach(index RANGE 3)
    list(GET SPOOFIQ_EMBEDDED_FONT_IDENTS ${index} spoofiq_font_ident)
    list(GET SPOOFIQ_EMBEDDED_FONT_SCRIPTS ${index} spoofiq_font_script)
    set(spoofiq_font_file "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/spoofiq-ui-${spoofiq_font_script}.otf")
    set(spoofiq_ranges_file "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/spoofiq-ui-${spoofiq_font_script}.ranges")
    set(spoofiq_font_cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_font_${spoofiq_font_script}.cpp")
    add_custom_command(
        OUTPUT "${spoofiq_font_cpp}"
        COMMAND ${CMAKE_COMMAND}
            "-DFONT_FILE=${spoofiq_font_file}"
            "-DRANGES_FILE=${spoofiq_ranges_file}"
            "-DOUTPUT_FILE=${spoofiq_font_cpp}"
            "-DIDENT=${spoofiq_font_ident}"
            "-DSCRIPT=${spoofiq_font_script}"
            "-DFILE_NAME=spoofiq-ui-${spoofiq_font_script}.otf"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.cmake"
        DEPENDS "${spoofiq_font_file}" "${spoofiq_ranges_file}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.cmake"
        COMMENT "Embedding spoofiq-ui-${spoofiq_font_script}.otf"
        VERBATIM)
    list(APPEND SPOOFIQ_EMBEDDED_FONT_CPP "${spoofiq_font_cpp}")
endforeach()

aw_add_library(TARGET spoofiq_ui_fonts TYPE OBJECT
    SOURCES
        ${SPOOFIQ_EMBEDDED_FONT_CPP}
    PUBLIC_INCLUDE_DIRS include)

# ── Target 2: spoofiq_ui (static lib, ImGui + spoofiq_core) ──────────────────────
aw_add_library(TARGET spoofiq_ui TYPE STATIC ALIAS aw::spoofiq::ui
    SOURCES
        src/ui/ui.cpp
        src/ui/appearance.cpp
        src/ui/error_dialog.cpp
        src/ui/folder_picker.cpp
        src/ui/dropped_input.cpp
        src/ui/font_manager.cpp
        src/ui/panels/batch_spoofer_panel.cpp
        src/ui/panels/presets_panel.cpp
        src/ui/panels/console_panel.cpp
        src/ui/panels/appearance_panel.cpp
    HEADERS
        include/aw/spoofiq/ui/ui.hpp
        include/aw/spoofiq/ui/appearance.hpp
        include/aw/spoofiq/ui/font_manager.hpp
        include/aw/spoofiq/ui/labels.hpp
        include/aw/spoofiq/ui/widgets.hpp
        include/aw/spoofiq/ui/folder_picker.hpp
        include/aw/spoofiq/ui/dropped_input.hpp
        include/aw/spoofiq/ui/detail/embedded_fonts.hpp
    PUBLIC_INCLUDE_DIRS include
    PUBLIC_LINKS aw::spoofiq::core imgui spoofiq_ui_fonts)

# The folder dialog of the Browse button. Only src/ui/folder_picker.cpp includes it: the panel
# knows the FolderPicker interface and nothing of the library.
target_link_libraries(spoofiq_ui PRIVATE tinyfiledialogs)

# Pass version from VERSION file as compile definition
target_compile_definitions(spoofiq_ui PRIVATE
    APP_VERSION="${PROJECT_VERSION}")

# ── Target 3: spoofiq_app (executable, GLFW + OpenGL host) ──────────────────────
if(SPOOFIQ_BUILD_APP)
    # Windows version resource and icon (Windows only)
    if(WIN32)
        include(Windows/WinVersion)
        aw_win_version(
            OUTVAR SPOOFIQ_WIN_RESOURCES
            NAME "Spoofiq"
            VERSION_MAJOR ${PROJECT_VERSION_MAJOR}
            VERSION_MINOR ${PROJECT_VERSION_MINOR}
            VERSION_PATCH ${PROJECT_VERSION_PATCH}
            COMPANY_NAME "AI-Warevo"
            COMPANY_COPYRIGHT "Copyright 2026 AI-Warevo"
            FILE_DESCRIPTION "Media metadata spoofing tool"
            COMMENTS "Spoofiq v${PROJECT_VERSION}"
            ORIGINAL_FILENAME "spoofiq.exe"
            INTERNAL_NAME "spoofiq"
            ICON "${CMAKE_SOURCE_DIR}/product.ico"
        )
    endif()

    aw_add_executable(TARGET spoofiq_app
        SOURCES src/main.cpp ${SPOOFIQ_WIN_RESOURCES}
        LINK_LIBRARIES aw::spoofiq::ui glfw OpenGL::GL)

    # Pass version from VERSION file as compile definition
    target_compile_definitions(spoofiq_app PRIVATE
        APP_VERSION="${PROJECT_VERSION}")

    # `make dist` installs it into build/dist/<preset>/, the directory the release workflow uploads.
    install(TARGETS spoofiq_app RUNTIME DESTINATION .)

    if(WIN32)
        if(MSVC)
            target_link_options(spoofiq_app PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
            # Link dwmapi for DWM title bar theming
            target_link_libraries(spoofiq_app PRIVATE dwmapi)
        elseif(MINGW)
            target_link_options(spoofiq_app PRIVATE -mwindows)
            target_link_libraries(spoofiq_app PRIVATE dwmapi)
        endif()
    endif()

    # Windows code signing is opt-in: the signing step fails the build when the certificate is not
    # in the certificate store, and no build has one unless it was imported on purpose (CI: the
    # reusable build workflow imports it from secrets when enable_code_signing is true). Off, the
    # executable is built unsigned.
    # Certificate setup: see template_cpp/tools/create_cert.ps1
    option(SPOOFIQ_CODE_SIGNING
        "Sign spoofiq_app.exe after the build with the certificate SPOOFIQ_CODE_SIGN_CERTIFICATE (Windows)" OFF)
    set(SPOOFIQ_CODE_SIGN_CERTIFICATE "AI-Warevo Code Signing" CACHE STRING
        "Subject CN of the certificate used when SPOOFIQ_CODE_SIGNING is ON")
    if(WIN32 AND SPOOFIQ_CODE_SIGNING)
        include(Windows/CodeSign)
        aw_code_sign_target(
            TARGET spoofiq_app
            CERT_NAME "${SPOOFIQ_CODE_SIGN_CERTIFICATE}"
        )
    endif()
endif()

# ── Target 4: spoofiq_overlay (shared lib, embeddable) ──────────────────────────
if(SPOOFIQ_BUILD_OVERLAY)
    set(_overlay_sources src/overlay/overlay_common.cpp)
    if(WIN32)
        list(APPEND _overlay_sources src/overlay/overlay_win32.cpp)
    else()
        list(APPEND _overlay_sources src/overlay/overlay_posix.cpp)
    endif()

    aw_add_library(TARGET spoofiq_overlay TYPE SHARED ALIAS aw::spoofiq::overlay
        SOURCES ${_overlay_sources}
        PUBLIC_INCLUDE_DIRS include
        PUBLIC_LINKS aw::spoofiq::ui)

    set_target_properties(spoofiq_overlay PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR})
endif()

# ── Warnings as errors ───────────────────────────────────────────────────────────
# One place for every target of this project that compiles sources: the OBJECT libraries
# (that is where the core sources are), spoofiq_ui, spoofiq_app and spoofiq_overlay. The
# flags used to go to spoofiq_core alone, a static library without sources, where they
# checked nothing (CODE-19). Taken from the directory's target list, so a target added
# later is covered without remembering an argument. Left out on purpose: third-party code
# compiled here (imgui), which keeps its own flags. spoofiq_tests follows in
# tests/CMakeLists.txt, where the option is still in scope.
if(SPOOFIQ_WARNINGS_AS_ERRORS)
    get_property(spoofiq_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(spoofiq_target IN LISTS spoofiq_targets)
        get_target_property(spoofiq_target_type ${spoofiq_target} TYPE)
        if(spoofiq_target MATCHES "^spoofiq_" AND NOT spoofiq_target_type STREQUAL "INTERFACE_LIBRARY")
            aw_configure_compiler(TARGET ${spoofiq_target} STRICT_WARNINGS)
        endif()
    endforeach()
endif()

# ── Character set of the sources (MSVC) ───────────────────────────────────────
# MSVC reads a source file in the code page of the machine unless told otherwise, and on a
# machine whose code page is not UTF-8 a non-ASCII byte becomes another character or warning
# C4819, an error under /WX. Every source here is UTF-8, so the targets of this project read
# and write UTF-8: a path or a text that ends up in a C++ file is the bytes its author wrote.
# Same targets as the warnings above, and for the same reason the third-party code compiled
# here keeps its own flags. The embedded locales are ASCII-escaped (cmake/embed_locales.cmake)
# and would need nothing on their own. spoofiq_tests follows in tests/CMakeLists.txt.
if(MSVC)
    get_property(spoofiq_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(spoofiq_target IN LISTS spoofiq_targets)
        get_target_property(spoofiq_target_type ${spoofiq_target} TYPE)
        if(spoofiq_target MATCHES "^spoofiq_" AND NOT spoofiq_target_type STREQUAL "INTERFACE_LIBRARY")
            target_compile_options(${spoofiq_target} PRIVATE /utf-8)
        endif()
    endforeach()
endif()

# ── Tests (Catch2 v3) ──────────────────────────────────────────────────────────
aw_setup_tests(OPTION SPOOFIQ_BUILD_TESTS DIRECTORY tests)

# ── Static C++ runtime (the distributed Linux binaries) ────────────────────────
# The Linux release archives are built on an ubuntu-22.04 baseline (.github/docker/
# Dockerfile.release-linux-22.04) so that they start on every distribution of that generation
# or newer, and the libstdc++ of a current compiler is not found on any of them: with this on,
# the executables carry libstdc++ and libgcc with them and need glibc only. glibc stays dynamic
# (a statically linked glibc is not supported), and so do libGL and the X11 libraries, which
# belong to the driver and the display server. spoofiq_tests is included on purpose: the release
# workflow runs the tests in plain ubuntu:22.04 and ubuntu:24.04 containers, which have no
# libstdc++ of the build's generation. GCC and Clang on Linux; OFF, the option does nothing.
option(SPOOFIQ_STATIC_CXX_RUNTIME
    "Link libstdc++ and libgcc statically into spoofiq_app and spoofiq_tests (GCC and Clang on Linux)" OFF)
if(SPOOFIQ_STATIC_CXX_RUNTIME)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
        message(FATAL_ERROR "SPOOFIQ_STATIC_CXX_RUNTIME is for GCC and Clang on Linux; this is "
            "${CMAKE_SYSTEM_NAME} with ${CMAKE_CXX_COMPILER_ID}")
    endif()
    foreach(spoofiq_exe IN ITEMS spoofiq_app spoofiq_tests)
        if(TARGET ${spoofiq_exe})
            target_link_options(${spoofiq_exe} PRIVATE -static-libstdc++ -static-libgcc)
        endif()
    endforeach()
endif()
