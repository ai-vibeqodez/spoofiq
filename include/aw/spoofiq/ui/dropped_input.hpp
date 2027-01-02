#ifndef AW_SPOOFIQ_UI_DROPPED_INPUT_HPP
#define AW_SPOOFIQ_UI_DROPPED_INPUT_HPP

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace aw::spoofiq::ui {

/* What the user dropped onto the window, sorted out without a window. GLFW hands the paths
   over as UTF-8 on the main thread; this says what they are for the batch panel, so that
   the decision is the same wherever the paths came from and can be tested headless. */
struct DroppedInput {
    enum class Kind {
        ignored, // nothing the batch can use: an empty drop, or only files it cannot read
        folder,  // one directory
        files,   // one or more image files
    };

    Kind kind = Kind::ignored;
    std::filesystem::path folder;             // Kind::folder: the directory
    std::vector<std::filesystem::path> files; // Kind::files: the images, in sorted path order
    /* Everything else, counted like the TIFF note of a folder: files of another type,
       directories in a drop of several paths, and paths that no longer exist. */
    int unsupported = 0;

    [[nodiscard]] bool changes_input() const noexcept { return kind != Kind::ignored; }
};

/* One directory alone is the input folder. In every other drop each image file counts (by
   its extension, as the folder scan: .jpg, .jpeg, .png, .bmp, whatever its name), and so do
   the files of a drop that also contains a directory. Never throws. */
[[nodiscard]] DroppedInput classify_dropped_paths(const std::vector<std::filesystem::path>& paths);

/* The interface speaks UTF-8 (GLFW, ImGui) and std::filesystem::path reads a narrow string in
   the ANSI code page on Windows, so the text goes through char8_t there; on Linux both are
   the same bytes. */
[[nodiscard]] std::filesystem::path path_from_utf8(std::string_view utf8);
/* The path as UTF-8 for the interface, whatever the name. Never throws. */
[[nodiscard]] std::string utf8_from_path(const std::filesystem::path& path) noexcept;

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_DROPPED_INPUT_HPP
