#ifndef AW_SPOOFIQ_UI_FOLDER_PICKER_HPP
#define AW_SPOOFIQ_UI_FOLDER_PICKER_HPP

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace aw::spoofiq::ui {

struct FolderPick {
    enum class Status {
        chosen,      // the user chose a folder
        cancelled,   // the dialog was closed without one
        unavailable, // this computer has no folder dialog to open (Linux without zenity, kdialog, ...)
    };

    Status status = Status::cancelled;
    std::filesystem::path folder; // Status::chosen
    std::string detail;           // how the dialog was opened, or what is missing instead
};

/* The folder dialog behind the Browse button. The dialog of the operating system needs a
   display and blocks until it closes, so the panel knows only this interface and a test
   scripts its own; the real dialog is never opened headless. */
class FolderPicker {
public:
    virtual ~FolderPicker() = default;

    /* Opens the dialog titled `title` with `start_folder` selected (when it exists), or does
       nothing and says why when the machine has no dialog. Returns when the user is done. */
    [[nodiscard]] virtual FolderPick pick_folder(std::string_view title,
                                                 const std::filesystem::path& start_folder) const = 0;
};

/* The dialog of the operating system, through tinyfiledialogs. */
[[nodiscard]] std::shared_ptr<const FolderPicker> native_folder_picker();

/* The title with the characters tinyfiledialogs refuses (it puts the title into a command
   line on Linux) removed. */
[[nodiscard]] std::string dialog_safe_title(std::string_view title);

/* Whether `path` can be handed to the dialog as its start folder as it is: tinyfiledialogs
   quotes nothing, so a path with a quote, a $ or a backtick (and on Linux a backslash) would
   come out wrong in the command line it builds. False for a path that is not a directory. */
[[nodiscard]] bool is_dialog_safe_path(const std::filesystem::path& path);

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_FOLDER_PICKER_HPP
