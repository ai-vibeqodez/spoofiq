#include <aw/spoofiq/ui/folder_picker.hpp>
#include <aw/spoofiq/ui/dropped_input.hpp>
#include <aw/spoofiq/logging/logger.hpp>

#include <tinyfiledialogs.h>

#include <system_error>

namespace aw::spoofiq::ui {

namespace {

/* The one of the operating system. tinyfiledialogs speaks UTF-8 on every platform
   (tinyfd_winUtf8 is 1 by default) and keeps the result in a buffer of its own: it is copied
   here before anything else asks it for a dialog. */
class NativeFolderPicker final : public FolderPicker {
public:
    [[nodiscard]] FolderPick pick_folder(std::string_view title,
                                         const std::filesystem::path& start_folder) const override {
        /* Asked first, and with nothing opened: without a dialog program tinyfiledialogs falls
           back to a question on the console, and a window application has nobody to answer
           it, so the main loop would wait for a line that never comes. The query returns 1
           when it has a dialog, 0 when it would have to ask on the console. */
        if (tinyfd_selectFolderDialog("tinyfd_query", nullptr) == 0) {
            FolderPick pick;
            pick.status = FolderPick::Status::unavailable;
            pick.detail = tinyfd_response;
            Logger::warn("No folder dialog on this computer: tinyfiledialogs would need {}", pick.detail);
            return pick;
        }

        const std::string safe_title = dialog_safe_title(title);
        const std::string start = is_dialog_safe_path(start_folder) ? utf8_from_path(start_folder) : std::string{};
        char* chosen = tinyfd_selectFolderDialog(safe_title.c_str(), start.empty() ? nullptr : start.c_str());

        FolderPick pick;
        pick.detail = tinyfd_response;
        if (chosen == nullptr) {
            Logger::info("Folder dialog closed without a choice ({})", pick.detail);
            return pick;
        }
        pick.status = FolderPick::Status::chosen;
        pick.folder = path_from_utf8(chosen);
        return pick;
    }
};

} // namespace

std::shared_ptr<const FolderPicker> native_folder_picker() {
    return std::make_shared<const NativeFolderPicker>();
}

std::string dialog_safe_title(std::string_view title) {
    std::string safe;
    safe.reserve(title.size());
    for (const char c : title) {
        const auto byte = static_cast<unsigned char>(c);
        /* Quotes and backticks it refuses, $ and backslash a shell would read inside the
           double quotes it puts the title in, control characters no dialog needs. */
        const bool refused = c == '\'' || c == '"' || c == '`' || c == '$' || c == '\\' || byte < 0x20 || byte == 0x7F;
        if (!refused) {
            safe += c;
        }
    }
    return safe;
}

bool is_dialog_safe_path(const std::filesystem::path& path) {
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_directory(path, ec) || ec) {
        return false;
    }
    /* On Linux tinyfiledialogs puts the path, unescaped, inside the double quotes of a
       command line (zenity --filename="<path>"). Inside those only $, a backtick and a
       backslash are read, and a quote of either kind would end the string; the library
       refuses quotes and backticks itself. Everything else, a space or a semicolon included,
       is taken literally there, and the other bytes of UTF-8 are no syntax at all. Windows
       passes the path to the shell's own dialog, where a backslash is the separator. */
    const std::u8string utf8 = path.u8string();
    for (const char8_t c : utf8) {
        const auto byte = static_cast<unsigned char>(c);
        bool plain = (byte >= 0x20 && byte != 0x7F) && c != '\'' && c != '"' && c != '`' && c != '$';
#ifndef _WIN32
        plain = plain && c != '\\';
#endif
        if (!plain) {
            return false;
        }
    }
    return true;
}

} // namespace aw::spoofiq::ui
