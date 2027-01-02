/* F-4: the input of the batch panel without a window. The panel is drawn into an ImGui
   context frame by frame, its buttons are pressed through their ImGui IDs, the folder dialog
   is a scripted stand-in for the FolderPicker interface (the real one needs a display and is
   never opened here) and the paths of a drop go in through the same apply_drop() that UiRoot
   calls. The classification itself is tested in tests/dropped_input_tests.cpp. Every case starts
   with the state the application keeps in statics as at startup (tests/ui_test_support.hpp): the
   notice of the case about a computer without a folder dialog stays open, and is closed again
   before the next case. */
#include <catch2/catch_test_macros.hpp>

#include "ui_test_support.hpp"

#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/proc/batch_orchestrator.hpp>
#include <aw/spoofiq/proc/task_executor.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/ui/dropped_input.hpp>
#include <aw/spoofiq/ui/error_dialog.hpp>
#include <aw/spoofiq/ui/folder_picker.hpp>
#include <aw/spoofiq/ui/panels/batch_spoofer_panel.hpp>
#include <aw/spoofiq/ui/ui.hpp>
#include <aw/spoofiq/ui/widgets.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include <cfloat>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using aw::spoofiq::core::tr;
using aw::spoofiq::core::tr_format;
using aw::spoofiq::proc::BatchOrchestrator;
using aw::spoofiq::proc::TaskExecutor;
using aw::spoofiq::tests::support::Format;
using aw::spoofiq::tests::support::list_files;
using aw::spoofiq::tests::support::output_name;
using aw::spoofiq::tests::support::ScopedEnv;
using aw::spoofiq::tests::support::TempDir;
using aw::spoofiq::tests::support::width_of;
using aw::spoofiq::tests::support::write_image;
using aw::spoofiq::ui::AppContext;
using aw::spoofiq::ui::BatchSpooferPanel;
using aw::spoofiq::ui::classify_dropped_paths;
using aw::spoofiq::ui::DroppedInput;
using aw::spoofiq::ui::FolderPick;
using aw::spoofiq::ui::FolderPicker;
using aw::spoofiq::ui::path_from_utf8;
using aw::spoofiq::ui::utf8_from_path;

/* The folder dialog as the panel asks for it: the test says what it answers. */
class ScriptedPicker final : public FolderPicker {
public:
    [[nodiscard]] FolderPick pick_folder(std::string_view title, const fs::path& start_folder) const override {
        ++calls;
        last_title = title;
        last_start = start_folder;
        return next;
    }

    FolderPick next;                // what the next call returns
    mutable int calls = 0;          // how often the dialog was opened
    mutable std::string last_title; // and what it was asked
    mutable fs::path last_start;
};

FolderPick chosen(fs::path folder) {
    FolderPick pick;
    pick.status = FolderPick::Status::chosen;
    pick.folder = std::move(folder);
    pick.detail = "scripted";
    return pick;
}

/* init() at the start of a test that starts a batch, shutdown() at its end. */
struct ExecutorScope {
    ExecutorScope() { TaskExecutor::init(); }
    ~ExecutorScope() { static_cast<void>(TaskExecutor::shutdown(5s)); }
    ExecutorScope(const ExecutorScope&) = delete;
    ExecutorScope& operator=(const ExecutorScope&) = delete;
};

/* An ImGui context with the atlas of English, as the application builds it. The display is
    1024 tall, as the window of the harness: the whole panel fits, and ImGui does not press a
    button that is scrolled out of view. */
struct ImGuiScope : aw::spoofiq::tests::support::HeadlessUi {
    ImGuiScope()
        : HeadlessUi(ImVec2(1280.0f, 1024.0f)) {}
};

DroppedInput drop(const std::vector<fs::path>& paths) {
    return classify_dropped_paths(paths);
}

std::vector<std::string> names(const std::vector<fs::path>& paths) {
    std::vector<std::string> result;
    for (const fs::path& path : paths) {
        result.push_back(path.filename().string());
    }
    return result;
}

