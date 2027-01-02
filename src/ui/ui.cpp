#include <aw/spoofiq/ui/ui.hpp>
#include <aw/spoofiq/ui/labels.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/ui/dropped_input.hpp>
#include <aw/spoofiq/ui/panels/batch_spoofer_panel.hpp>
#include <aw/spoofiq/ui/panels/console_panel.hpp>
#include <aw/spoofiq/ui/error_dialog.hpp>

#include <imgui.h>

namespace aw::spoofiq {

/* The tabs are looked up by ID, never by their translated name. The tab labels carry a
   stable "###id" (ui::stable_label) so that the selected tab survives a language switch:
   ImGui derives a tab's identity from its label. */

UiRoot::UiRoot(PanelRegistry& registry)
    : registry_(registry) {}

void UiRoot::queue_dropped_paths(const char* const* utf8_paths, std::size_t count) {
    for (std::size_t i = 0; utf8_paths != nullptr && i < count; ++i) {
        if (utf8_paths[i] != nullptr) {
            queued_drops_.emplace_back(utf8_paths[i]);
        }
    }
}

void UiRoot::deliver_dropped_paths() {
    if (queued_drops_.empty()) {
        return;
    }
    std::vector<std::filesystem::path> paths;
    paths.reserve(queued_drops_.size());
    for (const std::string& utf8 : queued_drops_) {
        paths.push_back(ui::path_from_utf8(utf8));
    }
    queued_drops_.clear();

    /* The batch input is what a drop is for. Without the panel the paths are dropped with a
       line in the log, as they would be on a window that has nothing to drop onto. */
    auto* batch = dynamic_cast<ui::BatchSpooferPanel*>(registry_.get_panel(PanelId::BatchSpoofer).get());
    if (batch == nullptr) {
        Logger::info("Paths dropped onto the window, but there is no Batch Spoofer panel to give them to");
        return;
    }
    batch->apply_drop(ui::classify_dropped_paths(paths));
}

void UiRoot::render() {
    using core::tr;
    using core::tr_format;

    /* Before anything is drawn: what a drop brought goes into the panel's state here, between
       two frames, never while a panel is being drawn. */
    deliver_dropped_paths();

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    /* No decoration but the scrollbar: a tab taller than the window (the Batch Spoofer tab at
       900x640; at 1280x720 with its text at 130 %, or with two of its optional rows on show, the
       subfolder field and the manual start index) is seen to continue below the edge, and the
       wheel is not the only way down. The bar is shown by ImGui only then; it takes the outer
       14 px of the padding of the window, and the content ends before it. */
    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                    ImGuiWindowFlags_NoNavFocus;

    /* Begin() locks the padding of a window to the style it sees at that moment, so the 16 px
       that the content keeps from the border of the window are pushed before it. They stay
       pushed while the content is drawn, because the windows begun inside read them as well:
       the framed lists of the Presets tab, the popups of the combos. The error dialog is drawn
       after the last pop, with the padding of the theme, as before. Rounding and border size
       are read for this window's Begin() alone (a child window and a popup have their own of
       each), so they are pushed last and popped first, two off the top of the stack. */
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 16.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##MainWindow", nullptr, window_flags)) {
        ImGui::PopStyleVar(2);

        /* The text of a frame keeps 12 px from its sides and 6 px from its top and bottom, in
           every tab and in the windows begun inside this one. Until CODE-30 it was 8 px: a frame
           was 32 px tall, and with the blank lines before the section titles of the Batch Spoofer
           tab (src/ui/panels/batch_spoofer_panel.cpp) the tab did not fit the 1280x720 window. */
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 6.0f));

        ImGui::PushFont(ImGui::GetFont());
        ImGui::Text("spoofiq");
        ImGui::SameLine();
        /* ASCII only: without a font of its own the interface falls back to ImGui's default
           font (ProggyClean), which has no glyph for an em dash and draws '?' for it. */
        ImGui::TextDisabled("-");
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("app.subtitle").c_str());
        ImGui::PopFont();

        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::BeginTabBar("MainTabs", ImGuiTabBarFlags_None)) {
            const std::string batch_tab = ui::stable_label(tr("tab.batch_spoofer"), "tab_batch_spoofer");
            if (ImGui::BeginTabItem(batch_tab.c_str())) {
                if (auto panel = registry_.get_panel(PanelId::BatchSpoofer)) {
                    panel->render();
                }
                ImGui::EndTabItem();
            }

            const std::string presets_tab = ui::stable_label(tr("tab.presets_devices"), "tab_presets_devices");
            if (ImGui::BeginTabItem(presets_tab.c_str())) {
                if (auto presets_panel = registry_.get_panel(PanelId::PresetsDevices)) {
                    presets_panel->render();
                } else {
                    ImGui::TextWrapped("%s", tr("panel.presets.not_registered").c_str());
                }
                ImGui::EndTabItem();
            }

            const std::string appearance_tab = ui::stable_label(tr("tab.appearance"), "tab_appearance");
            if (ImGui::BeginTabItem(appearance_tab.c_str())) {
                if (auto appearance_panel = registry_.get_panel(PanelId::Appearance)) {
                    appearance_panel->render();
                } else {
                    ImGui::TextWrapped("%s", tr("panel.appearance.not_registered").c_str());
                }
                ImGui::EndTabItem();
            }

            /* Pump the console before its tab is drawn: events arrive on pool threads and are
                only turned into log lines here, so the unread count is current even when the tab
                is not the active one. */
            ui::ConsolePanel* console = nullptr;
            if (auto console_panel = registry_.get_panel(PanelId::Console)) {
                console = dynamic_cast<ui::ConsolePanel*>(console_panel.get());
                if (console) {
                    console->pump();
                }
            }

            const int console_unread = console ? console->get_unread_count() : 0;
            const std::string console_text =
                console_unread > 0 ? tr_format("tab.console_unread", console_unread) : tr("tab.console");
            const std::string console_label = ui::stable_label(console_text, "tab_console");

            if (ImGui::BeginTabItem(console_label.c_str())) {
                if (auto console_panel = registry_.get_panel(PanelId::Console)) {
                    if (console) {
                        console->mark_read();
                    }
                    console_panel->render();
                } else {
                    ImGui::TextWrapped("%s", tr("panel.console.not_registered").c_str());
                }
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }

        ImGui::PopStyleVar();
    } else {
        ImGui::PopStyleVar(2);
    }
    ImGui::End();
    ImGui::PopStyleVar();

    ui::ErrorDialog::render();
}

} // namespace aw::spoofiq
