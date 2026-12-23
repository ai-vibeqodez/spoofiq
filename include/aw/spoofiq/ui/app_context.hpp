#ifndef AW_SPOOFIQ_UI_APP_CONTEXT_HPP
#define AW_SPOOFIQ_UI_APP_CONTEXT_HPP

#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <utility>

namespace aw::spoofiq::ui {

/// The application's single AppSettings, shared by every panel.
///
/// A panel edits settings() in place and calls save() when it changed
/// something. There is no second copy anywhere, so no panel can write a stale
/// copy back and undo what another panel saved. UI thread only.
class AppContext {
public:
    /// Loads the settings once. If the file cannot be read, the settings that
    /// keep the window usable are used instead of the stored ones.
    AppContext() {
        auto loaded = ConfigManager::load();
        if (loaded) {
            settings_ = std::move(*loaded);
            return;
        }
        Logger::error("Failed to load config: {}; starting with defaults", loaded.error());
        settings_ = AppSettings{};
        settings_.auto_detect_index = true;
        settings_.theme = "Dark";
        settings_.accent_color[0] = 0.22f;
        settings_.accent_color[1] = 0.74f;
        settings_.accent_color[2] = 0.97f;
        settings_.ui_scale = 1.0f;
    }

    [[nodiscard]] AppSettings& settings() noexcept { return settings_; }
    [[nodiscard]] const AppSettings& settings() const noexcept { return settings_; }

    /// Writes the settings to the config file. Returns false, and logs, when that failed.
    bool save() {
        const auto saved = ConfigManager::save(settings_);
        if (saved) {
            return true;
        }
        Logger::error("Failed to save config: {}", saved.error());
        return false;
    }

private:
    AppSettings settings_;
};

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_APP_CONTEXT_HPP
