#ifndef AW_SPOOFIQ_UI_WIDGETS_HPP
#define AW_SPOOFIQ_UI_WIDGETS_HPP

#include <aw/spoofiq/ui/labels.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

namespace aw::spoofiq::ui {

inline float text_width(std::string_view text) {
    if (text.empty()) {
        return 0.0f;
    }
    return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;
}

inline std::string hidden_label(std::string_view id) {
    std::string result = "##";
    result.append(id);
    return result;
}

inline void wrapped_label(std::string_view label) {
    if (label.empty()) {
        return;
    }
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(label.data(), label.data() + label.size());
    ImGui::PopTextWrapPos();
}

inline float checkbox_width(std::string_view label) {
    return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + text_width(label);
}

inline float button_width(std::string_view label) {
    return text_width(label) + ImGui::GetStyle().FramePadding.x * 2.0f + 2.0f;
}

/// Place the next item on the same row only when it fits within the content area.
inline void same_line_if_fits(float next_item_width) {
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float content_right =
        ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (ImGui::GetItemRectMax().x + spacing + next_item_width <= content_right) {
        ImGui::SameLine();
    }
}

/// Render a label inline when the widget can keep a usable width; otherwise
/// wrap the label above a full-width widget so long translations never clip.
inline bool can_inline_label(std::string_view label, float min_widget_width) {
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    return ImGui::GetContentRegionAvail().x - text_width(label) - spacing >= min_widget_width;
}

inline float inline_widget_width(std::string_view label, float min_widget_width) {
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    return std::max(min_widget_width,
                    ImGui::GetContentRegionAvail().x - text_width(label) - spacing);
}

inline bool labeled_checkbox(std::string_view label, std::string_view id, bool* value) {
    if (!can_inline_label(label, ImGui::GetFrameHeight())) {
        const bool changed = ImGui::Checkbox(hidden_label(id).c_str(), value);
        ImGui::SameLine();
        wrapped_label(label);
        return changed;
    }
    const std::string full_label = stable_label(std::string(label), id);
    return ImGui::Checkbox(full_label.c_str(), value);
}

inline bool labeled_input_text(std::string_view label,
                               std::string_view id,
                               char* buffer,
                               std::size_t buffer_size) {
    constexpr float kMinWidgetWidth = 120.0f;
    if (can_inline_label(label, kMinWidgetWidth)) {
        ImGui::SetNextItemWidth(inline_widget_width(label, kMinWidgetWidth));
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::InputText(full_label.c_str(), buffer, buffer_size);
    }
    wrapped_label(label);
    ImGui::SetNextItemWidth(-1.0f);
    return ImGui::InputText(hidden_label(id).c_str(), buffer, buffer_size);
}

inline bool labeled_input_text_multiline(std::string_view label,
                                         std::string_view id,
                                         char* buffer,
                                         std::size_t buffer_size,
                                         float height = 60.0f) {
    constexpr float kMinWidgetWidth = 140.0f;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (can_inline_label(label, kMinWidgetWidth)) {
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::InputTextMultiline(full_label.c_str(), buffer, buffer_size,
                                         ImVec2(inline_widget_width(label, kMinWidgetWidth), height));
    }
    wrapped_label(label);
    return ImGui::InputTextMultiline(hidden_label(id).c_str(), buffer, buffer_size,
                                     ImVec2(avail, height));
}

inline bool labeled_input_float(std::string_view label,
                                std::string_view id,
                                float* value,
                                float step = 0.0f,
                                float step_fast = 0.0f,
                                const char* format = "%.3f") {
    constexpr float kMinWidgetWidth = 110.0f;
    if (can_inline_label(label, kMinWidgetWidth)) {
        ImGui::SetNextItemWidth(inline_widget_width(label, kMinWidgetWidth));
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::InputFloat(full_label.c_str(), value, step, step_fast, format);
    }
    wrapped_label(label);
    ImGui::SetNextItemWidth(-1.0f);
    return ImGui::InputFloat(hidden_label(id).c_str(), value, step, step_fast, format);
}

inline bool labeled_input_int(std::string_view label,
                              std::string_view id,
                              int* value,
                              int step = 1,
                              int step_fast = 100) {
    constexpr float kMinWidgetWidth = 110.0f;
    if (can_inline_label(label, kMinWidgetWidth)) {
        ImGui::SetNextItemWidth(inline_widget_width(label, kMinWidgetWidth));
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::InputInt(full_label.c_str(), value, step, step_fast);
    }
    wrapped_label(label);
    ImGui::SetNextItemWidth(-1.0f);
    return ImGui::InputInt(hidden_label(id).c_str(), value, step, step_fast);
}

inline bool labeled_input_double(std::string_view label,
                                 std::string_view id,
                                 double* value,
                                 double step = 0.0,
                                 double step_fast = 0.0,
                                 const char* format = "%.6f") {
    constexpr float kMinWidgetWidth = 120.0f;
    if (can_inline_label(label, kMinWidgetWidth)) {
        ImGui::SetNextItemWidth(inline_widget_width(label, kMinWidgetWidth));
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::InputDouble(full_label.c_str(), value, step, step_fast, format);
    }
    wrapped_label(label);
    ImGui::SetNextItemWidth(-1.0f);
    return ImGui::InputDouble(hidden_label(id).c_str(), value, step, step_fast, format);
}

inline bool labeled_slider_int(std::string_view label,
                               std::string_view id,
                               int* value,
                               int min_value,
                               int max_value) {
    constexpr float kMinWidgetWidth = 140.0f;
    if (can_inline_label(label, kMinWidgetWidth)) {
        ImGui::SetNextItemWidth(inline_widget_width(label, kMinWidgetWidth));
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::SliderInt(full_label.c_str(), value, min_value, max_value);
    }
    wrapped_label(label);
    ImGui::SetNextItemWidth(-1.0f);
    return ImGui::SliderInt(hidden_label(id).c_str(), value, min_value, max_value);
}

inline bool labeled_slider_float(std::string_view label,
                                 std::string_view id,
                                 float* value,
                                 float min_value,
                                 float max_value,
                                 const char* format = "%.3f") {
    constexpr float kMinWidgetWidth = 140.0f;
    if (can_inline_label(label, kMinWidgetWidth)) {
        ImGui::SetNextItemWidth(inline_widget_width(label, kMinWidgetWidth));
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::SliderFloat(full_label.c_str(), value, min_value, max_value, format);
    }
    wrapped_label(label);
    ImGui::SetNextItemWidth(-1.0f);
    return ImGui::SliderFloat(hidden_label(id).c_str(), value, min_value, max_value, format);
}

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_WIDGETS_HPP
