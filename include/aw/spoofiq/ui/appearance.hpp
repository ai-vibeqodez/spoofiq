#ifndef AW_SPOOFIQ_UI_APPEARANCE_HPP
#define AW_SPOOFIQ_UI_APPEARANCE_HPP

#include <string>

namespace aw::spoofiq {

struct AppSettings;

namespace ui {

/*
 * The look of the interface, as the Appearance tab defines it, applied to the ImGui
 * context that is current when one of these functions is called. Neither a window nor
 * a frame is needed, so they run before the first frame (main) as well as in a test.
 */

/* The range the UI scale slider offers. A scale read from the config file that is
   outside it is brought back into it, so that a typo there cannot make the text
   unreadable. */
inline constexpr float min_ui_scale = 0.8f;
inline constexpr float max_ui_scale = 1.5f;

/// The colors of the theme `theme_name` ("Dark", "Light" or "Midnight"; any other name
/// looks like Dark, the default), with the controls that follow the accent color.
void apply_theme(const AppSettings& settings, const std::string& theme_name);

/// The controls that follow the accent color of `settings`: buttons, headers and the
/// active frame.
void apply_accent_color(const AppSettings& settings);

/// The UI scale of `settings`, as the size of all text.
void apply_ui_scale(const AppSettings& settings);

/*
 * Everything the Appearance tab can save, applied at once to the current context:
 * theme, accent color and UI scale. main() calls it once the context exists, so that
 * the first frame already looks like the last session (CODE-24). It publishes no
 * ThemeChangeEvent: nothing changed, and whoever cares about the theme at startup
 * (the window title bar) is told by main().
 */
void apply_saved_appearance(const AppSettings& settings);

} // namespace ui

} // namespace aw::spoofiq

#endif // AW_SPOOFIQ_UI_APPEARANCE_HPP
