#include "gl_loader.hpp"
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <filesystem>
#include <vector>

#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <windows.h>
#include <dwmapi.h>
#include <fcntl.h>
#include <io.h>
#include <cstdio>
#pragma comment(lib, "dwmapi.lib")
#endif

/* CLI mode */
#include <aw/spoofiq/cli/cli_parser.hpp>
#include <aw/spoofiq/cli/cli_runner.hpp>

/* Panel implementations */
#include <aw/spoofiq/ui/ui.hpp>
#include <aw/spoofiq/ui/app_context.hpp>
#include <aw/spoofiq/ui/appearance.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/ui/panels/batch_spoofer_panel.hpp>
#include <aw/spoofiq/ui/panels/presets_panel.hpp>
#include <aw/spoofiq/ui/panels/console_panel.hpp>
#include <aw/spoofiq/ui/panels/appearance_panel.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/event_bus/event_bus_manager.hpp>
#include <aw/spoofiq/core/events.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/proc/task_executor.hpp>

namespace {
void glfw_error_callback(int error, const char* description) {
    std::cerr << "GLFW Error " << error << ": " << description << "\n";
}

#ifdef _WIN32
/* The executable is linked with /SUBSYSTEM:WINDOWS. Started from cmd.exe or
       PowerShell it has no standard streams there, so --cli would print nothing.
       Attach to the console of the parent process and point stdout and stderr at
       it before anything is printed. */
void attach_parent_console() {
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        return; // no parent console (started from Explorer): nothing to print to
    }
    const HANDLE console = CreateFileW(L"CONOUT$", GENERIC_WRITE | GENERIC_READ, FILE_SHARE_WRITE | FILE_SHARE_READ,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (console == INVALID_HANDLE_VALUE) {
        return;
    }

    /* The C runtime writes stdout and stderr through descriptors 1 and 2: give them the
           console. std::cout and std::cerr follow, they are synced with the C streams. */
    const int descriptor = _open_osfhandle(reinterpret_cast<intptr_t>(console), _O_TEXT);
    if (descriptor == -1) {
        CloseHandle(console);
        return;
    }
    SetStdHandle(STD_OUTPUT_HANDLE, console);
    SetStdHandle(STD_ERROR_HANDLE, console);
    _dup2(descriptor, _fileno(stdout));
    _dup2(descriptor, _fileno(stderr));
    _close(descriptor);
    clearerr(stdout);
    clearerr(stderr);
    std::cout.clear();
    std::cerr.clear();
}
#endif

void set_window_icon(GLFWwindow* window) {
#ifdef _WIN32
    /* On Windows, retrieve the application icon from the executable
           and assign it to the window for title bar and taskbar display. */
    HWND hwnd = glfwGetWin32Window(window);
    if (hwnd) {
        HICON icon = LoadIconW(GetModuleHandleW(nullptr), L"IDI_ICON1");
        if (icon) {
            SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
        }
    }
#else
    /* On other platforms, icon handling is platform-specific or not critical.
           GLFW will use platform defaults. */
    (void)window;
#endif
}

void update_titlebar_theme(GLFWwindow* window, const std::string& theme_name) {
#ifdef _WIN32
    HWND hwnd = glfwGetWin32Window(window);
    if (!hwnd) return;

    /* Determine if theme is dark mode */
    BOOL dark_mode = (theme_name != "Light");

    /* The size parameters are DWORDs and sizeof is a size_t: without the cast /W4 reports
           the narrowing, which is an error now that warnings are (CODE-19). */
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark_mode, static_cast<DWORD>(sizeof(dark_mode)));

    /* Set caption color based on theme */
    COLORREF caption_color;
    if (theme_name == "Dark") {
        caption_color = RGB(0x0A, 0x0D, 0x12); // #0A0D12
    } else if (theme_name == "Midnight") {
        caption_color = RGB(0x05, 0x07, 0x0C); // #05070C
    } else {                                   /* Light */
        caption_color = RGB(0xFF, 0xFF, 0xFF); // #FFFFFF
    }

    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &caption_color, static_cast<DWORD>(sizeof(caption_color)));
#else
    (void)window;
    (void)theme_name;
#endif
}

