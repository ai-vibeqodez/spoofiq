#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace aw::spoofiq {

namespace {

/* path::string() converts to the ANSI code page on Windows and throws for a
   name it cannot represent; a message about a file must not crash on its name. */
std::string path_text(const std::filesystem::path& path) noexcept {
    try {
        try {
            return path.string();
        } catch (const std::filesystem::filesystem_error&) {
            const std::u8string utf8 = path.u8string();
            return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
        }
    } catch (...) {
        return {};
    }
}

/* The `language` setting is saved and compared in the canonical spelling of core::I18n
   ("zh-cn" becomes "zh-CN"); what the application cannot show starts as English. The
   default object is written when the file is created, so it is normalized like the rest. */
std::string normalized_language(const std::string_view code) {
    const std::string normalized = core::I18n::normalize_language_code(code);
    return core::I18n::is_supported_language(normalized) ? normalized : std::string("en");
}

/* LensModel the way an iPhone writes it — "<model> back triple camera <focal length>mm f/<f-number>"
   — the form of the ExifData default (core/metadata.hpp) and of docs/historical/fakefy_metadata.py,
   built here from the model, the focal length and the f-number of each preset. ASCII throughout:
   the Presets tab shows this text with ImGui's default font, which draws '?' for any character
   outside Latin-1, and the batch writes it into EXIF unchanged. */
std::vector<DevicePreset> default_presets() {
    return {{"iphone_16_pro_max", "iPhone 16 Pro Max", "Apple", "iPhone 16 Pro Max", "iOS 18.1",
             "iPhone 16 Pro Max back triple camera 6.77mm f/1.78", 6.77f, 24.0f, 1.78f, 50, 37.3349, -122.0090},
            {"iphone_15_pro", "iPhone 15 Pro", "Apple", "iPhone 15 Pro", "iOS 17.4",
             "iPhone 15 Pro back triple camera 6.77mm f/1.78", 6.77f, 24.0f, 1.78f, 50, 37.3349, -122.0090},
            {"iphone_14_pro", "iPhone 14 Pro", "Apple", "iPhone 14 Pro", "iOS 16.6",
             "iPhone 14 Pro back triple camera 6.77mm f/1.78", 6.77f, 24.0f, 1.78f, 50, 37.3349, -122.0090},
            {"iphone_13_pro", "iPhone 13 Pro", "Apple", "iPhone 13 Pro", "iOS 15.7",
             "iPhone 13 Pro back triple camera 6mm f/1.5", 6.0f, 24.0f, 1.5f, 50, 37.3349, -122.0090}};
}

AppSettings default_settings() {
    AppSettings settings;
    settings.last_input_directory = ".";
    settings.export_to_subfolder = false;
    settings.subfolder_name = "spoofiq_output";
    settings.skip_existing_files = false;
    settings.auto_detect_index = true;
    settings.manual_start_index = 1;
    settings.selected_preset_id = "iphone_16_pro_max";
    settings.theme = "Dark";
    settings.accent_color[0] = 0.22f; // Default cyan (#38BDF8)
    settings.accent_color[1] = 0.74f;
    settings.accent_color[2] = 0.97f;
    settings.ui_scale = 1.0f;
    settings.language = "en";
    settings.presets = default_presets();
    return settings;
}

template <typename T>
[[nodiscard]] const char* type_description() {
    if constexpr (std::is_same_v<T, std::string>) {
        return "a string";
    } else if constexpr (std::is_same_v<T, bool>) {
        return "a boolean";
    } else if constexpr (std::is_integral_v<T>) {
        return "an integer";
    } else {
        return "a number";
    }
}

[[nodiscard]] std::string describe(const nlohmann::json& value) {
    if (value.is_string()) return "a string";
    if (value.is_boolean()) return "a boolean";
    if (value.is_number_float()) return "a non-integer number";
    if (value.is_number_integer()) return "an integer";
    if (value.is_object()) return "an object";
    if (value.is_array()) return "an array";
    return "null";
}

template <typename T>
[[nodiscard]] bool readable_as(const nlohmann::json& value) {
    if constexpr (std::is_same_v<T, std::string>) {
        return value.is_string();
    } else if constexpr (std::is_same_v<T, bool>) {
        return value.is_boolean();
    } else if constexpr (std::is_integral_v<T>) {
        return value.is_number_integer();
    } else {
        return value.is_number();
    }
}

/* Reads `key` into `value` when the file has it with the right type. Otherwise
   `value` keeps its default and the problem is reported; `where` names the
   place in the file, e.g. "presets[0].". A field of the wrong type is not an
   error worth losing the rest of the settings over. */
template <typename T>
void read_field(const nlohmann::json& object, const char* key, T& value, std::vector<std::string>& problems,
                const std::string& where) {
    const auto found = object.find(key);
    if (found == object.end()) {
        return;
    }
    if (!readable_as<T>(*found)) {
        problems.push_back(
            std::format("{}{}: expected {}, found {}", where, key, type_description<T>(), describe(*found)));
        return;
    }
    value = found->get<T>();
}

void read_preset(const nlohmann::json& object, DevicePreset& preset, std::vector<std::string>& problems,
                 const std::string& where) {
    read_field(object, "id", preset.id, problems, where);
    read_field(object, "name", preset.name, problems, where);
    read_field(object, "make", preset.make, problems, where);
    read_field(object, "model", preset.model, problems, where);
    read_field(object, "software", preset.software, problems, where);
    read_field(object, "lens_model", preset.lens_model, problems, where);
    read_field(object, "focal_length", preset.focal_length, problems, where);
    read_field(object, "focal_length_35mm", preset.focal_length_35mm, problems, where);
    read_field(object, "f_number", preset.f_number, problems, where);
    read_field(object, "iso", preset.iso, problems, where);
    read_field(object, "base_latitude", preset.base_latitude, problems, where);
    read_field(object, "base_longitude", preset.base_longitude, problems, where);
}

/* The metadata variation of the Batch Spoofer tab, the object `metadata_variation`. A number
   outside the range of its model is brought back into it (a typo must not make a batch run
   for years); the switches and the time are read as they are, the batch panel says so when
   they cannot be used. */
void read_variation(const nlohmann::json& object, proc::MetadataVariation& variation,
                    std::vector<std::string>& problems) {
    using proc::MetadataVariation;
    const std::string where = "metadata_variation.";
    read_field(object, "randomize_gps", variation.randomize_gps, problems, where);
    read_field(object, "gps_radius_meters", variation.gps_radius_meters, problems, where);
    read_field(object, "base_datetime", variation.base_datetime, problems, where);
    read_field(object, "shift_timestamp", variation.shift_timestamp, problems, where);
    read_field(object, "shift_seconds", variation.shift_seconds, problems, where);
    read_field(object, "jitter_seconds", variation.jitter_seconds, problems, where);
    read_field(object, "seed", variation.seed, problems, where);
    variation.gps_radius_meters = std::clamp(variation.gps_radius_meters, 0, MetadataVariation::max_gps_radius_meters);
    variation.shift_seconds = std::clamp(variation.shift_seconds, -MetadataVariation::max_shift_seconds,
                                         MetadataVariation::max_shift_seconds);
    variation.jitter_seconds = std::clamp(variation.jitter_seconds, 0, MetadataVariation::max_jitter_seconds);
    variation.seed = std::clamp(variation.seed, 0, MetadataVariation::max_seed);
}

nlohmann::json variation_to_json(const proc::MetadataVariation& variation) {
    return nlohmann::json{{"randomize_gps", variation.randomize_gps},
                          {"gps_radius_meters", variation.gps_radius_meters},
                          {"base_datetime", variation.base_datetime},
                          {"shift_timestamp", variation.shift_timestamp},
                          {"shift_seconds", variation.shift_seconds},
                          {"jitter_seconds", variation.jitter_seconds},
                          {"seed", variation.seed}};
}

/* Everything the file provides is read over the defaults; every key the file
   does not have, or has with the wrong type, is left at its default. */
void read_settings(const nlohmann::json& j, AppSettings& settings, std::vector<std::string>& problems) {
    if (!j.is_object()) {
        settings = default_settings();
        problems.push_back(std::format("the config is not a JSON object (found {}); using the defaults", describe(j)));
        return;
    }

    settings = default_settings();
    const std::string nowhere;
    read_field(j, "last_input_directory", settings.last_input_directory, problems, nowhere);
    read_field(j, "export_to_subfolder", settings.export_to_subfolder, problems, nowhere);
    read_field(j, "subfolder_name", settings.subfolder_name, problems, nowhere);
    read_field(j, "skip_existing_files", settings.skip_existing_files, problems, nowhere);
    read_field(j, "auto_detect_index", settings.auto_detect_index, problems, nowhere);
    read_field(j, "manual_start_index", settings.manual_start_index, problems, nowhere);
    read_field(j, "selected_preset_id", settings.selected_preset_id, problems, nowhere);
    read_field(j, "theme", settings.theme, problems, nowhere);
    read_field(j, "ui_scale", settings.ui_scale, problems, nowhere);
    /* A string of the right type is not a problem whatever it says (a typo, an alias):
       the language is only brought into its canonical form or back to English. */
    read_field(j, "language", settings.language, problems, nowhere);
    settings.language = normalized_language(settings.language);

    const auto color = j.find("accent_color");
    if (color != j.end()) {
        if (color->is_array() && color->size() == 3 && (*color)[0].is_number() && (*color)[1].is_number() &&
            (*color)[2].is_number()) {
            for (std::size_t i = 0; i < 3; ++i) {
                settings.accent_color[i] = (*color)[i].get<float>();
            }
        } else {
            problems.push_back("accent_color: expected an array of three numbers; using the default color");
        }
    }

    /* Not in the file: a config of v1.1.0, and the variation stays off. */
    const auto variation = j.find("metadata_variation");
    if (variation != j.end()) {
        if (variation->is_object()) {
            read_variation(*variation, settings.metadata_variation, problems);
        } else {
            problems.push_back(std::format("metadata_variation: expected an object, found {}; using the defaults",
                                           describe(*variation)));
        }
    }

    const auto presets = j.find("presets");
    if (presets == j.end() || !presets->is_array()) {
        if (presets != j.end()) {
            problems.push_back(
                std::format("presets: expected an array, found {}; using the built-in presets", describe(*presets)));
        }
        return; // settings already holds the built-in presets
    }

    settings.presets.clear();
    for (std::size_t i = 0; i < presets->size(); ++i) {
        const nlohmann::json& element = (*presets)[i];
        if (!element.is_object()) {
            problems.push_back(std::format("presets[{}]: expected an object, found {}; skipped", i, describe(element)));
            continue;
        }
        DevicePreset preset;
        read_preset(element, preset, problems, std::format("presets[{}].", i));
        if (preset.id.empty()) {
            problems.push_back(std::format("presets[{}] has no id; skipped", i));
            continue;
        }
        settings.presets.push_back(std::move(preset));
    }
}

} // namespace

