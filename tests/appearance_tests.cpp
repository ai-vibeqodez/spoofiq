/* CODE-24: the theme, accent color and UI scale saved in the config are what the first
   frame shows. ui::apply_saved_appearance() sets them with the functions the Appearance
   tab uses. ImGui needs a context for its style, but no window, no renderer and no
   frame, so all of this runs headless. */
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/ui/appearance.hpp>

#include <imgui.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string_view>

namespace {

namespace fs = std::filesystem;
namespace ui = aw::spoofiq::ui;
using aw::spoofiq::AppSettings;
using aw::spoofiq::tests::support::ScopedEnv;
using aw::spoofiq::tests::support::TempDir;

/* One ImGui context per test, gone at the end of it. It writes nothing to disk. */
class Context {
public:
    Context() {
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().LogFilename = nullptr;
    }
    ~Context() { ImGui::DestroyContext(); }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
};

const ImGuiStyle& style() {
    return ImGui::GetStyle();
}

/* Component by component. (Catch2 cannot decompose `==` on ImVec4 itself: ImGui declares
   those operators with internal linkage, which the lookup from the Catch2 templates misses.) */
bool is_color(const ImVec4& color, const float x, const float y, const float z, const float w) {
    return color.x == x && color.y == y && color.z == z && color.w == w;
}

bool same_color(const ImVec4& color, const ImVec4& other) {
    return is_color(color, other.x, other.y, other.z, other.w);
}

/* The color slots that follow the accent color, each with the alpha it is drawn with. */
struct AccentSlot {
    ImGuiCol slot;
    float alpha;
};

constexpr AccentSlot accent_slots[]{
    {ImGuiCol_Button, 0.40f},        {ImGuiCol_ButtonHovered, 0.60f}, {ImGuiCol_ButtonActive, 0.80f},
    {ImGuiCol_Header, 0.30f},        {ImGuiCol_HeaderHovered, 0.50f}, {ImGuiCol_HeaderActive, 0.70f},
    {ImGuiCol_FrameBgActive, 0.30f},
};

/* The color slots Dark and Midnight change on top of ImGui's dark palette. */
constexpr ImGuiCol themed_slots[]{ImGuiCol_WindowBg,       ImGuiCol_ChildBg, ImGuiCol_FrameBg,
                                  ImGuiCol_FrameBgHovered, ImGuiCol_TitleBg, ImGuiCol_TitleBgActive};

bool follows_accent(const int slot) {
    for (const auto& entry : accent_slots) {
        if (entry.slot == slot) {
            return true;
        }
    }
    return false;
}

bool is_themed(const int slot) {
    for (const ImGuiCol themed : themed_slots) {
        if (themed == slot) {
            return true;
        }
    }
    return false;
}

/* Settings as ConfigManager::load() reads them from a config file that has nothing but
   these keys: the appearance over the defaults. Fails the test on text that is not JSON. */
AppSettings settings_from(const std::string_view config) {
    const nlohmann::json json = nlohmann::json::parse(config, nullptr, false);
    REQUIRE_FALSE(json.is_discarded());
    return json.get<AppSettings>();
}

void check_accent(const float x, const float y, const float z) {
    for (const auto& [slot, alpha] : accent_slots) {
        INFO("color slot " << slot);
        CHECK(is_color(style().Colors[slot], x, y, z, alpha));
    }
}

} // namespace

