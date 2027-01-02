#include <aw/spoofiq/ui/error_dialog.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/ui/labels.hpp>
#include <aw/spoofiq/ui/widgets.hpp>

#include <imgui.h>

#include <algorithm>
#include <string>

namespace aw::spoofiq::ui {

void ErrorDialog::show(const std::string& title, const std::string& message) {
    title_ = title;
    message_ = message;
    open_ = true;
}

bool ErrorDialog::is_open() {
    return open_;
}

void ErrorDialog::reset() {
    open_ = false;
    title_.clear();
    message_.clear();
}

void ErrorDialog::render() {
    if (!open_) return;

    /* The modal keeps one ImGui ID whatever language its title is in, so a language switch
       while it is open does not leave the old popup open behind the new one. */
    const std::string title = title_.empty() ? core::tr("error_dialog.title") : title_;
    const std::string modal_title = stable_label(title, "ErrorDialog");
    ImGui::OpenPopup(modal_title.c_str());

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal(modal_title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        /* Long paths and translated messages wrap instead of making the modal wider than the window. */
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::TextWrapped("%s", message_.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Separator();

        const std::string ok_text = core::tr("error_dialog.ok");
        const float ok_width = std::max(80.0f, button_width(ok_text));
        if (ImGui::Button(stable_label(ok_text, "error_ok").c_str(), ImVec2(ok_width, 0.0f))) {
            open_ = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

} // namespace aw::spoofiq::ui
