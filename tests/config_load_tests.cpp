/* Config loading: a malformed config file must never end in std::terminate
   (CODE-14 a). Every case drives ConfigManager::load() with a real file in a
   throw-away HOME and asserts what the application gets instead of a crash. */
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/ui/app_context.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
using aw::spoofiq::AppSettings;
using aw::spoofiq::ConfigManager;
using aw::spoofiq::DevicePreset;
using aw::spoofiq::tests::support::ScopedEnv;
using aw::spoofiq::tests::support::TempDir;

/* A throw-away HOME so that the real config file is never touched. */
class ConfigFile {
public:
    ConfigFile() = default;

    [[nodiscard]] fs::path path() const { return ConfigManager::get_config_path(); }
    [[nodiscard]] fs::path temp_path() const {
        fs::path temp = path();
        temp += ".tmp";
        return temp;
    }
    [[nodiscard]] bool exists() const { return fs::exists(path()); }

    void write(const std::string_view text) const {
        fs::create_directories(path().parent_path());
        std::ofstream out(path(), std::ios::binary);
        out << text;
        REQUIRE(out.good());
    }

    [[nodiscard]] aw::spoofiq::ConfigLoadResult load() const { return ConfigManager::load(); }

private:
    TempDir dir_{"config"};
    ScopedEnv env_{ScopedEnv::config_home(dir_.path())};
};

bool mentions(const std::vector<std::string>& problems, const std::string_view needle) {
    for (const auto& problem : problems) {
        if (problem.contains(needle)) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("First run creates a complete config file and loads it back without warnings", "[config][load]") {
    ConfigFile config;
    CHECK_FALSE(config.exists());

    const auto result = config.load();
    const AppSettings& settings = result.settings;

    CHECK(result.problems.empty());
    CHECK(result.note.empty());
    CHECK(config.exists());
    /* Every field has a value, including the ones create_defaults() used to leave uninitialized. */
    CHECK(settings.ui_scale == 1.0f);
    CHECK(settings.theme == "Dark");
    CHECK(settings.accent_color[0] == 0.22f);
    CHECK(settings.accent_color[2] == 0.97f);
    CHECK(settings.auto_detect_index);
    CHECK(settings.manual_start_index == 1);
    CHECK(settings.selected_preset_id == "iphone_16_pro_max");
    REQUIRE(settings.presets.size() == 4);

    const auto json = aw::spoofiq::tests::support::read_json(config.path());
    REQUIRE_FALSE(json.is_discarded());
    CHECK(json["ui_scale"] == 1.0f);
    CHECK(json["accent_color"].size() == 3);
    CHECK(json["presets"].size() == 4);
    CHECK_FALSE(fs::exists(config.temp_path()));

    const auto again = config.load();
    CHECK(again.problems.empty());
    REQUIRE(again.settings.presets.size() == 4);
}

TEST_CASE("A field of the wrong type falls back to its default and is reported", "[config][load]") {
    ConfigFile config;
    config.write(R"({
        "theme": "Light",
        "manual_start_index": "abc",
        "auto_detect_index": "yes",
        "ui_scale": null,
        "export_to_subfolder": 1,
        "subfolder_name": ["a"]
    })");

    const auto result = config.load();
    const AppSettings& settings = result.settings;

    CHECK(settings.manual_start_index == 1);
    CHECK(settings.auto_detect_index);
    CHECK(settings.ui_scale == 1.0f);
    CHECK_FALSE(settings.export_to_subfolder);
    CHECK(settings.subfolder_name == "spoofiq_output");
    /* Everything that was well-formed is still read. */
    CHECK(settings.theme == "Light");
    CHECK(settings.presets.size() == 4);

    REQUIRE(result.problems.size() == 5);
    CHECK(mentions(result.problems, "manual_start_index: expected an integer, found a string"));
    CHECK(mentions(result.problems, "auto_detect_index: expected a boolean, found a string"));
    CHECK(mentions(result.problems, "ui_scale: expected a number, found null"));
    CHECK(mentions(result.problems, "export_to_subfolder: expected a boolean, found an integer"));
    CHECK(mentions(result.problems, "subfolder_name: expected a string, found an array"));
}

TEST_CASE("A bad preset field is reported and the rest of the preset is kept", "[config][load]") {
    ConfigFile config;
    config.write(R"({
        "presets": [
            { "id": "custom", "name": "Custom", "make": "Apple", "model": "X",
              "iso": "fifty", "focal_length": "6.77", "base_latitude": [1] }
        ]
    })");

    const auto result = config.load();
    const AppSettings& settings = result.settings;

    REQUIRE(settings.presets.size() == 1);
    const DevicePreset& preset = settings.presets.front();
    CHECK(preset.id == "custom");
    CHECK(preset.name == "Custom");
    CHECK(preset.make == "Apple");
    CHECK(preset.iso == 0);
    CHECK(preset.focal_length == 0.0f);
    CHECK(preset.base_latitude == 0.0);

    REQUIRE(result.problems.size() == 3);
    CHECK(mentions(result.problems, "presets[0].iso: expected an integer, found a string"));
    CHECK(mentions(result.problems, "presets[0].focal_length: expected a number, found a string"));
    CHECK(mentions(result.problems, "presets[0].base_latitude: expected a number, found an array"));
}