TEST_CASE("The saved theme, accent color and UI scale are what the first frame shows", "[ui][appearance]") {
    Context context;
    /* Before anything is applied there is ImGui's own default look: not one of our themes,
       and the default scale. */
    CHECK_FALSE(is_color(style().Colors[ImGuiCol_WindowBg], 0.02f, 0.02f, 0.04f, 1.0f));
    CHECK(ImGui::GetIO().FontGlobalScale == 1.0f);

    const AppSettings settings =
        settings_from(R"({ "theme": "Midnight", "accent_color": [0.9, 0.2, 0.4], "ui_scale": 1.3 })");
    REQUIRE(settings.theme == "Midnight");

    ui::apply_saved_appearance(settings);

    /* Midnight, which used to start as Dark. */
    CHECK(is_color(style().Colors[ImGuiCol_WindowBg], 0.02f, 0.02f, 0.04f, 1.0f));
    CHECK(is_color(style().Colors[ImGuiCol_ChildBg], 0.03f, 0.03f, 0.06f, 1.0f));
    CHECK(is_color(style().Colors[ImGuiCol_FrameBg], 0.05f, 0.05f, 0.10f, 1.0f));
    CHECK(is_color(style().Colors[ImGuiCol_FrameBgHovered], 0.08f, 0.08f, 0.15f, 1.0f));
    CHECK(is_color(style().Colors[ImGuiCol_TitleBg], 0.01f, 0.01f, 0.02f, 1.0f));
    CHECK(is_color(style().Colors[ImGuiCol_TitleBgActive], 0.02f, 0.02f, 0.04f, 1.0f));

    /* The saved accent color on the controls that follow it, not the one that used to be
       hard-coded in main(). */
    check_accent(0.9f, 0.2f, 0.4f);
    CHECK_FALSE(is_color(style().Colors[ImGuiCol_Button], 0.22f, 0.74f, 0.97f, 0.40f));

    /* The saved UI scale, which nothing read before the slider moved. */
    CHECK(ImGui::GetIO().FontGlobalScale == 1.3f);

    /* The shape that goes with every theme. */
    CHECK(style().WindowRounding == 8.0f);
    CHECK(style().FrameRounding == 999.0f);
    CHECK(style().ScrollbarRounding == 999.0f);
    CHECK(style().GrabRounding == 999.0f);
    CHECK(style().TabRounding == 4.0f);
}

TEST_CASE("Dark and Light start as the Appearance tab shows them, and an unknown name looks like Dark",
          "[ui][appearance]") {
    Context context;

    /* The tab builds the themes on ImGui's own palettes: copies of them are the reference
       for every color a theme leaves alone. */
    ImGui::StyleColorsLight();
    const ImGuiStyle light = ImGui::GetStyle();
    ImGui::StyleColorsDark();
    const ImGuiStyle dark = ImGui::GetStyle();

    /* Every color that neither the theme nor the accent color changes is ImGui's. */
    const auto check_rest = [&](const ImGuiStyle& reference) {
        for (int slot = 0; slot < ImGuiCol_COUNT; ++slot) {
            if (!follows_accent(slot) && !is_themed(slot)) {
                INFO("color slot " << slot);
                CHECK(same_color(style().Colors[slot], reference.Colors[slot]));
            }
        }
    };

    SECTION("Dark, the default, with the default accent color") {
        ui::apply_saved_appearance(settings_from(R"({ "theme": "Dark" })"));

        CHECK(is_color(style().Colors[ImGuiCol_WindowBg], 0.04f, 0.05f, 0.07f, 1.0f));
        CHECK(is_color(style().Colors[ImGuiCol_ChildBg], 0.06f, 0.08f, 0.11f, 1.0f));
        CHECK(is_color(style().Colors[ImGuiCol_FrameBg], 0.09f, 0.11f, 0.17f, 1.0f));
        CHECK(is_color(style().Colors[ImGuiCol_FrameBgHovered], 0.12f, 0.16f, 0.21f, 1.0f));
        CHECK(is_color(style().Colors[ImGuiCol_TitleBg], 0.02f, 0.03f, 0.05f, 1.0f));
        CHECK(is_color(style().Colors[ImGuiCol_TitleBgActive], 0.04f, 0.05f, 0.07f, 1.0f));
        check_accent(0.22f, 0.74f, 0.97f);
        check_rest(dark);
    }

    SECTION("Light is ImGui's light palette with the accent color on its controls; it overrides no color") {
        const AppSettings settings = settings_from(R"({ "theme": "Light", "accent_color": [0.8, 0.1, 0.6] })");
        ui::apply_saved_appearance(settings);

        for (const ImGuiCol slot : themed_slots) {
            INFO("color slot " << slot);
            CHECK(same_color(style().Colors[slot], light.Colors[slot]));
        }
        check_accent(0.8f, 0.1f, 0.6f);
        check_rest(light);
    }

    SECTION("Midnight is ImGui's dark palette with backgrounds of its own") {
        ui::apply_saved_appearance(settings_from(R"({ "theme": "Midnight" })"));

        CHECK(is_color(style().Colors[ImGuiCol_WindowBg], 0.02f, 0.02f, 0.04f, 1.0f));
        check_rest(dark);
    }

    SECTION("A name that is no theme, as a hand-edited config can hold, starts as Dark") {
        ui::apply_saved_appearance(settings_from(R"({ "theme": "Solarized" })"));

        CHECK(is_color(style().Colors[ImGuiCol_WindowBg], 0.04f, 0.05f, 0.07f, 1.0f));
        CHECK(same_color(style().Colors[ImGuiCol_Text], dark.Colors[ImGuiCol_Text]));
    }

    SECTION("Settings without the keys, as on a first run, start with the defaults") {
        const AppSettings defaults;
        ui::apply_saved_appearance(defaults);

        CHECK(is_color(style().Colors[ImGuiCol_WindowBg], 0.04f, 0.05f, 0.07f, 1.0f));
        check_accent(0.22f, 0.74f, 0.97f);
        CHECK(ImGui::GetIO().FontGlobalScale == 1.0f);
    }
}

