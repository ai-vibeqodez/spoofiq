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
    /// Loads the settings once. A malformed config file is not an error here:
    /// ConfigManager::load() falls back to the defaults and this constructor
    /// logs what was wrong.
    AppContext() {
        const ConfigLoadResult loaded = ConfigManager::load();
        settings_ = loaded.settings;
        for (const auto& problem : loaded.problems) {
            Logger::warn("Config file: {}", problem);
        }
        if (!loaded.note.empty()) {
            Logger::warn("{}", loaded.note);
        }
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