TEST_CASE("Presets that are not objects, or have no id, are skipped and reported", "[config][load]") {
    ConfigFile config;
    config.write(
        R"({ "presets": [ 1, "text", null, { "name": "No id" }, { "id": "", "name": "Empty id" }, { "id": "keep", "name": "Kept" } ] })");

    const auto result = config.load();
    const AppSettings& settings = result.settings;

    REQUIRE(settings.presets.size() == 1);
    CHECK(settings.presets.front().id == "keep");
    REQUIRE(result.problems.size() == 5);
    CHECK(mentions(result.problems, "presets[0]: expected an object, found an integer; skipped"));
    CHECK(mentions(result.problems, "presets[1]: expected an object, found a string; skipped"));
    CHECK(mentions(result.problems, "presets[3] has no id; skipped"));
    CHECK(mentions(result.problems, "presets[4] has no id; skipped"));
}

TEST_CASE("A presets key that is not an array gives the built-in presets", "[config][load]") {
    ConfigFile config;
    config.write(R"({ "presets": "oops", "theme": "Light" })");

    const auto result = config.load();
    const AppSettings& settings = result.settings;

    CHECK(settings.presets.size() == 4);
    CHECK(settings.presets.front().id == "iphone_16_pro_max");
    CHECK(settings.theme == "Light");
    REQUIRE(result.problems.size() == 1);
    CHECK(mentions(result.problems, "presets: expected an array, found a string"));
}

TEST_CASE("A file that is not a JSON object gives the defaults", "[config][load]") {
    ConfigFile config;
    const char* const broken[]{"{ \"theme\": \"Light\",", "", "[1, 2]", "\"just a string\"", "null"};
    for (const char* const text : broken) {
        INFO("config text: " << text);
        config.write(text);
        const auto result = config.load();
        const AppSettings& settings = result.settings;
        CHECK(settings.theme == "Dark");
        CHECK(settings.presets.size() == 4);
        REQUIRE(result.problems.size() == 1);
    }
}

TEST_CASE("The keys of the removed options in an old config are ignored", "[config][load]") {
    ConfigFile config;
    config.write(R"({
        "use_current_time": false,
        "custom_datetime": "2024:09:30 14:23:45",
        "shift_timestamp_per_file": true,
        "shift_seconds": 5,
        "embed_gps": false,
        "randomize_gps": true,
        "gps_radius_meters": 250.0,
        "theme": "Midnight"
    })");

    const auto result = config.load();
    const AppSettings& settings = result.settings;
    CHECK(result.problems.empty());
    CHECK(result.note.empty());
    CHECK(settings.theme == "Midnight");
    CHECK(settings.presets.size() == 4);

    /* And they are not written back by a save. */
    REQUIRE(ConfigManager::save(settings));
    const auto json = aw::spoofiq::tests::support::read_json(config.path());
    for (const char* const key : {"use_current_time", "custom_datetime", "shift_timestamp_per_file", "shift_seconds",
                                  "embed_gps", "randomize_gps", "gps_radius_meters"}) {
        CHECK_FALSE(json.contains(key));
    }
    CHECK(json.contains("theme"));
    CHECK_FALSE(fs::exists(config.temp_path()));
}