/* `count` images named photo_00 .. photo_(count-1) in a new folder. */
fs::path make_folder(const fs::path& folder, int count) {
    fs::create_directories(folder);
    for (int i = 0; i < count; ++i) {
        write_image(folder / std::format("photo_{:02d}.jpg", i), i);
    }
    return folder;
}

struct Loose {
    fs::path jpg; // width 21: tag 1
    fs::path png; // width 22: tag 2
    fs::path tif;
    fs::path txt;
};

Loose make_loose(const fs::path& folder) {
    fs::create_directories(folder);
    Loose files;
    files.jpg = folder / "x.jpg";
    files.png = folder / "y.png";
    files.tif = folder / "scan.tif";
    files.txt = folder / "notes.txt";
    write_image(files.jpg, 1);
    write_image(files.png, 2, Format::png);
    {
        std::ofstream out(files.tif, std::ios::binary);
        out << "not a tiff";
    }
    {
        std::ofstream out(files.txt, std::ios::binary);
        out << "not an image";
    }
    return files;
}

/* The panel in a window of its own, one frame at a time. The window is tall enough for the
   whole panel: ImGui does not press a button that is scrolled out of view. */
class PanelHarness {
public:
    PanelHarness(AppContext& context, std::shared_ptr<const FolderPicker> picker, float window_width = 1280.0f)
        : panel(std::make_shared<BatchSpooferPanel>(context, std::move(picker))),
          width(window_width) {}

    std::shared_ptr<BatchSpooferPanel> panel;
    ImGuiID start_id = 0;
    ImGuiID clear_id = 0;
    ImGuiID browse_id = 0;
    ImGuiID field_id = 0;
    float content_left = 0.0f; // where the panel begins, as drawn by the last frame
    float content_top = 0.0f;
    float content_right = 0.0f;
    float browse_width = 0.0f; // what button_width() says for the Browse button

    void render_frame() {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(width, 1024.0f));
        ImGui::Begin("batch", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoCollapse);
        /* The frame padding the application gives its main window (src/ui/ui.cpp). */
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 8.0f));
        content_left = ImGui::GetCursorScreenPos().x;
        content_top = ImGui::GetCursorScreenPos().y;
        content_right = content_left + ImGui::GetContentRegionAvail().x;
        browse_width = aw::spoofiq::ui::button_width(tr("batch.browse"));
        panel->render();
        ImGui::PopStyleVar();
        /* The same ID stack the widgets were drawn in: what each of them was hashed with. */
        start_id = ImGui::GetID("###batch_start_button");
        clear_id = ImGui::GetID("###batch_dropped_clear");
        browse_id = ImGui::GetID("###batch_browse");
        field_id = ImGui::GetID("##input_folder");
        ImGui::End();
        ImGui::EndFrame();
    }

    /* A click on the button with that ImGui ID: queued here, pressed in the next frame. */
    void click(ImGuiID id) {
        ImGui::ActivateItemByID(id);
        render_frame();
    }

    /* Where the vertical line x crosses the item `id`, as the middle of the stretch over
       which the mouse pointer there hovers it; nullopt when the line misses the item. */
    std::optional<float> row_center(float x, ImGuiID id) {
        ImGuiIO& io = ImGui::GetIO();
        float first = -1.0f;
        float last = -1.0f;
        for (float y = content_top; y < content_top + 400.0f; y += 2.0f) {
            io.AddMousePosEvent(x, y);
            render_frame(); // the pointer arrives in one frame, the hover is known in the next
            render_frame();
            if (GImGui->HoveredId == id) {
                if (first < 0.0f) {
                    first = y;
                }
                last = y;
            } else if (first >= 0.0f) {
                break;
            }
        }
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); // the pointer leaves the window again
        render_frame();
        if (first < 0.0f) {
            return std::nullopt;
        }
        return (first + last) * 0.5f;
    }

    /* Frames until the panel is no longer processing, or the timeout. */
    bool wait_for_batch() {
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        for (;;) {
            render_frame(); // drains the events of the batch, once per frame as the application does
            if (!panel->processing() || std::chrono::steady_clock::now() > deadline) {
                return !panel->processing();
            }
            std::this_thread::sleep_for(1ms);
        }
    }

