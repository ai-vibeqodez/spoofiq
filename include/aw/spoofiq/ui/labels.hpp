#ifndef AW_SPOOFIQ_UI_LABELS_HPP
#define AW_SPOOFIQ_UI_LABELS_HPP

#include <string>
#include <string_view>

namespace aw::spoofiq::ui {

/// Append a stable ImGui ###id suffix so changing the localized display text
/// does not change widget/tab identity.
[[nodiscard]] inline std::string stable_label(std::string text, std::string_view id) {
    text += "###";
    text += id;
    return text;
}

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_LABELS_HPP
