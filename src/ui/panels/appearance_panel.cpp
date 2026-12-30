#include <aw/spoofiq/ui/panels/appearance_panel.hpp>
#include <aw/spoofiq/ui/appearance.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/ui/widgets.hpp>

#include <imgui.h>

#include <aw/spoofiq/event_bus/event_bus_manager.hpp>
#include <aw/spoofiq/core/events.hpp>

#include <array>
#include <string>

namespace aw::spoofiq::ui {

namespace {

using core::I18n;

/* The language selector shows every language in ASCII ("German (de)"), whatever the active
   language: only the glyphs of the active one are in the font atlas, so the native names of
   the others could not be drawn. */
std::string language_label(const std::string& code) {
    for (const auto& info : I18n::supported_languages()) {
        if (info.code == code) {
            return info.ascii_label();
        }
    }
    return code;
}

} // namespace

AppearancePanel::AppearancePanel(AppContext& context)
    : context_(context),
      settings_(context.settings()) {}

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
    using core::tr;

    ImGui::TextWrapped("%s", tr("appearance.title").c_str());
    ImGui::Separator();

    /* The themes are stored and compared by their English names; what the combo shows is
       translated, so its ImGui ID is its own. */
    const std::array<const char*, 3> theme_values = {"Dark", "Light", "Midnight"};
    const std::array<std::string, 3> theme_labels = {tr("appearance.theme_dark"), tr("appearance.theme_light"),
                                                     tr("appearance.theme_midnight")};
    const std::array<const char*, 3> theme_label_ptrs = {theme_labels[0].c_str(), theme_labels[1].c_str(),
                                                         theme_labels[2].c_str()};
    int theme_idx = 0;
    for (int i = 0; i < 3; ++i) {
        if (settings_.theme == theme_values[static_cast<std::size_t>(i)]) {
            theme_idx = i;
            break;
        }
    }

    wrapped_label(tr("appearance.theme"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##appearance_theme", &theme_idx, theme_label_ptrs.data(), 3)) {
        settings_.theme = theme_values[static_cast<std::size_t>(theme_idx)];
        apply_theme(settings_, settings_.theme);
        publish_theme_change(settings_.theme);
        save_settings();
    }

    ImGui::Spacing();

    /* Language selector. The choice is saved at once; the translations change with the font
       atlas at the next frame boundary (FontManager::apply_pending, main loop). */
    std::string selected_language;
    wrapped_label(tr("appearance.language"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##appearance_language", language_label(settings_.language).c_str())) {
        for (const auto& info : I18n::supported_languages()) {
            const bool selected = (info.code == settings_.language);
            const std::string label = info.ascii_label();
            if (ImGui::Selectable(stable_label(label, info.code).c_str(), selected) && !selected) {
                selected_language = info.code;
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
            settings_.language = normalized;
            FontManager::instance().request_language(normalized);
            save_settings();
        }
    }

    ImGui::Spacing();

    ImGui::TextWrapped("%s", tr("appearance.accent_color").c_str());
    if (ImGui::ColorEdit3("##accent", settings_.accent_color, ImGuiColorEditFlags_PickerHueWheel)) {
        apply_accent_color(settings_);
        save_settings();
    }

    ImGui::Spacing();

    if (labeled_slider_float(tr("appearance.ui_scale"), "appearance_ui_scale", &settings_.ui_scale, min_ui_scale,
                             max_ui_scale, "%.1fx")) {
        apply_ui_scale(settings_);
        save_settings();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextWrapped("%s", tr("appearance.autosave").c_str());
}

} // namespace aw::spoofiq::ui