private:
    float width;
};

} // namespace

TEST_CASE("Dropped files replace the folder scan until they are cleared or a folder is chosen",
          "[ui][batch-panel][drop]") {
    TempDir dir("panel_drop");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    ImGuiScope imgui;

    const fs::path a = make_folder(dir.path() / "a", 5);
    const fs::path b = make_folder(dir.path() / "b", 3);
    const Loose loose = make_loose(dir.path() / "loose");
    const std::string a_text = utf8_from_path(a);
    const std::string b_text = utf8_from_path(b);

    AppContext context;
    context.settings().last_input_directory = a_text;
    const auto picker = std::make_shared<ScriptedPicker>();
    PanelHarness harness(context, picker);
    BatchSpooferPanel& panel = *harness.panel;

    harness.render_frame();
    CHECK(panel.input_folder() == a_text);
    CHECK_FALSE(panel.uses_dropped_files());
    CHECK(panel.input_count() == 5);

    /* Files dropped: exactly those, and the field is left as it was (it is ignored meanwhile). */
    panel.apply_drop(drop({loose.jpg, loose.txt, loose.png, loose.tif}));
    CHECK(panel.uses_dropped_files());
    CHECK(names(panel.dropped_files()) == std::vector<std::string>{"x.jpg", "y.png"});
    CHECK(panel.dropped_unsupported_count() == 2);
    CHECK(panel.input_count() == 2);
    CHECK(panel.input_folder() == a_text);
    harness.render_frame(); // draws the row with the count and the Clear button

    /* Clear: back to the folder in the field. */
    harness.click(harness.clear_id);
    CHECK_FALSE(panel.uses_dropped_files());
    CHECK(panel.dropped_unsupported_count() == 0);
    CHECK(panel.input_folder() == a_text);
    CHECK(panel.input_count() == 5);

    /* Dropped again, then a folder chosen in the dialog: the folder wins, and the dialog
       started from the folder that was in the field. */
    panel.apply_drop(drop({loose.jpg}));
    REQUIRE(panel.uses_dropped_files());
    picker->next = chosen(b);
    harness.click(harness.browse_id);
    REQUIRE(picker->calls == 1);
    CHECK(picker->last_title == tr("batch.folder_dialog_title"));
    CHECK(picker->last_start == a);
    CHECK_FALSE(panel.uses_dropped_files());
    CHECK(panel.input_folder() == b_text);
    CHECK(panel.input_count() == 3);
    CHECK(context.settings().last_input_directory == b_text);

    /* Dropped again, then a folder dropped: the folder wins too. */
    panel.apply_drop(drop({loose.png}));
    REQUIRE(panel.uses_dropped_files());
    panel.apply_drop(drop({a}));
    CHECK_FALSE(panel.uses_dropped_files());
    CHECK(panel.input_folder() == a_text);
    CHECK(panel.input_count() == 5);

    /* A drop with nothing usable changes nothing and says what was wrong with it. */
    panel.apply_drop(drop({loose.tif, loose.txt}));
    CHECK(panel.input_folder() == a_text);
    CHECK(panel.input_count() == 5);
    CHECK(panel.status_message() ==
          tr_format("batch.dropped_unsupported_note", 2, BatchOrchestrator::supported_extensions_text()));

    harness.render_frame();
    CHECK_FALSE(aw::spoofiq::ui::ErrorDialog::is_open());
}

