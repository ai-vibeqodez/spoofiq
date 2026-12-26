#include <aw/spoofiq/proc/batch_orchestrator.hpp>
#include <aw/spoofiq/proc/image_processor.hpp>
#include <aw/spoofiq/logging/logger.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <format>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace aw::spoofiq::proc {

namespace {

using PathChar = std::filesystem::path::value_type;
using PathStringView = std::basic_string_view<PathChar>;

/* path::string() converts to the ANSI code page on Windows and throws for a
   name it cannot represent; a report must not crash on such a name. */
std::string to_display(const std::filesystem::path& path) noexcept {
    try {
        try {
            return path.string();
        } catch (const std::filesystem::filesystem_error&) {
            const std::u8string utf8 = path.u8string();
            return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
        }
    } catch (...) {
        return {};
    }
}

std::basic_string<PathChar> lower_ascii(PathStringView text) {
    std::basic_string<PathChar> result(text);
    constexpr PathChar offset = PathChar('a') - PathChar('A');
    for (PathChar& c : result) {
        if (c >= PathChar('A') && c <= PathChar('Z')) {
            c += offset;
        }
    }
    return result;
}

/* The lowercase extension of `file`, in the character type paths use. */
std::basic_string<PathChar> lowercase_extension(const std::filesystem::path& file) {
    return lower_ascii(file.extension().native());
}

bool is_one_of(PathStringView extension, const std::vector<std::basic_string<PathChar>>& candidates) {
    return std::ranges::find(candidates, extension) != candidates.end();
}

/* `names` as native path strings, e.g. L".jpg" on Windows. */
std::vector<std::basic_string<PathChar>> to_native(const std::vector<std::string>& names) {
    std::vector<std::basic_string<PathChar>> native;
    for (const auto& name : names) {
        native.push_back(std::filesystem::path(name).native());
    }
    return native;
}

/* TIFF looks like an image to a user but cannot be decoded: collected separately so that a caller can say so. */
const std::vector<std::basic_string<PathChar>>& tiff_extensions() {
    static const std::vector<std::basic_string<PathChar>> native = to_native({".tif", ".tiff"});
    return native;
}

/* "IMG_" followed by exactly four digits is an output of this tool; IMG_test,
   IMG_12 and IMG_12345 are something else. */
std::optional<int> img_index(PathStringView stem) {
    constexpr std::array<PathChar, 4> prefix{PathChar('I'), PathChar('M'), PathChar('G'), PathChar('_')};
    constexpr std::size_t digits = 4;
    if (stem.size() != prefix.size() + digits || !std::equal(prefix.begin(), prefix.end(), stem.begin())) {
        return std::nullopt;
    }
    int value = 0;
    for (std::size_t i = prefix.size(); i < stem.size(); ++i) {
        const PathChar c = stem[i];
        if (c < PathChar('0') || c > PathChar('9')) {
            return std::nullopt;
        }
        value = value * 10 + static_cast<int>(c - PathChar('0'));
    }
    return value;
}

std::expected<void, std::string> process_file(const std::filesystem::path& input_path,
                                              const std::filesystem::path& output_path,
                                              const DevicePreset& device_preset) {
    /* Build metadata from preset */
    core::ExifData exif;
    exif.make = device_preset.make;
    exif.model = device_preset.model;
    exif.software = device_preset.software;
    exif.lens_model = device_preset.lens_model;
    exif.focal_length = device_preset.focal_length;
    exif.fnumber = device_preset.f_number;
    exif.iso_speed = static_cast<uint16_t>(device_preset.iso);
    exif.latitude = static_cast<float>(device_preset.base_latitude);
    exif.longitude = static_cast<float>(device_preset.base_longitude);

    /* For now, assume image file (video processing deferred to future) */
    auto result = ImageProcessor::process(input_path, output_path, exif);
    if (!result) {
        return std::unexpected(std::move(result).error());
    }
    return {};
}

BatchOrchestrator::FileOutcome process_one_impl(const std::filesystem::path& input,
                                                const std::filesystem::path& output_dir,
                                                const DevicePreset& device_preset,
                                                const BatchOrchestrator::Options& options, int next_index) {
    constexpr int max_index = BatchOrchestrator::max_index;

    BatchOrchestrator::FileOutcome outcome;
    outcome.input_filename = BatchOrchestrator::file_name(input);
    outcome.next_index = std::max(next_index, 1);

    std::error_code ec;
    if (!std::filesystem::exists(input, ec) || ec) {
        outcome.error = ec ? std::format("Cannot read input file {}: {}", to_display(input), ec.message())
                           : std::format("File not found: {}", to_display(input));
        return outcome;
    }

    for (int index = outcome.next_index;; ++index) {
        if (index > max_index) {
            outcome.error = std::format("No free IMG_ index left in {} (the highest possible is {})",
                                        to_display(output_dir), max_index);
            return outcome;
        }
        const std::string output_filename = std::format("IMG_{:04d}.jpg", index);
        const std::filesystem::path candidate = output_dir / output_filename;

        const bool exists = std::filesystem::exists(candidate, ec);
        if (ec) {
            /* Without a reliable answer the file may exist: refuse rather than risk overwriting it. */
            outcome.error = std::format("Cannot check whether {} exists in {}: {}", output_filename,
                                        to_display(output_dir), ec.message());
            return outcome;
        }
        if (exists) {
            if (!options.skip_existing) {
                outcome.error = std::format("{} already exists; enable \"Skip existing\" or choose another start index",
                                            output_filename);
                outcome.next_index = index + 1;
                return outcome;
            }
            continue;
        }

        const auto result = process_file(input, candidate, device_preset);
        if (result) {
            outcome.status = BatchOrchestrator::FileStatus::written;
            outcome.output_filename = output_filename;
            outcome.index = index;
            outcome.next_index = index + 1;
            return outcome;
        }
        /* A failed write may have left a truncated file behind. The name was free a moment
           ago, so whatever is there now is ours and must not pass for an output. */
        std::filesystem::remove(candidate, ec);
        outcome.error = std::move(result).error();
        return outcome;
    }
}

} // namespace

