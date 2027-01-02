#ifndef AW_SPOOFIQ_CONFIG_CONFIG_MANAGER_HPP
#define AW_SPOOFIQ_CONFIG_CONFIG_MANAGER_HPP

#include <aw/spoofiq/proc/metadata_variation.hpp>

#include <string>
#include <vector>
#include <filesystem>
#include <expected>
#include <nlohmann/json_fwd.hpp>

namespace aw::spoofiq {

struct DevicePreset {
    std::string id;
    std::string name;
    std::string make;
    std::string model;
    std::string software;
    std::string lens_model;
    float focal_length = 0.0f;
    float focal_length_35mm = 0.0f;
    float f_number = 0.0f;
    int iso = 0;
    double base_latitude = 0.0;
    double base_longitude = 0.0;
};

void to_json(nlohmann::json& j, const DevicePreset& p);
/// Reads every field that is present and well-formed; any other field keeps its default.
void from_json(const nlohmann::json& j, DevicePreset& p);

/// Settings shared by the whole application (one object, see ui::AppContext).
/// The GPS and timestamp options that did nothing were removed in v1.0.1; a
/// config file that still has their keys simply ignores them. The variation
/// that replaced them (F-1, F-2) lives in `metadata_variation`, a new key.
struct AppSettings {
    std::string last_input_directory = ".";
    bool export_to_subfolder = false;
    std::string subfolder_name = "spoofiq_output";
    bool skip_existing_files = false;
    bool auto_detect_index = true;
    int manual_start_index = 1;

    std::string selected_preset_id = "iphone_16_pro_max";

    /// The "Metadata variation" block of the Batch Spoofer tab, saved as the
    /// object `metadata_variation`. Off by default, so a file of v1.1.0 (which
    /// has no such key) loads unchanged; the two sizes are what the controls
    /// start at once their switch is on.
    proc::MetadataVariation metadata_variation{};

    std::string theme = "Dark";                    // "Dark", "Light", "Midnight"
    float accent_color[3] = {0.22f, 0.74f, 0.97f}; // RGB 0.0-1.0
    float ui_scale = 1.0f;                         // 0.8-1.5
    /// Language of the interface: one of the codes of core::I18n ("en", "ru", "de",
    /// "zh-CN", "ja", "ko"), always in its canonical form. An alias such as "zh-cn" is
    /// normalized when the file is read; a code the application does not know starts
    /// as "en".
    std::string language = "en";

    std::vector<DevicePreset> presets; // ConfigManager::load() fills in the built-in presets
};

void to_json(nlohmann::json& j, const AppSettings& s);
/// Reads every field that is present and well-formed; any other field keeps
/// its default. A missing `presets` key gives the built-in presets.
void from_json(const nlohmann::json& j, AppSettings& s);

/// What ConfigManager::load() found.
struct ConfigLoadResult {
    AppSettings settings;
    /// The file is there but has problems: not valid JSON, a field of the
    /// wrong type, a preset that is not an object. The defaults were used
    /// wherever something was wrong; each problem names the place in the file.
    /// Empty when the file is fine or does not exist.
    std::vector<std::string> problems;
    /// Set when the defaults could not be saved on a first run (the folder is
    /// read-only). Harmless for this run.
    std::string note;
};

class ConfigManager {
public:
    /// Loads the config file, or the defaults when there is none yet (the file
    /// is then created). Never fails and never throws: whatever is wrong with
    /// the file, usable settings come back and ConfigLoadResult says what was
    /// wrong. A GUI can start on that; the CLI reports the problems and stops.
    static ConfigLoadResult load();

    /// Writes the settings to the config file, through a temporary file so
    /// that an interrupted write cannot destroy the previous one.
    static std::expected<void, std::string> save(const AppSettings& settings);
    static std::filesystem::path get_config_path();

private:
    static std::filesystem::path get_config_dir();
};

} // namespace aw::spoofiq

#endif // AW_SPOOFIQ_CONFIG_CONFIG_MANAGER_HPP
