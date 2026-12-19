#include <aw/spoofiq/ui/ui.hpp>
#include <aw/spoofiq/ui/labels.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/ui/panels/console_panel.hpp>
#include <aw/spoofiq/ui/error_dialog.hpp>

#include <imgui.h>

namespace aw::spoofiq {

UiRoot::UiRoot(PanelRegistry& registry)
    : registry_(registry) {}

void UiRoot::render() {
    using core::tr;
    using core::tr_format;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDecoration |
                                    ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoBringToFrontOnFocus |
                                    ImGuiWindowFlags_NoNavFocus;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    if (ImGui::Begin("##MainWindow", nullptr, window_flags)) {
        ImGui::PopStyleVar(3);

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 16.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 8.0f));

        ImGui::PushFont(ImGui::GetFont());
        ImGui::TextUnformatted("spoofiq");
        ImGui::SameLine();
        ImGui::TextDisabled("—");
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

            int console_unread = 0;
            if (auto console_panel = registry_.get_panel(PanelId::Console)) {
                if (auto* cp = dynamic_cast<aw::spoofiq::ui::ConsolePanel*>(console_panel.get())) {
                    console_unread = cp->get_unread_count();
                }
            }

            const std::string console_label = ui::stable_label(
                console_unread > 0
                    ? tr_format("tab.console_unread", console_unread)
                    : tr("tab.console"),
                "tab_console");

            if (ImGui::BeginTabItem(console_label.c_str())) {
                if (auto console_panel = registry_.get_panel(PanelId::Console)) {
                    if (auto* cp = dynamic_cast<aw::spoofiq::ui::ConsolePanel*>(console_panel.get())) {
                        cp->mark_read();
                    }
                    console_panel->render();
                } else {
                    ImGui::TextWrapped("%s", tr("panel.console.not_registered").c_str());
                }
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }

        ImGui::PopStyleVar(2);
    } else {
        ImGui::PopStyleVar(3);
    }
    ImGui::End();

    ui::ErrorDialog::render();
}

} // namespace aw::spoofiq
