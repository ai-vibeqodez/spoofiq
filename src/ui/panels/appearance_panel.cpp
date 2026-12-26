#include <aw/spoofiq/ui/panels/appearance_panel.hpp>
#include <aw/spoofiq/ui/appearance.hpp>
#include <imgui.h>
#include <aw/spoofiq/event_bus/event_bus_manager.hpp>
#include <aw/spoofiq/core/events.hpp>

namespace aw::spoofiq::ui {

AppearancePanel::AppearancePanel(AppContext& context)
    : context_(context), settings_(context.settings()) {}

/* Tells the rest of the application about the new theme (the title bar on Windows,
   see main.cpp). The look itself is already set; at startup there is no such event,
   main() sets the title bar from the saved theme. */
void AppearancePanel::publish_theme_change(const std::string& theme_name) const {
    if (auto event_bus = EventBusManager::get()) {
        event_bus->publish(aw::spoofiq::core::ThemeChangeEvent{theme_name});
    }
}

/* Saves the one settings object every panel shares, so a theme change cannot
   roll back a preset edited in another tab. AppContext logs a failed write. */
void AppearancePanel::save_settings() {
    context_.save();
}

void AppearancePanel::render() {
    ImGui::Text("User Appearance Settings");
    ImGui::Separator();
    
    static const char* themes[] = {"Dark", "Light", "Midnight"};
    static int theme_idx = 0;
    
    for (int i = 0; i < 3; ++i) {
        if (settings_.theme == themes[i]) {
            theme_idx = i;
            break;
        }
    }
    
    if (ImGui::Combo("Theme", &theme_idx, themes, 3)) {
        settings_.theme = themes[theme_idx];
        apply_theme(settings_, settings_.theme);
        publish_theme_change(settings_.theme);
        save_settings();
    }
    
    ImGui::Spacing();
    
    ImGui::Text("Accent Color");
    if (ImGui::ColorEdit3("##accent", settings_.accent_color, ImGuiColorEditFlags_PickerHueWheel)) {
        apply_accent_color(settings_);
        save_settings();
    }
    
    ImGui::Spacing();
    
    ImGui::Text("UI Scale");
    if (ImGui::SliderFloat("##scale", &settings_.ui_scale, min_ui_scale, max_ui_scale, "%.1fx")) {
        apply_ui_scale(settings_);
        save_settings();
    }
    
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("Changes are automatically saved to config.json");
}

} // namespace aw::spoofiq::ui