const std::vector<std::string>& BatchOrchestrator::supported_extensions() {
    static const std::vector<std::string> extensions{".jpg", ".jpeg", ".png", ".bmp"};
    return extensions;
}

std::string BatchOrchestrator::supported_extensions_text() {
    std::string joined;
    for (const auto& extension : supported_extensions()) {
        if (!joined.empty()) {
            joined += ", ";
        }
        joined += extension;
    }
    return joined;
}

bool BatchOrchestrator::is_supported_image(const std::filesystem::path& file) {
    static const std::vector<std::basic_string<PathChar>> native = to_native(supported_extensions());
    return is_one_of(lowercase_extension(file), native);
}

std::string BatchOrchestrator::file_name(const std::filesystem::path& file) noexcept {
    return to_display(file.filename());
}

std::string BatchOrchestrator::display_path(const std::filesystem::path& path) noexcept {
    return to_display(path);
}

std::expected<std::vector<std::filesystem::path>, std::string>
BatchOrchestrator::collect_image_files(const std::filesystem::path& folder,
                                       std::vector<std::filesystem::path>* unsupported) {
    std::error_code ec;
    std::filesystem::directory_iterator it(folder, ec);
    if (ec) {
        return std::unexpected(std::format("Cannot read folder {}: {}", to_display(folder), ec.message()));
    }

    static const std::vector<std::basic_string<PathChar>> native = to_native(supported_extensions());
    std::vector<std::filesystem::path> files;
    for (; it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (ec) {
            break;
        }
        const std::filesystem::path entry = it->path();
        if (entry.filename().native().starts_with(PathChar('.'))) {
            continue;
        }
        std::error_code file_ec;
        if (!it->is_regular_file(file_ec)) {
            continue;
        }
        const std::basic_string<PathChar> extension = lowercase_extension(entry);
        if (is_one_of(extension, native)) {
            files.push_back(std::move(entry));
        } else if (unsupported != nullptr && is_one_of(extension, tiff_extensions())) {
            unsupported->push_back(std::move(entry));
        }
    }
    std::ranges::sort(files);
    if (unsupported != nullptr) {
        std::ranges::sort(*unsupported);
    }
    return files;
}

int BatchOrchestrator::find_next_index(const std::filesystem::path& output_dir) {
    int max_found = 0;
    std::error_code ec;
    std::filesystem::directory_iterator it(output_dir, ec);
    for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        std::error_code file_ec;
        if (!it->is_regular_file(file_ec)) {
            continue;
        }
        if (const auto index = img_index(it->path().stem().native())) {
            max_found = std::max(max_found, *index);
        }
    }
    return max_found + 1;
}

void BatchOrchestrator::BatchResult::add(const FileOutcome& outcome) {
    ++processed_count;
    if (outcome.status == FileStatus::written) {
        ++success_count;
        return;
    }
    ++error_count;
    error_messages.push_back(std::format("Failed: {} | {}", outcome.input_filename, outcome.error));
}

BatchOrchestrator::FileOutcome BatchOrchestrator::process_one(const std::filesystem::path& input,
                                                              const std::filesystem::path& output_dir,
                                                              const DevicePreset& device_preset, const Options& options,
                                                              int next_index) noexcept {
    try {
        FileOutcome outcome = process_one_impl(input, output_dir, device_preset, options, next_index);
        if (outcome.status == FileStatus::written) {
            Logger::info("Processed: {} -> {}", outcome.input_filename, outcome.output_filename);
        } else {
            Logger::error("Failed: {} | {}", outcome.input_filename, outcome.error);
        }
        return outcome;
    } catch (...) {
        FileOutcome outcome;
        outcome.input_filename = file_name(input);
        outcome.next_index = std::max(next_index, 1);
        try {
            throw;
        } catch (const std::exception& e) {
            outcome.error = std::format("Unexpected error: {}", e.what());
        } catch (...) {
            outcome.error = "Unknown error";
        }
        return outcome;
    }
}

std::expected<BatchOrchestrator::BatchResult, std::string>
BatchOrchestrator::process_batch(const std::vector<std::filesystem::path>& input_files,
                                 const std::filesystem::path& output_dir, const DevicePreset& device_preset,
                                 const Options& options, std::atomic<bool>& cancel_flag,
                                 std::atomic<int>& processed_count) {
    /* Directory order depends on the file system; the output must not. */
    std::vector<std::filesystem::path> inputs = input_files;
    std::ranges::sort(inputs);

    BatchResult result;
    int next_index = options.start_index;
    Logger::info("Batch started: {} files, preset: {}, start index: {}", inputs.size(), device_preset.name,
                 options.start_index);

    for (const auto& input : inputs) {
        if (cancel_flag.load()) {
            result.cancelled = true;
            Logger::warn("Batch cancelled after {} files", result.processed_count);
            break;
        }
        const FileOutcome outcome = process_one(input, output_dir, device_preset, options, next_index);
        next_index = outcome.next_index;
        result.add(outcome);
        processed_count.store(result.processed_count);
    }

    Logger::info("Batch finished: {} success, {} errors", result.success_count, result.error_count);
    return result;
}

} // namespace aw::spoofiq::proc
