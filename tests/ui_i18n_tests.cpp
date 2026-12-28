#include <catch2/catch_test_macros.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/ui/font_manager.hpp>
#include <aw/spoofiq/ui/labels.hpp>
#include <aw/spoofiq/ui/ui.hpp>
#include <aw/spoofiq/ui/widgets.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <cmath>
#include <cstddef>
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

/* ── The labeled widgets of include/aw/spoofiq/ui/widgets.hpp, in one headless window ── */

namespace {

/* A context with the atlas of English, built by FontManager as the application does: without
   a renderer backend nothing else builds it, and a frame asserts on an atlas that is not. */
void create_widget_context() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DeltaTime = 1.0f / 60.0f;
    io.IniFilename = nullptr;
    REQUIRE(FontManager::instance().initialize("en"));
}

/* One frame of a window `width` pixels wide and tall enough for no scrollbar, in which `draw`
   places its items as the first ones. `start` is where the first row of the content begins and
   `content` the width of the content; returned is the rectangle of the last item placed. */
struct Item {
    ImVec2 min;
    ImVec2 size;
};

template <typename Draw>
Item last_item(float width, ImVec2& start, float& content, Draw&& draw) {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(width, 800.0f);
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(width, 800.0f));
    ImGui::Begin("widgets", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
    start = ImGui::GetCursorStartPos();
    content = ImGui::GetContentRegionAvail().x;
    draw();
    const Item item{ImGui::GetItemRectMin(), ImGui::GetItemRectSize()};
    ImGui::End();
    ImGui::EndFrame();
    return item;
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

} // namespace

/* A translated label may be much longer than the English one. Each labeled widget keeps the
   label in its item while the widget keeps a usable width on the same row, and puts the label
   on a row of its own above a full-width widget otherwise. ImGui measures an item from the
   start of its label, so a widget on the first row of the window carries its label, and one
   lower down has it above. */
TEST_CASE("Labeled widgets put the label inline in a wide window and above the widget in a narrow one",
          "[ui][i18n][widgets]") {
    create_widget_context();

    char text[64] = "text";
    char lens[512] = "lens";
    float number = 1.0f;
    float scale = 1.0f;
    int integer = 1;
    double real = 2.0;

    const auto check = [](const char* widget, auto&& draw) {
        ImVec2 start;
        float content = 0.0f;

        INFO(widget << " in a wide window");
        const Item wide = last_item(1280.0f, start, content, draw);
        INFO("item " << wide.min.x << "," << wide.min.y << " " << wide.size.x << "x" << wide.size.y << " start "
                     << start.x << "," << start.y << " content " << content);
        CHECK(content > 800.0f);
        CHECK(near(wide.min.y, start.y)); // on the first row: the label is in the item
        CHECK(near(wide.min.x, start.x));
        CHECK(wide.size.y > 0.0f);

        INFO(widget << " in a narrow window");
        const Item narrow = last_item(160.0f, start, content, draw);
        INFO("item " << narrow.min.x << "," << narrow.min.y << " " << narrow.size.x << "x" << narrow.size.y << " start "
                     << start.x << "," << start.y << " content " << content);
        CHECK(content < 200.0f);
        CHECK(narrow.min.y > start.y); // below the first row: the label is above
        CHECK(near(narrow.min.x, start.x));
        CHECK(narrow.size.x >= content - 1.0f); // and the widget takes the full width (ImGui truncates it)
    };

    check("labeled_input_text",
          [&] { labeled_input_text("A label of a decent length", "w_text", text, sizeof(text)); });
    check("labeled_input_text_multiline",
          [&] { labeled_input_text_multiline("A label of a decent length", "w_lens", lens, sizeof(lens)); });
    check("labeled_input_float", [&] { labeled_input_float("A label of a decent length", "w_number", &number); });
    check("labeled_input_int", [&] { labeled_input_int("A label of a decent length", "w_integer", &integer); });
    check("labeled_input_double", [&] { labeled_input_double("A label of a decent length", "w_real", &real); });
    check("labeled_slider_int", [&] { labeled_slider_int("A label of a decent length", "w_slider", &integer, 0, 10); });
    check("labeled_slider_float",
          [&] { labeled_slider_float("A label of a decent length", "w_scale", &scale, 0.0f, 2.0f); });

    /* A checkbox wraps differently: the box stays on the first row and the label becomes a text
       item next to it, so the last item starts to the right of the box instead of at the edge. */
    bool checked = false;
    ImVec2 start;
    float content = 0.0f;
    float frame_height = 0.0f;
    const Item inline_box = last_item(1280.0f, start, content, [&] {
        labeled_checkbox("A label of a decent length", "w_checked", &checked);
        frame_height = ImGui::GetFrameHeight();
    });
    CHECK(near(inline_box.min.x, start.x));
    CHECK(near(inline_box.min.y, start.y));
    CHECK(near(inline_box.size.y, frame_height));
    CHECK(inline_box.size.x > frame_height); // the box and its text

    float line_height = 0.0f;
    const Item wrapped_label = last_item(160.0f, start, content, [&] {
        labeled_checkbox("A label of a decent length", "w_checked", &checked);
        line_height = ImGui::GetTextLineHeight();
    });
    INFO("label " << wrapped_label.min.x << "," << wrapped_label.min.y << " " << wrapped_label.size.x << "x"
                  << wrapped_label.size.y << " start " << start.x << "," << start.y << " frame " << frame_height
                  << " line " << line_height);
    CHECK(wrapped_label.min.x > start.x + frame_height); // after the box...
    CHECK(wrapped_label.min.y < start.y + frame_height); // ...on its row, not below it
    CHECK(wrapped_label.size.y >= line_height);          // a text item, wrapping as it needs
    CHECK(wrapped_label.size.x < inline_box.size.x);     // narrower than the unwrapped text
    CHECK(inline_box.size.x > frame_height * 2.0f);

    ImGui::DestroyContext();
}

