#include <aw/spoofiq/ui/panels/presets_panel.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/ui/widgets.hpp>
#include <aw/spoofiq/logging/logger.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <string>
#include <vector>

namespace aw::spoofiq::ui {

/* Cross-platform safe string copy */
static inline void safe_strncpy(char* dest, size_t dest_size, const char* src) {
#ifdef _WIN32
    strncpy_s(dest, dest_size, src, _TRUNCATE);
#else
    std::strncpy(dest, src, dest_size - 1);
    dest[dest_size - 1] = '\0';
#endif
}

namespace {

/* The line under the title of the list and of the editor. ImGui::Separator() would be the same
   line outside the Columns() of a wide window, but inside them it spans every column, from the
   left edge of the content to the right border of the window, whatever padding the window
   keeps; this one ends where the content of its column does. */
void title_separator() {
    const ImVec2 from = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddRectFilled(from, ImVec2(from.x + width, from.y + 1.0f),
                                              ImGui::GetColorU32(ImGuiCol_Separator));
    ImGui::Dummy(ImVec2(width, 0.0f));
}

/* Whether the buttons of a row, at the width of their translated text, fit on one line. They
   used to have fixed widths that the longer translations overflow. */
bool buttons_fit_on_one_row(const std::vector<std::string>& labels) {
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    float total = 0.0f;
    for (const auto& label : labels) {
        total += button_width(label);
    }
    if (labels.size() > 1) {
        total += spacing * static_cast<float>(labels.size() - 1);
    }
    return total <= ImGui::GetContentRegionAvail().x;
}

} // namespace

PresetsPanel::PresetsPanel(AppContext& context)
    : context_(context),
      settings_(context.settings()) {
    if (!settings_.presets.empty()) {
        selected_preset_idx_ = 0;
        edited_preset_ = settings_.presets[0];
    }
    Logger::info("Presets loaded: {} presets available", settings_.presets.size());
}

PresetsPanel::~PresetsPanel() = default;

void PresetsPanel::mark_settings_changed() {
    settings_dirty_ = true;
}

void PresetsPanel::save_settings_if_changed() {
    if (!settings_dirty_) {
        return;
    }
    settings_dirty_ = false;
    context_.save();
}

void PresetsPanel::render() {
    using core::tr;

    ImGui::TextWrapped("%s", tr("presets.title").c_str());
    ImGui::Separator();
    ImGui::Spacing();

    /* Side by side leaves too little room for long translated labels in a narrow window:
       the list and the editor are stacked there instead. */
    if (ImGui::GetContentRegionAvail().x >= 720.0f) {
        ImGui::Columns(2, "presetsLayout", true);
        render_preset_list(-100.0f);
        ImGui::NextColumn();
        render_preset_editor();
        ImGui::Columns(1);
    } else {
        render_preset_list(180.0f);
        ImGui::Spacing();
        render_preset_editor();
    }

    /* The shared settings object is the only copy: whatever this frame changed in it is saved now. */
    save_settings_if_changed();
}

void PresetsPanel::render_preset_list(float child_height) {
    using core::tr;

    ImGui::TextWrapped("%s", tr("presets.saved").c_str());
    title_separator();

    ImGui::BeginChild("PresetList", ImVec2(0, child_height), true);
    for (int i = 0; i < static_cast<int>(settings_.presets.size()); ++i) {
        bool selected = (i == selected_preset_idx_);
        const DevicePreset& listed = settings_.presets[static_cast<size_t>(i)];
        if (ImGui::Selectable(listed.name.c_str(), selected)) {
            if (selected_preset_idx_ != i) {
                if (unsaved_changes_) {
                    Logger::warn("Discarding unsaved changes to preset");
                }
                selected_preset_idx_ = i;
                edited_preset_ = listed;
                unsaved_changes_ = false;
            }
        }
        if (selected) {
            ImGui::SetItemDefaultFocus();
        }
    }
    ImGui::EndChild();

    const std::vector<std::string> labels = {tr("presets.new"), tr("presets.duplicate"), tr("presets.delete")};
    const bool one_row = buttons_fit_on_one_row(labels);
    if (ImGui::Button(stable_label(labels[0], "presets_new").c_str())) {
        create_new_preset();
    }
    if (one_row) ImGui::SameLine();
    if (ImGui::Button(stable_label(labels[1], "presets_duplicate").c_str())) {
        duplicate_current_preset();
    }
    if (one_row) ImGui::SameLine();
    ImGui::BeginDisabled(selected_preset_idx_ < 0 || settings_.presets.empty());
    if (ImGui::Button(stable_label(labels[2], "presets_delete").c_str())) {
        delete_current_preset();
    }
    ImGui::EndDisabled();
}

void PresetsPanel::render_preset_editor() {
    using core::tr;

    if (selected_preset_idx_ < 0 || selected_preset_idx_ >= static_cast<int>(settings_.presets.size())) {
        ImGui::TextWrapped("%s", tr("presets.none_selected").c_str());
        return;
    }

    ImGui::TextWrapped("%s", tr("presets.parameters").c_str());
    title_separator();

    ImGui::BeginChild("PresetEditor", ImVec2(0, -100), true);

    /* Preset Name */
    char name_buf[256];
    safe_strncpy(name_buf, sizeof(name_buf), edited_preset_.name.c_str());
    if (labeled_input_text(tr("presets.name"), "presets_name", name_buf, sizeof(name_buf))) {
        edited_preset_.name = name_buf;
        unsaved_changes_ = true;
    }

    ImGui::Spacing();
    ImGui::TextWrapped("%s", tr("presets.camera_info").c_str());

    /* Make */
    char make_buf[256];
    safe_strncpy(make_buf, sizeof(make_buf), edited_preset_.make.c_str());
    if (labeled_input_text(tr("presets.make"), "presets_make", make_buf, sizeof(make_buf))) {
        edited_preset_.make = make_buf;
        unsaved_changes_ = true;
    }

    /* Model */
    char model_buf[256];
    safe_strncpy(model_buf, sizeof(model_buf), edited_preset_.model.c_str());
    if (labeled_input_text(tr("presets.model"), "presets_model", model_buf, sizeof(model_buf))) {
        edited_preset_.model = model_buf;
        unsaved_changes_ = true;
    }

    /* Software */
    char software_buf[256];
    safe_strncpy(software_buf, sizeof(software_buf), edited_preset_.software.c_str());
    if (labeled_input_text(tr("presets.software"), "presets_software", software_buf, sizeof(software_buf))) {
        edited_preset_.software = software_buf;
        unsaved_changes_ = true;
    }

    ImGui::Spacing();
    ImGui::TextWrapped("%s", tr("presets.lens_info").c_str());

    /* Lens Model */
    char lens_buf[512];
    safe_strncpy(lens_buf, sizeof(lens_buf), edited_preset_.lens_model.c_str());
    if (labeled_input_text_multiline(tr("presets.lens_model"), "presets_lens_model", lens_buf, sizeof(lens_buf),
                                     60.0f)) {
        edited_preset_.lens_model = lens_buf;
        unsaved_changes_ = true;
    }

    ImGui::Spacing();
    ImGui::TextWrapped("%s", tr("presets.camera_specs").c_str());

    /* Focal length */
    if (labeled_input_float(tr("presets.focal_length"), "presets_focal_length", &edited_preset_.focal_length)) {
        unsaved_changes_ = true;
    }
    if (labeled_input_float(tr("presets.focal_length_35mm"), "presets_focal_length_35mm",
                            &edited_preset_.focal_length_35mm)) {
        unsaved_changes_ = true;
    }

    /* Aperture */
    if (labeled_input_float(tr("presets.aperture"), "presets_aperture", &edited_preset_.f_number)) {
        unsaved_changes_ = true;
    }
    if (labeled_input_int(tr("presets.iso"), "presets_iso", &edited_preset_.iso)) {
        unsaved_changes_ = true;
    }

    ImGui::Spacing();
    ImGui::TextWrapped("%s", tr("presets.base_gps").c_str());

    /* GPS coordinates */
    if (labeled_input_double(tr("presets.latitude"), "presets_latitude", &edited_preset_.base_latitude, 0.0001,
                             0.001)) {
        unsaved_changes_ = true;
    }
    if (labeled_input_double(tr("presets.longitude"), "presets_longitude", &edited_preset_.base_longitude, 0.0001,
                             0.001)) {
        unsaved_changes_ = true;
    }

    ImGui::EndChild();

    /* Action buttons */
    const std::vector<std::string> labels = {tr("presets.apply_changes"), tr("presets.reset"),
                                             tr("presets.save_config")};
    const bool one_row = buttons_fit_on_one_row(labels);
    ImGui::BeginDisabled(!unsaved_changes_);
    if (ImGui::Button(stable_label(labels[0], "presets_apply").c_str())) {
        apply_edited_preset();
    }
    ImGui::EndDisabled();

    if (one_row) ImGui::SameLine();
    if (ImGui::Button(stable_label(labels[1], "presets_reset").c_str())) {
        reset_edited_preset();
    }

    if (one_row) ImGui::SameLine();
    if (ImGui::Button(stable_label(labels[2], "presets_save_config").c_str())) {
        save_to_config();
    }
}

/* `base`, `base_2`, `base_3`, ...: the first one no preset uses. The id is what the
   batch runs with, so two presets must never share one. */
std::string PresetsPanel::unique_preset_id(const std::string& base) const {
    const auto& presets = settings_.presets;
    const auto taken = [&presets](const std::string& id) {
        return std::ranges::any_of(presets, [&id](const DevicePreset& preset) { return preset.id == id; });
    };
    if (!taken(base)) {
        return base;
    }
    for (int suffix = 2;; ++suffix) {
        const std::string candidate = std::format("{}_{}", base, suffix);
        if (!taken(candidate)) {
            return candidate;
        }
    }
}

void PresetsPanel::create_new_preset() {
    if (selected_preset_idx_ < 0 || selected_preset_idx_ >= static_cast<int>(settings_.presets.size())) {
        Logger::warn("Cannot create preset: no presets available");
        return;
    }

    DevicePreset new_preset = settings_.presets[static_cast<size_t>(selected_preset_idx_)];
    new_preset.id = unique_preset_id(std::format("custom_{}", settings_.presets.size()));
    /* A name in the language of the moment: it is only a label, the user renames it. */
    new_preset.name = core::tr("presets.new_preset_name");

    settings_.presets.push_back(new_preset);
    selected_preset_idx_ = static_cast<int>(settings_.presets.size()) - 1;
    edited_preset_ = new_preset;
    unsaved_changes_ = false;
    mark_settings_changed();

    Logger::info("Created new preset: {}", new_preset.name);
}

void PresetsPanel::duplicate_current_preset() {
    if (selected_preset_idx_ < 0 || selected_preset_idx_ >= static_cast<int>(settings_.presets.size())) {
        return;
    }

    DevicePreset dup = settings_.presets[static_cast<size_t>(selected_preset_idx_)];
    dup.id = unique_preset_id(std::format("copy_of_{}", dup.id));
    dup.name = core::tr_format("presets.copy_suffix", dup.name);

    settings_.presets.push_back(dup);
    selected_preset_idx_ = static_cast<int>(settings_.presets.size()) - 1;
    edited_preset_ = dup;
    unsaved_changes_ = false;
    mark_settings_changed();

    Logger::info("Duplicated preset: {}", dup.name);
}

void PresetsPanel::delete_current_preset() {
    if (selected_preset_idx_ < 0 || selected_preset_idx_ >= static_cast<int>(settings_.presets.size())) {
        return;
    }

    std::string deleted_name = settings_.presets[static_cast<size_t>(selected_preset_idx_)].name;
    settings_.presets.erase(settings_.presets.begin() + selected_preset_idx_);

    if (selected_preset_idx_ >= static_cast<int>(settings_.presets.size()) && !settings_.presets.empty()) {
        --selected_preset_idx_;
    }

    if (!settings_.presets.empty()) {
        edited_preset_ = settings_.presets[static_cast<size_t>(selected_preset_idx_)];
    } else {
        edited_preset_ = {};
        selected_preset_idx_ = -1;
    }

    unsaved_changes_ = false;
    mark_settings_changed();
    Logger::info("Deleted preset: {}", deleted_name);
}

void PresetsPanel::apply_edited_preset() {
    if (selected_preset_idx_ < 0 || selected_preset_idx_ >= static_cast<int>(settings_.presets.size())) {
        return;
    }

    settings_.presets[static_cast<size_t>(selected_preset_idx_)] = edited_preset_;
    unsaved_changes_ = false;
    mark_settings_changed();
    Logger::info("Applied changes to preset: {}", edited_preset_.name);
}

void PresetsPanel::reset_edited_preset() {
    if (selected_preset_idx_ < 0 || selected_preset_idx_ >= static_cast<int>(settings_.presets.size())) {
        return;
    }

    edited_preset_ = settings_.presets[static_cast<size_t>(selected_preset_idx_)];
    unsaved_changes_ = false;
    Logger::info("Reset to saved preset");
}

void PresetsPanel::save_to_config() {
    if (unsaved_changes_) {
        apply_edited_preset();
    }
    settings_dirty_ = false;
    if (context_.save()) {
        Logger::info("Saved {} presets to config.json", settings_.presets.size());
    }
}

} // namespace aw::spoofiq::ui
