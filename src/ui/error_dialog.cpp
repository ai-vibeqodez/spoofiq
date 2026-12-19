#include <aw/spoofiq/ui/error_dialog.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <imgui.h>
#include <algorithm>

namespace aw::spoofiq::ui {

void ErrorDialog::show(const std::string& title, const std::string& message) {
    title_ = title;
    message_ = message;
    open_ = true;
}

bool ErrorDialog::is_open() {
    return open_;
}

void ErrorDialog::render() {
    if (!open_) return;

    const std::string title = title_.empty() ? core::tr("error_dialog.title") : title_;
    ImGui::OpenPopup(title.c_str());
    
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        ImGui::TextWrapped("%s", message_.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Separator();
        
        const std::string ok_label = core::tr("error_dialog.ok");
        const float ok_width = std::max(
            80.0f,
            ImGui::CalcTextSize(ok_label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f + 16.0f);
        if (ImGui::Button(ok_label.c_str(), ImVec2(ok_width, 0))) {
            open_ = false;
            ImGui::CloseCurrentPopup();
        }
        
        ImGui::EndPopup();
    }
}

} // namespace aw::spoofiq::ui