TEST_CASE("accent_color has to be an array of three numbers", "[config][load]") {
    ConfigFile config;
    for (const char* const color : {"[0.1, 0.2]", "\"red\"", "[0.1, \"x\", 0.3]", "3"}) {
        INFO("accent_color: " << color);
        config.write(std::format("{{ \"accent_color\": {} }}", color));
        const auto result = config.load();
        const AppSettings& settings = result.settings;
        CHECK(settings.accent_color[0] == 0.22f);
        CHECK(settings.accent_color[1] == 0.74f);
        CHECK(settings.accent_color[2] == 0.97f);
        REQUIRE(result.problems.size() == 1);
        CHECK(mentions(result.problems, "accent_color: expected an array of three numbers"));
    }
}

/* The language of the interface (todo/i18n.md): an alias comes back in the canonical
   spelling, a code the application does not know is English, and only a value that is not
   a string at all is a problem. */
TEST_CASE("The language is read in its canonical spelling and saved back that way", "[config][load][i18n]") {
    ConfigFile config;
    config.write(R"({ "language": "zh-cn" })");
    auto result = config.load();
    CHECK(result.problems.empty());
    CHECK(result.settings.language == "zh-CN");
    REQUIRE(ConfigManager::save(result.settings));
    CHECK(aw::spoofiq::tests::support::read_json(config.path())["language"] == "zh-CN");

    config.write(R"({ "language": "klingon" })");
    result = config.load();
    CHECK(result.problems.empty());
    CHECK(result.note.empty());
    CHECK(result.settings.language == "en");

    config.write(R"({ "language": 7 })");
    result = config.load();
    REQUIRE(result.problems.size() == 1);
    CHECK(mentions(result.problems, "language: expected a string, found an integer"));
    CHECK(result.settings.language == "en");
}

TEST_CASE("from_json never throws on malformed input", "[config][load]") {
    using nlohmann::json;

    const json settings_json = json::parse(R"({ "manual_start_index": [], "presets": {"a": 1}, "ui_scale": {} })");
    REQUIRE_NOTHROW(settings_json.get<AppSettings>());
    const AppSettings settings = settings_json.get<AppSettings>();
    CHECK(settings.manual_start_index == 1);
    CHECK(settings.ui_scale == 1.0f);
    CHECK(settings.presets.size() == 4); // not an array: the built-in ones

    const json preset_json = json::parse(R"({ "id": "x", "iso": "fifty", "model": false })");
    REQUIRE_NOTHROW(preset_json.get<DevicePreset>());
    const DevicePreset preset = preset_json.get<DevicePreset>();
    CHECK(preset.id == "x");
    CHECK(preset.iso == 0);
    CHECK(preset.model.empty());
}

TEST_CASE("save replaces the file and leaves no temporary file", "[config][save]") {
    ConfigFile config;
    const auto result = config.load();
    AppSettings settings = result.settings;
    REQUIRE(result.problems.empty());

    settings.theme = "Midnight";
    REQUIRE(ConfigManager::save(settings));
    CHECK_FALSE(fs::exists(config.temp_path()));
    CHECK(aw::spoofiq::tests::support::read_json(config.path())["theme"] == "Midnight");

    settings.theme = "Light";
    REQUIRE(ConfigManager::save(settings));
    CHECK(aw::spoofiq::tests::support::read_json(config.path())["theme"] == "Light");
    CHECK_FALSE(fs::exists(config.temp_path()));
}

/* CODE-13, the config half: a save that cannot write says so instead of passing for done, and
   it does not cost the settings that are already there. */