void to_json(nlohmann::json& j, const DevicePreset& p) {
    j = nlohmann::json{{"id", p.id},
                       {"name", p.name},
                       {"make", p.make},
                       {"model", p.model},
                       {"software", p.software},
                       {"lens_model", p.lens_model},
                       {"focal_length", p.focal_length},
                       {"focal_length_35mm", p.focal_length_35mm},
                       {"f_number", p.f_number},
                       {"iso", p.iso},
                       {"base_latitude", p.base_latitude},
                       {"base_longitude", p.base_longitude}};
}

void from_json(const nlohmann::json& j, DevicePreset& p) {
    std::vector<std::string> ignored_problems;
    read_preset(j, p, ignored_problems, {});
}

void to_json(nlohmann::json& j, const AppSettings& s) {
    j = nlohmann::json{
        {"last_input_directory", s.last_input_directory},
        {"export_to_subfolder", s.export_to_subfolder},
        {"subfolder_name", s.subfolder_name},
        {"skip_existing_files", s.skip_existing_files},
        {"auto_detect_index", s.auto_detect_index},
        {"manual_start_index", s.manual_start_index},
        {"selected_preset_id", s.selected_preset_id},
        {"theme", s.theme},
        {"accent_color", nlohmann::json::array({s.accent_color[0], s.accent_color[1], s.accent_color[2]})},
        {"ui_scale", s.ui_scale},
        {"language", normalized_language(s.language)},
        {"metadata_variation", variation_to_json(s.metadata_variation)},
        {"presets", s.presets}};
}

