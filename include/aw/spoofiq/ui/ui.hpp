#ifndef AW_SPOOFIQ_UI_UI_HPP
#define AW_SPOOFIQ_UI_UI_HPP

#include <cstddef>
#include <string>
#include <vector>

namespace aw::spoofiq {

class PanelRegistry;

/// Root UI class that orchestrates all panels and rendering.
class UiRoot {
public:
    /// Construct with panel registry.
    explicit UiRoot(PanelRegistry& registry);

    /// Render the UI (called each frame within ImGui context).
    void render();

    /* Paths dropped onto the window, as GLFW's drop callback hands them over (UTF-8, one
       per dropped file or folder). Only copied here: render() sorts them out and gives them
       to the Batch Spoofer panel at the start of its next frame, so a drop never touches a
       panel in the middle of a frame. Main thread only, the one GLFW calls callbacks on. */
    void queue_dropped_paths(const char* const* utf8_paths, std::size_t count);

private:
    /* What queue_dropped_paths() collected since the last frame, now for the batch panel. */
    void deliver_dropped_paths();

    PanelRegistry& registry_;
    std::vector<std::string> queued_drops_; // UTF-8 paths, in the order they were dropped
};

} // namespace aw::spoofiq

#endif // AW_SPOOFIQ_UI_UI_HPP