TEST_CASE("save reports a failed write and never destroys the previous config", "[config][save]") {
    ConfigFile config;
    AppSettings settings = config.load().settings; // the first run wrote the defaults
    REQUIRE(config.exists());
    settings.theme = "Light"; // what a panel saves

    SECTION("The temporary file cannot be opened") {
        fs::create_directory(config.temp_path());
        const auto saved = ConfigManager::save(settings);
        REQUIRE_FALSE(saved);
        CHECK(saved.error().contains("Failed to open"));
        CHECK(fs::is_directory(config.temp_path())); // not ours: left alone
    }

    SECTION("The config file cannot be replaced") {
        fs::remove(config.path());
        fs::create_directory(config.path());
        const auto saved = ConfigManager::save(settings);
        REQUIRE_FALSE(saved);
        CHECK(saved.error().contains("Could not replace the config file"));
        CHECK(fs::is_directory(config.path()));
        CHECK_FALSE(fs::exists(config.temp_path())); // what this call wrote is removed again
    }

#if !defined(_WIN32)
    SECTION("The disk is full: a write the file system refuses is an error, not a short file") {
        const auto size_before = fs::file_size(config.path());
        const aw::spoofiq::tests::support::FileSizeLimit limit(200); // the file is a few kilobytes
        const auto saved = ConfigManager::save(settings);
        REQUIRE_FALSE(saved);
        CHECK(saved.error().contains("Could not write the config file"));
        CHECK_FALSE(fs::exists(config.temp_path()));
        CHECK(fs::file_size(config.path()) == size_before);
        CHECK(aw::spoofiq::tests::support::read_json(config.path())["theme"] == "Dark");
    }
#endif

    SECTION("After such a failure the next save works again") {
        REQUIRE(ConfigManager::save(settings));
        CHECK(aw::spoofiq::tests::support::read_json(config.path())["theme"] == "Light");
    }
}

TEST_CASE("The application starts with usable settings even when the config is malformed", "[config][load]") {
    TempDir dir("appcontext");
    const auto env = ScopedEnv::config_home(dir.path());
    const fs::path path = ConfigManager::get_config_path();
    fs::create_directories(path.parent_path());
    {
        std::ofstream out(path, std::ios::binary);
        out << R"({ "manual_start_index": "abc", "ui_scale": "big", "presets": [{ "id": "only", "iso": "x" }] })";
    }

    /* What main() constructs before the panels. It logs the warnings; the settings must be usable. */
    aw::spoofiq::Logger::init();
    aw::spoofiq::ui::AppContext context;
    CHECK(context.settings().ui_scale == 1.0f);
    CHECK(context.settings().manual_start_index == 1);
    CHECK(context.settings().theme == "Dark");
    REQUIRE(context.settings().presets.size() == 1);
    CHECK(context.settings().presets.front().id == "only");
    CHECK(context.settings().presets.front().iso == 0);
}

/* ---------- the metadata variation of the batch panel (F-1, F-2) ---------- */

using Variation = aw::spoofiq::proc::MetadataVariation;