TEST_CASE("The Browse button opens the folder dialog and writes the chosen folder into the field",
          "[ui][batch-panel][dialog]") {
    TempDir dir("panel_browse");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    ImGuiScope imgui;

    const fs::path a = make_folder(dir.path() / "a", 2);
    const fs::path b = make_folder(dir.path() / "b", 3);
    const std::string a_text = utf8_from_path(a);
    const std::string b_text = utf8_from_path(b);

    AppContext context;
    context.settings().last_input_directory = a_text;
    const auto picker = std::make_shared<ScriptedPicker>();
    PanelHarness harness(context, picker);
    BatchSpooferPanel& panel = *harness.panel;
    harness.render_frame();

    /* Closed without a choice: nothing changes, and nothing is said. */
    picker->next = FolderPick{}; // cancelled
    harness.click(harness.browse_id);
    REQUIRE(picker->calls == 1);
    CHECK(picker->last_title == tr("batch.folder_dialog_title"));
    CHECK(picker->last_start == a);
    CHECK(panel.input_folder() == a_text);
    CHECK(panel.input_count() == 2);
    CHECK_FALSE(aw::spoofiq::ui::ErrorDialog::is_open());

    /* A folder chosen: the field, the setting and the count follow. */
    picker->next = chosen(b);
    harness.click(harness.browse_id);
    REQUIRE(picker->calls == 2);
    CHECK(panel.input_folder() == b_text);
    CHECK(panel.input_count() == 3);
    harness.render_frame(); // saves the settings, as the end of a frame does
    const auto reloaded = aw::spoofiq::ConfigManager::load();
    CHECK(reloaded.settings.last_input_directory == b_text);

    /* The dialog opens on what the field holds. */
    picker->next = FolderPick{};
    harness.click(harness.browse_id);
    CHECK(picker->last_start == path_from_utf8(b_text));
}

TEST_CASE("Start processes the dropped files and writes next to them, not into the folder of the field",
          "[ui][batch-panel][batch][async]") {
    ExecutorScope executor;
    TempDir dir("panel_drop_start");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    ImGuiScope imgui;

    const fs::path a = make_folder(dir.path() / "a", 5);
    const Loose loose = make_loose(dir.path() / "loose");

    AppContext context;
    context.settings().last_input_directory = utf8_from_path(a);
    PanelHarness harness(context, std::make_shared<ScriptedPicker>());
    BatchSpooferPanel& panel = *harness.panel;

    panel.apply_drop(drop({loose.png, loose.tif, loose.jpg}));
    REQUIRE(panel.uses_dropped_files());
    REQUIRE(panel.input_count() == 2);
    harness.render_frame();

    /* START: the two images of the drop, not the five of the folder in the field. */
    harness.click(harness.start_id);
    CHECK(panel.processing());
    REQUIRE(harness.wait_for_batch());
    CHECK(panel.status_message() == tr_format("batch.status_complete", 2));

    /* Written next to the dropped files, in name order; the unsupported TIFF is left alone. */
    CHECK(list_files(loose.jpg.parent_path()) ==
          std::vector<std::string>{"IMG_0001.jpg", "IMG_0002.jpg", "notes.txt", "scan.tif", "x.jpg", "y.png"});
    CHECK(width_of(loose.jpg.parent_path() / output_name(1)) == 21);
    CHECK(width_of(loose.jpg.parent_path() / output_name(2)) == 22);
    CHECK(list_files(a).size() == 5); // the folder of the field: untouched

    /* The drop is still the input afterwards: starting again does not read the outputs. */
    CHECK(panel.uses_dropped_files());
    CHECK(panel.input_count() == 2);
    CHECK(panel.input_folder() == utf8_from_path(a)); // the field never changed

    /* Where the last batch read from is where the next start begins. */
    harness.render_frame();
    const auto reloaded = aw::spoofiq::ConfigManager::load();
    CHECK(reloaded.settings.last_input_directory == utf8_from_path(loose.jpg.parent_path()));
}

