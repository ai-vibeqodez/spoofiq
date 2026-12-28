#include <catch2/catch_test_macros.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/ui/labels.hpp>
#include <aw/spoofiq/ui/ui.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <string>
#include <vector>

using namespace aw::spoofiq;
using namespace aw::spoofiq::core;
using namespace aw::spoofiq::ui;

namespace {

struct TabIdentity {
    ImGuiID id = 0;
    std::string label;
};

/* Render one headless frame of the root window and collect the main tab bar entries.
   Tab bars are popped from the context stack by EndTabBar(), so read them from the pool. */
std::vector<TabIdentity> render_main_tabs(UiRoot& root) {
    ImGui::NewFrame();
    root.render();

    std::vector<TabIdentity> tabs;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    for (int bar_i = 0; bar_i < g.TabBars.GetMapSize(); ++bar_i) {
        ImGuiTabBar* bar = g.TabBars.GetByIndex(bar_i);
        for (ImGuiTabItem& tab : bar->Tabs) {
            /* Stored names keep the "###id" suffix; the visible label is the text before it. */
            std::string label = ImGui::TabBarGetTabName(bar, &tab);
            tabs.push_back({tab.ID, label.substr(0, label.find("###"))});
        }
    }
    ImGui::EndFrame();
    return tabs;
}

std::vector<ImGuiID> ids_of(const std::vector<TabIdentity>& tabs) {
    std::vector<ImGuiID> ids;
    for (const auto& tab : tabs) {
        ids.push_back(tab.id);
    }
    return ids;
}

std::vector<std::string> labels_of(const std::vector<TabIdentity>& tabs) {
    std::vector<std::string> labels;
    for (const auto& tab : tabs) {
        labels.push_back(tab.label);
    }
    return labels;
}

} // namespace

/* ImGui derives widget identity from the label text. Translated labels must therefore keep a
   stable "###id" suffix, otherwise switching languages resets the selected tab and widget state. */
TEST_CASE("Main tab identities and selection survive language switches", "[ui][i18n]") {
    auto& i18n = I18n::instance();
    i18n.set_language("en");

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.IniFilename = nullptr;
    REQUIRE(FontManager::instance().initialize("en"));

    /* No panels are registered, so UiRoot only renders the tab bar and placeholder text
       without touching config.json or the event bus. */
    PanelRegistry registry;
    UiRoot root(registry);

    const auto english = render_main_tabs(root);
    REQUIRE(labels_of(english) ==
            std::vector<std::string>{"Batch Spoofer", "Presets & Devices", "Appearance", "Console"});

    ImGuiContext& g = *ImGui::GetCurrentContext();
    REQUIRE(g.TabBars.GetMapSize() == 1);
    ImGuiTabBar* bar = g.TabBars.GetByIndex(0);
    const ImGuiID appearance_tab = english[2].id;

    /* Select the Appearance tab the same way ImGuiTabItemFlags_SetSelected does. */
    bar->NextSelectedTabId = appearance_tab;
    (void)render_main_tabs(root);
    REQUIRE(bar->SelectedTabId == appearance_tab);

    for (const std::string language : {"de", "ru", "zh-CN", "ja", "ko"}) {
        i18n.set_language(language);
        const auto localized = render_main_tabs(root);
        INFO("language=" << language);
        REQUIRE(ids_of(localized) == ids_of(english));
        REQUIRE(labels_of(localized) != labels_of(english));
        REQUIRE(bar->SelectedTabId == appearance_tab);
    }

    i18n.set_language("en");
    ImGui::DestroyContext();
}

TEST_CASE("Stable labels keep translated widget text out of ImGui IDs", "[ui][i18n]") {
    const std::string english = ui::stable_label("Appearance", "tab_appearance");
    const std::string german = ui::stable_label("Darstellung", "tab_appearance");
    REQUIRE(english == "Appearance###tab_appearance");
    REQUIRE(german == "Darstellung###tab_appearance");
    /* ImGui hashes only the text after "###", so both labels resolve to the same ID. */
    REQUIRE(ImHashStr(english.c_str(), 0, 0) == ImHashStr(german.c_str(), 0, 0));
    REQUIRE(ImHashStr(english.c_str(), 0, 0) != ImHashStr("Appearance###tab_console", 0, 0));
}
