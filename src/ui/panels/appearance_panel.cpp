#include <aw/spoofiq/ui/panels/appearance_panel.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/ui/widgets.hpp>
#include <imgui.h>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/event_bus/event_bus_manager.hpp>
#include <aw/spoofiq/core/events.hpp>
#include <array>
#include <format>

namespace aw::spoofiq::ui {

AppearancePanel::AppearancePanel() {
    auto result = ConfigManager::load();
    if (result.has_value()) {
        settings_ = result.value();
    }
}

void AppearancePanel::apply_theme(const std::string& theme_name) {
    ImGuiStyle& style = ImGui::GetStyle();
    
    style.WindowRounding = 8.0f;
    style.FrameRounding = 999.0f;  // Pill-shaped buttons
    style.ScrollbarRounding = 999.0f;
    style.GrabRounding = 999.0f;
    style.TabRounding = 4.0f;
    
    ImVec4* colors = style.Colors;
    
    if (theme_name == "Dark") {
        ImGui::StyleColorsDark();
        colors[ImGuiCol_WindowBg] = ImVec4(0.04f, 0.05f, 0.07f, 1.00f);       // #0A0D12
        colors[ImGuiCol_ChildBg] = ImVec4(0.06f, 0.08f, 0.11f, 1.00f);        // #0F131C
        colors[ImGuiCol_FrameBg] = ImVec4(0.09f, 0.11f, 0.17f, 1.00f);        // #161D2B
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.16f, 0.21f, 1.00f); // #1E2636
        colors[ImGuiCol_TitleBg] = ImVec4(0.02f, 0.03f, 0.05f, 1.00f);        // #05070C
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.04f, 0.05f, 0.07f, 1.00f);  // #0A0D12
    } else if (theme_name == "Light") {
        ImGui::StyleColorsLight();
    } else if (theme_name == "Midnight") {
        ImGui::StyleColorsDark();
        colors[ImGuiCol_WindowBg] = ImVec4(0.02f, 0.02f, 0.04f, 1.00f);       // Very dark blue
        colors[ImGuiCol_ChildBg] = ImVec4(0.03f, 0.03f, 0.06f, 1.00f);
        colors[ImGuiCol_FrameBg] = ImVec4(0.05f, 0.05f, 0.10f, 1.00f);
        colors[ImGuiCol_FrameBgHovered] = ImVec4(0.08f, 0.08f, 0.15f, 1.00f);
        colors[ImGuiCol_TitleBg] = ImVec4(0.01f, 0.01f, 0.02f, 1.00f);
        colors[ImGuiCol_TitleBgActive] = ImVec4(0.02f, 0.02f, 0.04f, 1.00f);
    }
    
    ImVec4 accent(settings_.accent_color[0], settings_.accent_color[1], settings_.accent_color[2], 1.0f);
    colors[ImGuiCol_Button] = ImVec4(accent.x, accent.y, accent.z, 0.40f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(accent.x, accent.y, accent.z, 0.60f);
    colors[ImGuiCol_ButtonActive] = ImVec4(accent.x, accent.y, accent.z, 0.80f);
    colors[ImGuiCol_Header] = ImVec4(accent.x, accent.y, accent.z, 0.30f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(accent.x, accent.y, accent.z, 0.50f);
    colors[ImGuiCol_HeaderActive] = ImVec4(accent.x, accent.y, accent.z, 0.70f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(accent.x, accent.y, accent.z, 0.30f);

    /* Publish theme change event for subscribers (e.g., title bar updater on Windows) */
    if (auto event_bus = EventBusManager::get()) {
        event_bus->publish(aw::spoofiq::core::ThemeChangeEvent{theme_name});
    }
}

void AppearancePanel::apply_accent_color() {
    ImGuiStyle& style = ImGui::GetStyle();
    ImVec4* colors = style.Colors;
    ImVec4 accent(settings_.accent_color[0], settings_.accent_color[1], settings_.accent_color[2], 1.0f);
    
    colors[ImGuiCol_Button] = ImVec4(accent.x, accent.y, accent.z, 0.40f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(accent.x, accent.y, accent.z, 0.60f);
    colors[ImGuiCol_ButtonActive] = ImVec4(accent.x, accent.y, accent.z, 0.80f);
    colors[ImGuiCol_Header] = ImVec4(accent.x, accent.y, accent.z, 0.30f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(accent.x, accent.y, accent.z, 0.50f);
    colors[ImGuiCol_HeaderActive] = ImVec4(accent.x, accent.y, accent.z, 0.70f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(accent.x, accent.y, accent.z, 0.30f);
}

void AppearancePanel::apply_ui_scale() {
    ImGuiIO& io = ImGui::GetIO();
    io.FontGlobalScale = settings_.ui_scale;
}

void AppearancePanel::save_settings() {
    auto result = ConfigManager::save(settings_);
    if (!result.has_value()) {
        Logger::error("Failed to save appearance settings: {}", result.error());
    }
}

void AppearancePanel::render() {
    using core::I18n;
    using core::tr;

    ImGui::TextWrapped("%s", tr("appearance.title").c_str());
    ImGui::Separator();

    const std::array<const char*, 3> theme_values = {"Dark", "Light", "Midnight"};
    const std::array<std::string, 3> theme_labels = {tr("appearance.theme_dark"), tr("appearance.theme_light"),
                                                     tr("appearance.theme_midnight")};
    const std::array<const char*, 3> theme_label_ptrs = {theme_labels[0].c_str(), theme_labels[1].c_str(),
                                                         theme_labels[2].c_str()};
    int theme_idx = 0;

    for (int i = 0; i < 3; ++i) {
        if (settings_.theme == theme_values[i]) {
            theme_idx = i;
            break;
        }
    }

    wrapped_label(tr("appearance.theme"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##appearance_theme", &theme_idx, theme_label_ptrs.data(), 3)) {
        settings_.theme = theme_values[theme_idx];
        apply_theme(settings_.theme);
        save_settings();
    }

    ImGui::Spacing();

    /* Language selector */
    const auto languages = I18n::supported_languages();
    const std::string current_language = I18n::instance().language();
    std::string current_label = current_language;
    for (const auto& info : languages) {
        if (info.code == current_language) {
            // ASCII/English labels render with the base font even when the
            // active language does not load that locale's native script.
            current_label = info.ascii_label();
            break;
        }
    }

    std::string selected_language;
    wrapped_label(tr("appearance.language"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##appearance_language", current_label.c_str())) {
        for (const auto& info : languages) {
            const bool selected = (info.code == current_language);
            const std::string label = info.ascii_label();
            if (ImGui::Selectable(label.c_str(), selected)) {
                if (!selected) {
                    selected_language = info.code;
                }
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    if (!selected_language.empty()) {
        const std::string normalized = I18n::normalize_language_code(selected_language);
        if (I18n::is_supported_language(normalized)) {
            // Defer the translation switch until FontManager rebuilds the glyph
            // atlas so new-language text is never drawn with the old atlas.
            settings_.language = normalized;
            FontManager::instance().request_language(normalized);
            save_settings();
        }
    }

    ImGui::Spacing();

    ImGui::TextWrapped("%s", tr("appearance.accent_color").c_str());
    if (ImGui::ColorEdit3("##accent", settings_.accent_color, ImGuiColorEditFlags_PickerHueWheel)) {
        apply_accent_color();
        save_settings();
    }
    
    ImGui::Spacing();

    if (labeled_slider_float(tr("appearance.ui_scale"), "appearance_ui_scale", &settings_.ui_scale, 0.8f, 1.5f,
                             "%.1fx")) {
        apply_ui_scale();
        save_settings();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextWrapped("%s", tr("appearance.autosave").c_str());
}

} // namespace aw::spoofiq::ui