TEST_CASE("UiRoot hands what was dropped onto the window to the batch panel between two frames",
          "[ui][drop][batch-panel]") {
    TempDir dir("panel_uiroot");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    ImGuiScope imgui;

    const fs::path a = make_folder(dir.path() / "a", 2);
    const Loose loose = make_loose(dir.path() / "loose");
    const std::string b_text = utf8_from_path(make_folder(dir.path() / "b", 3));

    AppContext context;
    context.settings().last_input_directory = utf8_from_path(a);
    aw::spoofiq::PanelRegistry registry;
    const auto panel = std::make_shared<BatchSpooferPanel>(context, std::make_shared<ScriptedPicker>());
    registry.register_panel(panel);
    aw::spoofiq::UiRoot root(registry);

    const auto frame = [&] {
        ImGui::NewFrame();
        root.render();
        ImGui::EndFrame();
    };

    frame(); // the Batch tab, with the panel in it
    CHECK_FALSE(panel->uses_dropped_files());
    CHECK(panel->input_count() == 2);

    /* What GLFW's drop callback hands over: UTF-8 strings, a count. Nothing happens to the
       panel until the next frame starts. */
    const std::string x = utf8_from_path(loose.jpg);
    const std::string y = utf8_from_path(loose.png);
    const std::string tif = utf8_from_path(loose.tif);
    const char* paths[]{x.c_str(), tif.c_str(), y.c_str()};
    root.queue_dropped_paths(paths, 3);
    CHECK_FALSE(panel->uses_dropped_files());

    frame();
    CHECK(panel->uses_dropped_files());
    CHECK(names(panel->dropped_files()) == std::vector<std::string>{"x.jpg", "y.png"});
    CHECK(panel->dropped_unsupported_count() == 1);
    CHECK(panel->input_count() == 2);

    /* A folder dropped afterwards replaces the list. */
    const char* folder[]{b_text.c_str()};
    root.queue_dropped_paths(folder, 1);
    frame();
    CHECK_FALSE(panel->uses_dropped_files());
    CHECK(panel->input_folder() == b_text);
    CHECK(panel->input_count() == 3);

    /* A queue that is empty costs a frame nothing, and a null array is not a drop. */
    root.queue_dropped_paths(nullptr, 0);
    frame();
    CHECK(panel->input_folder() == b_text);
}

TEST_CASE("The Browse button sits on the row of the folder field in a wide window and below it in a narrow one",
          "[ui][batch-panel][layout]") {
    TempDir dir("panel_layout");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    ImGuiScope imgui;
    AppContext context;

    /* Wide: the field gives up the width of the button, and the button takes the end of the row. */
    PanelHarness wide(context, std::make_shared<ScriptedPicker>(), 1280.0f);
    wide.render_frame();
    const std::optional<float> field = wide.row_center(wide.content_left + 100.0f, wide.field_id);
    const std::optional<float> button = wide.row_center(wide.content_right - wide.browse_width * 0.5f, wide.browse_id);
    REQUIRE(field.has_value());
    REQUIRE(button.has_value());
    CHECK(std::abs(*button - *field) < 1.0f);

    /* Narrow: no usable width is left next to the button, so it goes below the field. */
    PanelHarness narrow(context, std::make_shared<ScriptedPicker>(), 240.0f);
    narrow.render_frame();
    const std::optional<float> narrow_field = narrow.row_center(narrow.content_left + 40.0f, narrow.field_id);
    const std::optional<float> narrow_button =
        narrow.row_center(narrow.content_left + narrow.browse_width * 0.5f, narrow.browse_id);
    REQUIRE(narrow_field.has_value());
    REQUIRE(narrow_button.has_value());
    CHECK(*narrow_button - *narrow_field > 20.0f);
}