TEST_CASE("A UI scale the slider could not have set is brought back into its range", "[ui][appearance]") {
    Context context;
    const float smallest = ui::min_ui_scale;
    const float largest = ui::max_ui_scale;
    CHECK(smallest == 0.8f);
    CHECK(largest == 1.5f);

    const struct {
        const char* name;
        const char* config;
        float expected;
    } cases[]{
        {"the smallest the slider offers", R"({ "ui_scale": 0.8 })", smallest},
        {"the largest the slider offers", R"({ "ui_scale": 1.5 })", largest},
        {"zero, which would make the text invisible", R"({ "ui_scale": 0 })", smallest},
        {"negative", R"({ "ui_scale": -2 })", smallest},
        {"far too large", R"({ "ui_scale": 9 })", largest},
        {"more than a float can hold", R"({ "ui_scale": 1e39 })", 1.0f},
    };
    for (const auto& item : cases) {
        INFO(item.name);
        ui::apply_saved_appearance(settings_from(item.config));
        CHECK(ImGui::GetIO().FontGlobalScale == item.expected);
    }
}

TEST_CASE("The look of the last session comes from the config file", "[ui][appearance][config]") {
    Context context;
    /* A config file of its own: the real one is not touched. */
    TempDir home("appearance");
    const ScopedEnv env = ScopedEnv::config_home(home.path());
    const fs::path config = aw::spoofiq::ConfigManager::get_config_path();
    fs::create_directories(config.parent_path());
    {
        std::ofstream out(config, std::ios::binary);
        out << R"({ "theme": "Midnight", "accent_color": [0.1, 0.8, 0.3], "ui_scale": 0.9 })";
        REQUIRE(out.good());
    }

    const aw::spoofiq::ConfigLoadResult loaded = aw::spoofiq::ConfigManager::load();
    REQUIRE(loaded.problems.empty());
    ui::apply_saved_appearance(loaded.settings);

    CHECK(is_color(style().Colors[ImGuiCol_WindowBg], 0.02f, 0.02f, 0.04f, 1.0f));
    CHECK(is_color(style().Colors[ImGuiCol_Button], 0.1f, 0.8f, 0.3f, 0.40f));
    CHECK(ImGui::GetIO().FontGlobalScale == 0.9f);
}