void from_json(const nlohmann::json& j, AppSettings& s) {
    std::vector<std::string> ignored_problems;
    read_settings(j, s, ignored_problems);
}

std::filesystem::path ConfigManager::get_config_dir() {
#ifdef _WIN32
    char* appdata = nullptr;
    size_t len = 0;
    if (_dupenv_s(&appdata, &len, "APPDATA") == 0 && appdata != nullptr) {
        std::filesystem::path result(appdata);
        free(appdata);
        return result;
    }

    char* userprofile = nullptr;
    if (_dupenv_s(&userprofile, &len, "USERPROFILE") == 0 && userprofile != nullptr) {
        std::filesystem::path result = std::filesystem::path(userprofile) / "AppData" / "Roaming";
        free(userprofile);
        return result;
    }

    return std::filesystem::path(".") / "AppData" / "Roaming";
#else
    const char* home = std::getenv("HOME");
    return std::filesystem::path(home ? home : ".");
#endif
}

std::filesystem::path ConfigManager::get_config_path() {
#ifdef _WIN32
    return get_config_dir() / "spoofiq" / "config.json";
#else
    return get_config_dir() / ".spoofiq" / "config.json";
#endif
}

ConfigLoadResult ConfigManager::load() {
    ConfigLoadResult result;
    const std::filesystem::path config_path = get_config_path();

    std::error_code ec;
    if (!std::filesystem::exists(config_path, ec) || ec) {
        result.settings = default_settings();
        if (auto saved = save(result.settings); !saved) {
            result.note = std::format("could not create {} ({}); using the defaults for this run",
                                      path_text(config_path), saved.error());
        }
        return result;
    }

    std::ifstream file(config_path);
    if (!file.is_open()) {
        result.settings = default_settings();
        result.problems.push_back(std::format("cannot open {} for reading", path_text(config_path)));
        return result;
    }
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    file.close();

    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded()) {
        result.settings = default_settings();
        result.problems.push_back(std::format("{} is not valid JSON", path_text(config_path)));
        return result;
    }

    read_settings(j, result.settings, result.problems);
    return result;
}

