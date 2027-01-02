#include <aw/spoofiq/ui/dropped_input.hpp>
#include <aw/spoofiq/proc/batch_orchestrator.hpp>

#include <algorithm>
#include <system_error>
#include <utility>

namespace aw::spoofiq::ui {

namespace {

/* Not the names of std::filesystem: with a path argument, the call would be ambiguous. */
bool is_a_directory(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_directory(path, ec) && !ec;
}

bool is_a_regular_file(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec) && !ec;
}

} // namespace

DroppedInput classify_dropped_paths(const std::vector<std::filesystem::path>& paths) {
    DroppedInput result;
    if (paths.empty()) {
        return result;
    }

    if (paths.size() == 1 && is_a_directory(paths.front())) {
        result.kind = DroppedInput::Kind::folder;
        result.folder = paths.front();
        return result;
    }

    /* A drop of several paths cannot be "the folder": its directories are not read, they count
       as unsupported like a file of another type. A dropped image is an input whatever its name
       starts with: the user chose it, unlike a file that a folder scan happens to find. */
    for (const std::filesystem::path& path : paths) {
        if (!is_a_directory(path) && is_a_regular_file(path) && proc::BatchOrchestrator::is_supported_image(path)) {
            result.files.push_back(path);
        } else {
            ++result.unsupported;
        }
    }
    std::ranges::sort(result.files);
    if (!result.files.empty()) {
        result.kind = DroppedInput::Kind::files;
    }
    return result;
}

std::filesystem::path path_from_utf8(std::string_view utf8) {
    const std::u8string_view text(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
    return std::filesystem::path(text);
}

std::string utf8_from_path(const std::filesystem::path& path) noexcept {
    try {
        const std::u8string utf8 = path.u8string();
        return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
    } catch (...) {
        return {};
    }
}

} // namespace aw::spoofiq::ui
