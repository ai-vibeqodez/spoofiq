#ifndef AW_SPOOFIQ_UI_PANELS_APPEARANCE_PANEL_HPP
#define AW_SPOOFIQ_UI_PANELS_APPEARANCE_PANEL_HPP

#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/ui/app_context.hpp>

#include <string>

namespace aw::spoofiq::ui {

class AppearancePanel : public IPanel {
public:
    /* `context` owns the settings all panels share; this panel edits them in place. */
    explicit AppearancePanel(AppContext& context);
    PanelId id() const override { return PanelId::Appearance; }
    std::string name() const override { return core::tr("tab.appearance"); }
    void render() override;

private:
    /* The look itself is set by the free functions in aw/spoofiq/ui/appearance.hpp, the
       same ones that apply the saved settings at startup. */
    AppContext& context_;
    AppSettings& settings_;

    void publish_theme_change(const std::string& theme_name) const;
    void save_settings();
};

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_PANELS_APPEARANCE_PANEL_HPP