std::expected<void, std::string> ConfigManager::save(const AppSettings& settings) {
    const std::filesystem::path config_path = get_config_path();
    const std::filesystem::path config_dir = config_path.parent_path();

    std::error_code ec;
    if (!config_dir.empty() && !std::filesystem::exists(config_dir, ec)) {
        std::filesystem::create_directories(config_dir, ec);
        if (ec) {
            return std::unexpected(
                std::format("Failed to create config directory {}: {}", path_text(config_dir), ec.message()));
        }
    }

    /* Written next to the real file first: an interrupted write (full disk,
       power loss) must not destroy the settings that are already there. */
    std::filesystem::path temp_path = config_path;
    temp_path += ".tmp";
    {
        std::ofstream file(temp_path, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            return std::unexpected(std::format("Failed to open config file for writing: {}", path_text(temp_path)));
        }

        nlohmann::json j;
        to_json(j, settings);
        file << j.dump(4) << '\n';
        file.flush();
        if (!file) {
            file.close();
            std::filesystem::remove(temp_path, ec);
            return std::unexpected(std::format("Could not write the config file {}", path_text(temp_path)));
        }
    }

    std::filesystem::rename(temp_path, config_path, ec);
    if (ec) {
        std::filesystem::remove(temp_path, ec);
        return std::unexpected(
            std::format("Could not replace the config file {}: {}", path_text(config_path), ec.message()));
    }
    return {};
}

} // namespace aw::spoofiq