/* The wrapped label is a text item of its own; the helper makes a click on it toggle the value
   like the label of an ordinary checkbox would. */
TEST_CASE("The wrapped label of a checkbox toggles it", "[ui][i18n][widgets]") {
    create_widget_context();
    ImGuiIO& io = ImGui::GetIO();

    bool checked = false;
    const auto draw_checkbox = [&] { return labeled_checkbox("A label of a decent length", "w_click", &checked); };

    float content = 0.0f;
    ImVec2 start;
    const Item label = last_item(160.0f, start, content, draw_checkbox);
    const ImVec2 center((label.min.x + label.size.x * 0.5f), (label.min.y + label.size.y * 0.5f));
    CHECK(center.y > 0.0f);

    /* The mouse arrives in one frame and the button goes down in the next: ImGui trickles
       a position change and a button event into two frames. */
    io.AddMousePosEvent(center.x, center.y);
    (void)last_item(160.0f, start, content, draw_checkbox);
    io.AddMouseButtonEvent(0, true);
    bool changed = false;
    (void)last_item(160.0f, start, content, [&] { changed = draw_checkbox(); });
    io.AddMouseButtonEvent(0, false);
    (void)last_item(160.0f, start, content, draw_checkbox);

    CHECK(changed);
    CHECK(checked);

    ImGui::DestroyContext();
}

TEST_CASE("same_line_if_fits keeps a row only while the next item fits", "[ui][i18n][widgets]") {
    create_widget_context();

    ImVec2 start;
    float content = 0.0f;
    float before = 0.0f;
    float after = 0.0f;
    (void)last_item(300.0f, start, content, [&] {
        ImGui::Text("Filters:");
        before = ImGui::GetCursorPosY();
        same_line_if_fits(20.0f);
        after = ImGui::GetCursorPosY();
        ImGui::Text("Info");
    });
    CHECK(after < before); // SameLine() brought the cursor back to the row of the text

    (void)last_item(300.0f, start, content, [&] {
        ImGui::Text("Filters:");
        before = ImGui::GetCursorPosY();
        same_line_if_fits(10000.0f);
        after = ImGui::GetCursorPosY();
        ImGui::Text("Info");
    });
    CHECK(near(after, before)); // nothing fits: the next item goes on the next row

    ImGui::DestroyContext();
}

TEST_CASE("The width helpers measure the text and nothing else", "[ui][i18n][widgets]") {
    create_widget_context();

    ImVec2 start;
    float content = 0.0f;
    (void)last_item(300.0f, start, content, [&] {
        CHECK(text_width("") == 0.0f);
        CHECK(text_width("Info") > 0.0f);
        CHECK(button_width("Info") > text_width("Info"));
        CHECK(checkbox_width("Info") > text_width("Info"));
        CHECK(hidden_label("id") == "##id");

        /* An empty label places no item: the last one is still the one before. */
        ImGui::Text("x");
        const ImVec2 before = ImGui::GetItemRectMin();
        wrapped_label("");
        CHECK(ImGui::GetItemRectMin().y == before.y);
    });

    ImGui::DestroyContext();
}
