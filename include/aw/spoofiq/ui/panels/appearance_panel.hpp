#ifndef AW_SPOOFIQ_UI_PANELS_APPEARANCE_PANEL_HPP
#define AW_SPOOFIQ_UI_PANELS_APPEARANCE_PANEL_HPP

#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/config/config_manager.hpp>

namespace aw::spoofiq::ui {

class AppearancePanel : public IPanel {
public:
    AppearancePanel();
    PanelId id() const override { return PanelId::Appearance; }
    std::string name() const override { return core::tr("tab.appearance"); }
    void render() override;

private:
    AppSettings settings_;
    
    void apply_theme(const std::string& theme_name);
    void apply_accent_color();
    void apply_ui_scale();
    void save_settings();
};

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_PANELS_APPEARANCE_PANEL_HPP