/* Drag-and-drop onto the window. GLFW runs drop_callback on the main thread, inside
   glfwPollEvents(), so the paths never cross a thread and need no lock; but not always
   between two frames: the folder dialog of the Browse button keeps a nested message loop
   running in the middle of render() on Windows, and a drop that arrives there must not touch
   a panel while it is being drawn. So the callback only copies the paths into UiRoot, which
   hands them to the Batch Spoofer panel at the start of its next frame.
   The GLFW backend of ImGui 1.91.8 sets no drop callback; whatever was set before is chained. */
GLFWdropfun previous_drop_callback = nullptr;

void drop_callback(GLFWwindow* window, int count, const char** paths) {
    if (previous_drop_callback != nullptr) {
        previous_drop_callback(window, count, paths);
    }
    auto* root = static_cast<aw::spoofiq::UiRoot*>(glfwGetWindowUserPointer(window));
    if (root != nullptr && count > 0) {
        root->queue_dropped_paths(paths, static_cast<std::size_t>(count));
    }
}

void setup_imgui_style(bool dark_mode) {
    if (dark_mode) {
        ImGui::StyleColorsDark();
    } else {
        ImGui::StyleColorsLight();
    }

    /* Apply design_sense: dark tonal palette with rounded geometry */
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.FrameRounding = 999.0f; // Pill-shaped buttons
    style.ScrollbarRounding = 999.0f;
    style.GrabRounding = 999.0f;
    style.TabRounding = 4.0f;

    if (dark_mode) {
        ImVec4* colors = style.Colors;
        colors[ImGuiCol_WindowBg] = ImVec4(0.04f, 0.05f, 0.07f, 1.00f);       // #0A0D12
        colors[ImGuiCol_ChildBg] = ImVec4(0.06f, 0.08f, 0.11f, 1.00f);        // #0F131C
        colors[ImGuiCol_FrameBg] = ImVec4(0.09f, 0.11f, 0.17f, 1.00f);        // #161D2B
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.16f, 0.21f, 1.00f); // #1E2636
        colors[ImGuiCol_FrameBgActive] = ImVec4(0.22f, 0.74f, 0.97f, 0.30f);  // Accent #38BDF8
        colors[ImGuiCol_TitleBg] = ImVec4(0.02f, 0.03f, 0.05f, 1.00f);        // #05070C
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.04f, 0.05f, 0.07f, 1.00f);  // #0A0D12
        colors[ImGuiCol_Button] = ImVec4(0.22f, 0.74f, 0.97f, 0.40f);         // Accent
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.74f, 0.97f, 0.60f);
        colors[ImGuiCol_ButtonActive] = ImVec4(0.22f, 0.74f, 0.97f, 0.80f);
        colors[ImGuiCol_Header] = ImVec4(0.22f, 0.74f, 0.97f, 0.30f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.22f, 0.74f, 0.97f, 0.50f);
        colors[ImGuiCol_HeaderActive] = ImVec4(0.22f, 0.74f, 0.97f, 0.70f);
    }
}

} // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    /* Before the first line of output: --cli, --help and --version all print to
       the console of whoever started us, and this executable has none of its own. */
    if (argc > 1) {
        attach_parent_console();
    }