TEST_CASE("The metadata variation round-trips through config.json", "[config][load][variation]") {
    ConfigFile config;
    config.write(R"({
        "metadata_variation": {
            "randomize_gps": true,
            "gps_radius_meters": 250,
            "base_datetime": "2024-09-30T14:23:45",
            "shift_timestamp": true,
            "shift_seconds": -45,
            "jitter_seconds": 20,
            "seed": 99
        }
    })");

    auto result = config.load();
    CHECK(result.problems.empty());
    CHECK(result.note.empty());
    const Variation& variation = result.settings.metadata_variation;
    CHECK(variation.randomize_gps);
    CHECK(variation.gps_radius_meters == 250);
    CHECK(variation.base_datetime == "2024-09-30T14:23:45");
    CHECK(variation.shift_timestamp);
    CHECK(variation.shift_seconds == -45);
    CHECK(variation.jitter_seconds == 20);
    CHECK(variation.seed == 99);
    CHECK(variation.is_active());

    /* Saved as the same object, and read back the same way. */
    REQUIRE(ConfigManager::save(result.settings));
    const auto json = aw::spoofiq::tests::support::read_json(config.path());
    REQUIRE(json["metadata_variation"].is_object());
    CHECK(json["metadata_variation"]["randomize_gps"] == true);
    CHECK(json["metadata_variation"]["gps_radius_meters"] == 250);
    CHECK(json["metadata_variation"]["base_datetime"] == "2024-09-30T14:23:45");
    CHECK(json["metadata_variation"]["shift_timestamp"] == true);
    CHECK(json["metadata_variation"]["shift_seconds"] == -45);
    CHECK(json["metadata_variation"]["jitter_seconds"] == 20);
    CHECK(json["metadata_variation"]["seed"] == 99);
    CHECK(json["metadata_variation"].size() == 7); // nothing of the batch (seed and base it resolved) is saved

    const auto again = config.load();
    CHECK(again.problems.empty());
    CHECK(again.settings.metadata_variation.seed == 99);
    CHECK(again.settings.metadata_variation.shift_seconds == -45);
}

TEST_CASE("A config without the metadata variation loads unchanged, with everything off", "[config][load][variation]") {
    ConfigFile config;
    /* What v1.1.0 wrote: no `metadata_variation` key at all. */
    config.write(R"({ "theme": "Light", "manual_start_index": 7, "skip_existing_files": true })");

    const auto result = config.load();
    CHECK(result.problems.empty());
    CHECK(result.settings.theme == "Light");
    CHECK(result.settings.manual_start_index == 7);
    CHECK(result.settings.skip_existing_files);
    const Variation& variation = result.settings.metadata_variation;
    CHECK_FALSE(variation.is_active());
    CHECK_FALSE(variation.randomize_gps);
    CHECK_FALSE(variation.shift_timestamp);
    CHECK(variation.base_datetime.empty());
    CHECK(variation.jitter_seconds == 0);
    CHECK(variation.seed == 0);
    /* The sizes the controls start at are positive, so that a switched-on feature does something. */
    CHECK(variation.gps_radius_meters > 0);
    CHECK(variation.shift_seconds != 0);
    /* The batch would accept it as it is. */
    CHECK(variation.validation_error().empty());

    /* A save writes the block with everything off; a load of that is the same. */
    REQUIRE(ConfigManager::save(result.settings));
    const auto json = aw::spoofiq::tests::support::read_json(config.path());
    CHECK(json["metadata_variation"]["randomize_gps"] == false);
    CHECK(json["metadata_variation"]["shift_timestamp"] == false);
    CHECK(json["metadata_variation"]["jitter_seconds"] == 0);
    CHECK(json["metadata_variation"]["seed"] == 0);
    const auto again = config.load();
    CHECK(again.problems.empty());
    CHECK_FALSE(again.settings.metadata_variation.is_active());

    /* The first run creates it too. */
    TempDir fresh("config_variation_first");
    const auto env = ScopedEnv::config_home(fresh.path());
    const auto first = ConfigManager::load();
    CHECK(first.problems.empty());
    CHECK(aw::spoofiq::tests::support::read_json(ConfigManager::get_config_path()).contains("metadata_variation"));
}

