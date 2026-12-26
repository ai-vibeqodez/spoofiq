#include <aw/spoofiq/ui/appearance.hpp>

#include <aw/spoofiq/config/config_manager.hpp>

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace aw::spoofiq::ui {

namespace {

/* ImGui's palette of the theme, with what sets it apart from the others. "Dark" is the
   default theme: a name that is none of the three (a hand-edited config) gets it. */
void apply_base_colors(ImGuiStyle& style, const std::string& theme_name) {
    ImVec4* colors = style.Colors;
    if (theme_name == "Light") {
        ImGui::StyleColorsLight();
    } else if (theme_name == "Midnight") {
        ImGui::StyleColorsDark();
        colors[ImGuiCol_WindowBg] = ImVec4(0.02f, 0.02f, 0.04f, 1.00f);
        colors[ImGuiCol_ChildBg] = ImVec4(0.03f, 0.03f, 0.06f, 1.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.05f, 0.05f, 0.10f, 1.00f);
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.08f, 0.08f, 0.15f, 1.00f);
        colors[ImGuiCol_TitleBg] = ImVec4(0.01f, 0.01f, 0.02f, 1.00f);
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.02f, 0.02f, 0.04f, 1.00f);
    } else {
        ImGui::StyleColorsDark();
        colors[ImGuiCol_WindowBg] = ImVec4(0.04f, 0.05f, 0.07f, 1.00f);       // #0A0D12
        colors[ImGuiCol_ChildBg] = ImVec4(0.06f, 0.08f, 0.11f, 1.00f);        // #0F131C
        colors[ImGuiCol_FrameBg] = ImVec4(0.09f, 0.11f, 0.17f, 1.00f);        // #161D2B
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.16f, 0.21f, 1.00f); // #1E2636
        colors[ImGuiCol_TitleBg] = ImVec4(0.02f, 0.03f, 0.05f, 1.00f);        // #05070C
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.04f, 0.05f, 0.07f, 1.00f);  // #0A0D12
    }
}

} // namespace

void apply_theme(const AppSettings& settings, const std::string& theme_name) {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.FrameRounding = 999.0f; // Pill-shaped buttons
    style.ScrollbarRounding = 999.0f;
    style.GrabRounding = 999.0f;
    style.TabRounding = 4.0f;

    apply_base_colors(style, theme_name);
    apply_accent_color(settings);
}

void apply_accent_color(const AppSettings& settings) {
    ImVec4* colors = ImGui::GetStyle().Colors;
    const ImVec4 accent(settings.accent_color[0], settings.accent_color[1], settings.accent_color[2], 1.0f);

    colors[ImGuiCol_Button] = ImVec4(accent.x, accent.y, accent.z, 0.40f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(accent.x, accent.y, accent.z, 0.60f);
    colors[ImGuiCol_ButtonActive] = ImVec4(accent.x, accent.y, accent.z, 0.80f);
    colors[ImGuiCol_Header] = ImVec4(accent.x, accent.y, accent.z, 0.30f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(accent.x, accent.y, accent.z, 0.50f);
    colors[ImGuiCol_HeaderActive] = ImVec4(accent.x, accent.y, accent.z, 0.70f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(accent.x, accent.y, accent.z, 0.30f);
}

void apply_ui_scale(const AppSettings& settings) {
    float scale = settings.ui_scale;
    if (!std::isfinite(scale)) {
        scale = 1.0f;
    }
    ImGui::GetIO().FontGlobalScale = std::clamp(scale, min_ui_scale, max_ui_scale);
}

void apply_saved_appearance(const AppSettings& settings) {
    apply_theme(settings, settings.theme);
    apply_ui_scale(settings);
}

} // namespace aw::spoofiq::ui
