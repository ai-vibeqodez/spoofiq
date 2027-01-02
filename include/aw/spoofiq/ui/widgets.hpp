#ifndef AW_SPOOFIQ_UI_WIDGETS_HPP
#define AW_SPOOFIQ_UI_WIDGETS_HPP

#include <aw/spoofiq/ui/labels.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

/* Labeled widgets for translated text.
   A translated label is a std::string that changes with the language and may be much longer
   than the English one, so each helper here takes the visible `label` and a stable `id`
   separately: the id is what ImGui hashes (stable_label(), labels.hpp), and the label is
   drawn inline when the widget keeps a usable width next to it and wrapped above a
   full-width widget otherwise. */

namespace aw::spoofiq::ui {

/* The width of text as drawn. Pass the visible text, not a label with its "###id" part:
   CalcTextSize() counts that part too. */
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

/* What text keeps from the right edge of the content when a helper places it there: the label
   of an inline widget, the end of a wrapped line. The inset is the one the text inside a frame
   keeps from the edge of its frame: a label does not line up with the edge of the frames next
   to it, nor does a line that fills its width end on it. It comes on top of the padding of the
   main window (UiRoot, 16 px from the border of the window), where the full-width frames end.
   Until CODE-29 gave the window that padding this was the only margin text had, and without it
   the labels of the "Metadata variation" block ran to the border (#24). */
inline float text_edge_margin() {
    return ImGui::GetStyle().FramePadding.x;
}

inline void wrapped_label(std::string_view label) {
    if (label.empty()) {
        return;
    }
    /* PushTextWrapPos() takes the position in the coordinates of the window. */
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - text_edge_margin());
    ImGui::TextUnformatted(label.data(), label.data() + label.size());
    ImGui::PopTextWrapPos();
}

/* A grey line under the input before it that says what goes into the input. Wrapped like a
   label, and a row spacing more than usual above and below it: a line that follows a field at
   the plain row spacing lies as near to the frame as one row lies to the next, and under a
   field as wide as the window it read as the bottom of the frame. */
inline void input_hint(std::string_view hint) {
    if (hint.empty()) {
        return;
    }
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    wrapped_label(hint);
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

inline float checkbox_width(std::string_view label) {
    return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + text_width(label);
}

inline float button_width(std::string_view label) {
    return text_width(label) + ImGui::GetStyle().FramePadding.x * 2.0f + 2.0f;
}

/* Put the next item on the row of the previous one only when it fits in the content area:
   a toolbar of translated items wraps instead of running off the window. Called before
   SameLine(), when the cursor is already at the start of the next row. */
inline void same_line_if_fits(float next_item_width) {
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float content_right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + spacing + next_item_width <= content_right) {
        ImGui::SameLine();
    }
}

/* The room an inline widget has next to its label: the content, less the label, the spacing
   between the two and the margin the label keeps from the edge. */
inline float inline_width(std::string_view label) {
    return ImGui::GetContentRegionAvail().x - text_width(label) - ImGui::GetStyle().ItemInnerSpacing.x -
           text_edge_margin();
}

inline bool can_inline_label(std::string_view label, float min_widget_width) {
    return inline_width(label) >= min_widget_width;
}

inline float inline_widget_width(std::string_view label, float min_widget_width) {
    return std::max(min_widget_width, inline_width(label));
}

inline bool labeled_checkbox(std::string_view label, std::string_view id, bool* value) {
    if (!can_inline_label(label, ImGui::GetFrameHeight())) {
        bool changed = ImGui::Checkbox(hidden_label(id).c_str(), value);
        ImGui::SameLine();
        wrapped_label(label);
        /* The wrapped label is a text item of its own: clicking it toggles like the label
           of an ordinary checkbox would. */
        if (ImGui::IsItemClicked()) {
            *value = !*value;
            changed = true;
        }
        return changed;
    }
    const std::string full_label = stable_label(std::string(label), id);
    return ImGui::Checkbox(full_label.c_str(), value);
}

inline bool labeled_input_text(std::string_view label, std::string_view id, char* buffer, std::size_t buffer_size) {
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

inline bool labeled_input_text_multiline(std::string_view label, std::string_view id, char* buffer,
                                         std::size_t buffer_size, float height = 60.0f) {
    constexpr float kMinWidgetWidth = 140.0f;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (can_inline_label(label, kMinWidgetWidth)) {
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::InputTextMultiline(full_label.c_str(), buffer, buffer_size,
                                         ImVec2(inline_widget_width(label, kMinWidgetWidth), height));
    }
    wrapped_label(label);
    return ImGui::InputTextMultiline(hidden_label(id).c_str(), buffer, buffer_size, ImVec2(avail, height));
}

inline bool labeled_input_float(std::string_view label, std::string_view id, float* value, float step = 0.0f,
                                float step_fast = 0.0f, const char* format = "%.3f") {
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

inline bool labeled_input_int(std::string_view label, std::string_view id, int* value, int step = 1,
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

inline bool labeled_input_double(std::string_view label, std::string_view id, double* value, double step = 0.0,
                                 double step_fast = 0.0, const char* format = "%.6f") {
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

inline bool labeled_slider_int(std::string_view label, std::string_view id, int* value, int min_value, int max_value) {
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

/* A slider on the row of the item before it, the switch it belongs to, when its label and a
    usable slider fit next to that item: the slider takes the rest of the row, a frame's padding
    twice between the two, and its label ends a text_edge_margin() before the right edge of the
    content. In a window too narrow for that it is on a row of its own, as labeled_slider_int()
    draws it (a label beside the slider, or above it when that does not fit). The switch and its
    slider being one row, turning the switch on does not move what is below it: START stays in
    view at 1280x720 with both switches of the Batch Spoofer tab on (CODE-30). */
inline bool labeled_slider_int_beside(std::string_view label, std::string_view id, int* value, int min_value,
                                      int max_value) {
    constexpr float kMinWidgetWidth = 140.0f;
    const ImGuiStyle& style = ImGui::GetStyle();
    const float after_item = ImGui::GetItemRectMax().x + style.FramePadding.x * 2.0f;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x - text_edge_margin();
    const float room = right - after_item - text_width(label) - style.ItemInnerSpacing.x;
    if (room >= kMinWidgetWidth) {
        ImGui::SameLine(0.0f, style.FramePadding.x * 2.0f);
        ImGui::SetNextItemWidth(inline_widget_width(label, kMinWidgetWidth));
        const std::string full_label = stable_label(std::string(label), id);
        return ImGui::SliderInt(full_label.c_str(), value, min_value, max_value);
    }
    return labeled_slider_int(label, id, value, min_value, max_value);
}

inline bool labeled_slider_float(std::string_view label, std::string_view id, float* value, float min_value,
                                 float max_value, const char* format = "%.3f") {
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