TEST_CASE("The dialog gets a title and a start folder it can take literally", "[ui][dialog]") {
    using aw::spoofiq::ui::dialog_safe_title;
    using aw::spoofiq::ui::is_dialog_safe_path;

    CHECK(dialog_safe_title("Select the input folder") == "Select the input folder");
    CHECK(dialog_safe_title("") == "");
    /* Quotes and backticks tinyfiledialogs refuses, $ and backslash a shell would read inside
       its double quotes, a line break no dialog needs: all gone, the words kept. */
    CHECK(dialog_safe_title("Say \"hi\" to `sh`, it's $5 \\ 2\nlines") == "Say hi to sh, its 5  2lines");

    TempDir dir("dialog_path");
    const fs::path plain = dir.path() / "plain folder_1.2-x";
    const fs::path other_script = dir.path() / path_from_utf8("Bilder/Urlaub caf\xC3\xA9");
    REQUIRE(fs::create_directories(plain));
    REQUIRE(fs::create_directories(other_script));
    CHECK(is_dialog_safe_path(plain));
    CHECK(is_dialog_safe_path(other_script)); // UTF-8 bytes are not shell syntax

    CHECK_FALSE(is_dialog_safe_path(fs::path{}));
    CHECK_FALSE(is_dialog_safe_path(dir.path() / "not there"));
    const fs::path file = dir.path() / "file.txt";
    {
        std::ofstream out(file, std::ios::binary);
        out << "x";
    }
    CHECK_FALSE(is_dialog_safe_path(file)); // not a folder
    /* Taken literally inside the double quotes of a command line: spaces, parentheses, a
       semicolon, an ampersand, a tilde (the short names of Windows have one). */
    const fs::path punctuation = dir.path() / "plain (1) ~ backup; v2&x";
    REQUIRE(fs::create_directories(punctuation));
    CHECK(is_dialog_safe_path(punctuation));

    for (const char* name : {"it's", "a$b", "tick`mark"}) {
        const fs::path tricky = dir.path() / name;
        REQUIRE(fs::create_directories(tricky));
        INFO(name);
        CHECK_FALSE(is_dialog_safe_path(tricky)); // not handed to a command line unescaped
    }
}

TEST_CASE("Without a folder dialog on the computer the Browse button says so and changes nothing",
          "[ui][batch-panel][dialog]") {
    TempDir dir("panel_nodialog");
    const auto env = ScopedEnv::config_home(dir.path());
    aw::spoofiq::Logger::init();
    ImGuiScope imgui;

    const fs::path a = make_folder(dir.path() / "a", 2);
    const std::string a_text = utf8_from_path(a);

    AppContext context;
    context.settings().last_input_directory = a_text;
    const auto picker = std::make_shared<ScriptedPicker>();
    PanelHarness harness(context, picker);
    BatchSpooferPanel& panel = *harness.panel;
    harness.render_frame();
    REQUIRE_FALSE(aw::spoofiq::ui::ErrorDialog::is_open());

    picker->next.status = FolderPick::Status::unavailable;
    picker->next.detail = "basicinput";
    harness.click(harness.browse_id);
    CHECK(picker->calls == 1);
    CHECK(panel.input_folder() == a_text);
    CHECK(panel.input_count() == 2);
    CHECK(aw::spoofiq::ui::ErrorDialog::is_open()); // the typed path still works
}

/* The notice of a missing folder dialog stays open until OK is pressed, in the application as
    in the case above, and nothing in the interface closes it without a frame. ErrorDialog::reset()
    does: the scopes of tests/ui_test_support.hpp call it before and after a case, and this is
    what it does. */
TEST_CASE("ErrorDialog::reset closes the notice and forgets it, without a frame", "[ui][dialog]") {
    using aw::spoofiq::ui::ErrorDialog;
    const aw::spoofiq::tests::support::SharedStateScope state;

    REQUIRE_FALSE(ErrorDialog::is_open());
    ErrorDialog::reset(); // nothing open: nothing happens
    CHECK_FALSE(ErrorDialog::is_open());

    ErrorDialog::show("A title", "A message");
    REQUIRE(ErrorDialog::is_open());
    ErrorDialog::reset();
    CHECK_FALSE(ErrorDialog::is_open());
}