TEST_CASE("A field of the metadata variation with the wrong type keeps its default and is reported in place",
          "[config][load][variation]") {
    ConfigFile config;
    config.write(R"({
        "metadata_variation": {
            "randomize_gps": "yes",
            "gps_radius_meters": "250",
            "base_datetime": 20240930,
            "shift_timestamp": 1,
            "shift_seconds": -45,
            "jitter_seconds": [20],
            "seed": 1.5
        }
    })");

    const auto result = config.load();
    const Variation& variation = result.settings.metadata_variation;
    /* What was well-formed is read. */
    CHECK(variation.shift_seconds == -45);
    /* The rest keeps its default. */
    CHECK_FALSE(variation.randomize_gps);
    CHECK(variation.gps_radius_meters == Variation{}.gps_radius_meters);
    CHECK(variation.base_datetime.empty());
    CHECK_FALSE(variation.shift_timestamp);
    CHECK(variation.jitter_seconds == 0);
    CHECK(variation.seed == 0);

    REQUIRE(result.problems.size() == 6);
    CHECK(mentions(result.problems, "metadata_variation.randomize_gps: expected a boolean, found a string"));
    CHECK(mentions(result.problems, "metadata_variation.gps_radius_meters: expected an integer, found a string"));
    CHECK(mentions(result.problems, "metadata_variation.base_datetime: expected a string, found an integer"));
    CHECK(mentions(result.problems, "metadata_variation.shift_timestamp: expected a boolean, found an integer"));
    CHECK(mentions(result.problems, "metadata_variation.jitter_seconds: expected an integer, found an array"));
    CHECK(mentions(result.problems, "metadata_variation.seed: expected an integer, found a non-integer number"));
}

TEST_CASE("A number of the metadata variation outside its range is brought back into it", "[config][load][variation]") {
    ConfigFile config;
    config.write(R"({
        "metadata_variation": {
            "randomize_gps": true,
            "gps_radius_meters": 99999,
            "shift_timestamp": true,
            "shift_seconds": -999999,
            "jitter_seconds": -5,
            "seed": 3000000000
        }
    })");
    auto result = config.load();
    CHECK(result.problems.empty()); // not a broken file: the range of the model applies
    CHECK(result.settings.metadata_variation.randomize_gps);
    CHECK(result.settings.metadata_variation.gps_radius_meters == Variation::max_gps_radius_meters);
    CHECK(result.settings.metadata_variation.shift_timestamp);
    CHECK(result.settings.metadata_variation.shift_seconds == -Variation::max_shift_seconds);
    CHECK(result.settings.metadata_variation.jitter_seconds == 0);
    /* Three billion does not fit an int: it comes back negative and then to 0, none. */
    CHECK(result.settings.metadata_variation.seed == 0);
    CHECK(result.settings.metadata_variation.validation_error().empty());

    config.write(
        R"({ "metadata_variation": { "gps_radius_meters": -50, "shift_seconds": 100000, "jitter_seconds": 7200, "seed": -1 } })");
    result = config.load();
    CHECK(result.problems.empty());
    CHECK(result.settings.metadata_variation.gps_radius_meters == 0);
    CHECK(result.settings.metadata_variation.shift_seconds == Variation::max_shift_seconds);
    CHECK(result.settings.metadata_variation.jitter_seconds == Variation::max_jitter_seconds);
    CHECK(result.settings.metadata_variation.seed == 0);

    /* Inside the range nothing is touched. */
    config.write(
        R"({ "metadata_variation": { "gps_radius_meters": 1, "shift_seconds": 86400, "jitter_seconds": 1, "seed": 2147483647 } })");
    result = config.load();
    CHECK(result.problems.empty());
    CHECK(result.settings.metadata_variation.gps_radius_meters == 1);
    CHECK(result.settings.metadata_variation.shift_seconds == 86400);
    CHECK(result.settings.metadata_variation.jitter_seconds == 1);
    CHECK(result.settings.metadata_variation.seed == 2147483647);
}

TEST_CASE("A metadata_variation that is not an object is reported and gives the defaults",
          "[config][load][variation]") {
    ConfigFile config;
    for (const char* const value : {"5", "\"gps\"", "[1, 2]", "null"}) {
        INFO("metadata_variation: " << value);
        config.write(std::format("{{ \"metadata_variation\": {}, \"theme\": \"Light\" }}", value));
        const auto result = config.load();
        CHECK(result.settings.theme == "Light");
        CHECK_FALSE(result.settings.metadata_variation.is_active());
        CHECK(result.settings.metadata_variation.seed == 0);
        REQUIRE(result.problems.size() == 1);
        CHECK(mentions(result.problems, "metadata_variation: expected an object, found "));
        CHECK(mentions(result.problems, "; using the defaults"));
    }
}