#endif

    // Check for --help first
    if (aw::spoofiq::cli::is_help_requested(argc, argv)) {
        aw::spoofiq::cli::print_help(argv[0]);
        return 0;
    }

    // Check for --version
    if (aw::spoofiq::cli::is_version_requested(argc, argv)) {
        aw::spoofiq::cli::print_version();
        return 0;
    }

    // Initialize logger early for both CLI and GUI modes
    aw::spoofiq::Logger::init();

    /* Check for CLI mode: from parsing to the exit code, it all lives in cli::run_cli_main */
    if (aw::spoofiq::cli::is_cli_mode(argc, argv)) {
        return aw::spoofiq::cli::run_cli_main(argc, argv);
    }

    /* Initialize GLFW */
    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit()) {
        std::cerr << "Failed to initialize GLFW\n";
        return EXIT_FAILURE;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    GLFWwindow* window = glfwCreateWindow(1280, 720, "spoofiq " APP_VERSION, nullptr, nullptr);
    if (!window) {
        std::cerr << "Failed to create GLFW window\n";
        glfwTerminate();
        return EXIT_FAILURE;
    }

    set_window_icon(window);

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    /* Setup Dear ImGui context */
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

    /* Setup Platform/Renderer backends */
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    /* Initialize event bus */
    aw::spoofiq::EventBusManager::init();

    /* Initialize task executor */
    aw::spoofiq::proc::TaskExecutor::init();

    /* Load application settings: one object, shared by every panel */
    aw::spoofiq::ui::AppContext app_context;

    /* The interface starts in the saved language: the font atlas is built for that language
       alone (Cyrillic or CJK glyphs are loaded only where they are needed) and its
       translations are switched on with it, before any panel draws. */
    auto& font_manager = aw::spoofiq::ui::FontManager::instance();
    font_manager.set_texture_reset_callback([] { ImGui_ImplOpenGL3_DestroyFontsTexture(); });
    if (!font_manager.initialize(app_context.settings().language)) {
        std::cerr << "Warning: the font atlas of the interface could not be built\n";
    }

    const std::string theme_name = app_context.settings().theme;
    bool dark_mode = true; // Default to dark
    if (theme_name == "Light") {
        dark_mode = false;
    }

    /* Application registry */
    aw::spoofiq ::PanelRegistry registry;

    /* Register panels */
    registry.register_panel(std::make_shared<aw::spoofiq::ui::BatchSpooferPanel>(app_context));
    registry.register_panel(std::make_shared<aw::spoofiq::ui::PresetsPanel>(app_context));
    registry.register_panel(std::make_shared<aw::spoofiq::ui::ConsolePanel>());
    registry.register_panel(std::make_shared<aw::spoofiq::ui::AppearancePanel>(app_context));

    /* UI root */
    aw::spoofiq ::UiRoot ui_root(registry);

    /* The window gives what is dropped onto it to the root of the interface (drop_callback above) */
    glfwSetWindowUserPointer(window, &ui_root);
    previous_drop_callback = glfwSetDropCallback(window, drop_callback);

    /* Setup initial style with the saved theme, accent color and UI scale (CODE-24) */
    setup_imgui_style(dark_mode);
    aw::spoofiq::ui::apply_saved_appearance(app_context.settings());
    update_titlebar_theme(window, theme_name);

    /* Subscribe to theme change events for title bar updates */
    auto event_bus = aw::spoofiq::EventBusManager::get();
    [[maybe_unused]] auto subscription = event_bus->subscribe<aw::spoofiq::core::ThemeChangeEvent>(
        [window](const aw::spoofiq::core::ThemeChangeEvent& event) -> aw::tpl::threading::tasks::Task<void> {
            update_titlebar_theme(window, event.theme_name);
            co_return;
        });

#ifndef NDEBUG
    bool show_style_editor = false;
#endif

    /* Main loop */
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        /* Handle ESC quit */
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }

#ifndef NDEBUG
        // F12 toggles style editor in debug builds only
        if (ImGui::IsKeyPressed(ImGuiKey_F12)) {
            show_style_editor = !show_style_editor;
        }
#endif

        /* A language chosen in the Appearance tab is applied here, between two frames: the
           atlas is rebuilt and the translations are switched together, so no frame shows
           the new words in the old glyphs. */
        const std::string previous_language = aw::spoofiq::core::I18n::instance().language();
        if (font_manager.apply_pending()) {
            const std::string language = aw::spoofiq::core::I18n::instance().language();
            if (language != previous_language) {
                event_bus->publish(aw::spoofiq::core::LanguageChangeEvent{language});
            }
        }

        /* Start ImGui frame */
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        /* Always render UI (no toggle) */
        ui_root.render();

#ifndef NDEBUG
        // Developer-only: show ImGui style editor when toggled
        if (show_style_editor) {
            ImGui::Begin("Debug: Style Editor", &show_style_editor);
            ImGui::ShowStyleEditor();
            ImGui::End();
        }
#endif

        /* Rendering */
        ImGui::Render();
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.02f, 0.03f, 0.05f, 1.00f); // #05070C
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    /* Graceful shutdown: a running batch stops after its current file; wait for it (5s timeout) */
    if (!aw::spoofiq::proc::TaskExecutor::shutdown(std::chrono::milliseconds(5000))) {
        std::cerr << "Warning: a background task did not finish within 5 seconds\n";
    }

    /* Cleanup */
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    glfwDestroyWindow(window);
    glfwTerminate();

    return EXIT_SUCCESS;
}
