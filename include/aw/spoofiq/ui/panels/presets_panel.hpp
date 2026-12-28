#ifndef AW_SPOOFIQ_UI_PANELS_PRESETS_PANEL_HPP
#define AW_SPOOFIQ_UI_PANELS_PRESETS_PANEL_HPP

#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/ui/app_context.hpp>
#include <memory>
#include <string>
#include <vector>

namespace aw::spoofiq::ui {

class PresetsPanel : public IPanel {
public:
    /* `context` owns the settings all panels share; this panel edits them in place. */
    explicit PresetsPanel(AppContext& context);
    ~PresetsPanel() override;

    void render() override;
    PanelId id() const override { return PanelId::PresetsDevices; }
    std::string name() const override { return core::tr("tab.presets_devices"); }

private:
    AppContext& context_;
    AppSettings& settings_;

    int selected_preset_idx_ = 0;
    bool unsaved_changes_ = false; // edits in the editor that are not applied yet
    bool settings_dirty_ = false;  // the shared settings changed and need saving

    DevicePreset edited_preset_{};

    /* `child_height` is the height of the list: the rest of the window's height beside the
       editor when there is room for two columns, a fixed height above it when there is not. */
    void render_preset_list(float child_height);
    void render_preset_editor();

    void create_new_preset();
    void duplicate_current_preset();
    void delete_current_preset();
    void apply_edited_preset();
    void reset_edited_preset();
    void save_to_config();
    void mark_settings_changed();
    void save_settings_if_changed();
    [[nodiscard]] std::string unique_preset_id(const std::string& base) const;
};

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_PANELS_PRESETS_PANEL_HPP
