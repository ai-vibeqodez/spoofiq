#include <aw/spoofiq/proc/batch_orchestrator.hpp>
#include <aw/spoofiq/proc/image_processor.hpp>
#include <aw/spoofiq/io/metadata_io.hpp>
#include <aw/spoofiq/logging/logger.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <exception>
#include <format>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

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

/* ---------- the variation of a batch (MetadataVariation) ---------- */

/* splitmix64 (Steele, Lea and Flood): a 64-bit mixer whose whole state is its input, so a
   draw needs no generator object and is the same on every platform. */
constexpr std::uint64_t mix64(std::uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

constexpr std::uint64_t golden = 0x9E3779B97F4A7C15ULL;

/* One uniform 64-bit draw for the file at `index`: a function of the seed, the index and
   `stream`, the random choice it is (0 and 1 the position, 2 the jitter), so the two never
   read the same number. */
std::uint64_t draw(std::uint32_t seed, int index, unsigned stream) noexcept {
    return mix64(mix64(mix64(seed) ^ static_cast<std::uint64_t>(index)) ^
                 (static_cast<std::uint64_t>(stream) + 1) * golden);
}

/* [0, 1) with the 53 bits a double holds. */
double unit(std::uint64_t bits) noexcept {
    return static_cast<double>(bits >> 11) * (1.0 / 9007199254740992.0);
}

constexpr double pi = 3.14159265358979323846;
constexpr double metres_per_degree = 111320.0;

/* North and east metres from the centre: uniform over the disc of `radius` metres. The
   square root spreads the points as the area grows with the radius; without it they would
   pile up at the centre. */
std::pair<double, double> random_offset_meters(std::uint32_t seed, int index, int radius) noexcept {
    const double distance = static_cast<double>(radius) * std::sqrt(unit(draw(seed, index, 0)));
    const double angle = 2.0 * pi * unit(draw(seed, index, 1));
    return {distance * std::cos(angle), distance * std::sin(angle)};
}

/* A whole number of seconds in [-amplitude, amplitude], each as likely as the next. */
int random_jitter(std::uint32_t seed, int index, int amplitude) noexcept {
    const std::uint64_t span = static_cast<std::uint64_t>(amplitude) * 2 + 1;
    return static_cast<int>(draw(seed, index, 2) % span) - amplitude;
}

/* A seed for a batch that was given none: from the clock, odd so that it is never 0. */
std::uint32_t seed_from_clock() noexcept {
    const auto ticks = std::chrono::system_clock::now().time_since_epoch().count();
    return static_cast<std::uint32_t>(mix64(static_cast<std::uint64_t>(ticks)) | 1ULL) & 0x7FFFFFFFU;
}

std::uint32_t seed_of(const MetadataVariation& variation) noexcept {
    if (variation.batch_seed != 0) {
        return variation.batch_seed;
    }
    return variation.seed != 0 ? static_cast<std::uint32_t>(variation.seed) : seed_from_clock();
}

/* The base moment of the files: the one start() fixed, else the given time, else now. */
std::time_t base_of(const MetadataVariation& variation) {
    if (variation.batch_base) {
        return *variation.batch_base;
    }
    if (variation.base_datetime.empty()) {
        return std::time(nullptr);
    }
    return io::MetadataIO::parse_local_datetime(variation.base_datetime).value_or(std::time(nullptr));
}

bool is_position(float latitude, float longitude) noexcept {
    const bool latitude_ok = std::isfinite(latitude) && std::fabs(latitude) <= 90.0f;
    const bool longitude_ok = std::isfinite(longitude) && std::fabs(longitude) <= 180.0f;
    return latitude_ok && longitude_ok;
}

/* ---------- files ---------- */

/* The preset as EXIF metadata. The variation changes the position and the times of a
   copy of this; everything else is written as it is. */
core::ExifData base_exif(const DevicePreset& device_preset) {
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
    return exif;
}

std::expected<void, std::string> process_file(const std::filesystem::path& input_path,
                                              const std::filesystem::path& output_path, const core::ExifData& exif) {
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

    /* The variation belongs to the batch, not to this file: one that cannot be used fails
       every file the same way, and nothing of theirs is written. On its own (a caller that
       does not go through process_batch) it is started here, file by file. */
    MetadataVariation variation = options.variation;
    if (const std::string reason = variation.validation_error(); !reason.empty()) {
        outcome.error = reason;
        return outcome;
    }
    static_cast<void>(variation.start());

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

        /* The index is final here, so the variation of this file is: it is a function of the index. */
        core::ExifData exif = base_exif(device_preset);
        variation.apply(exif, index, options.start_index);
        const auto result = process_file(input, candidate, exif);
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

/* ---------- the variation of a batch (MetadataVariation) ---------- */

std::string MetadataVariation::validation_error() const {
    if (randomize_gps && gps_radius_meters <= 0) {
        return "The GPS radius must be above 0 when the position is varied";
    }
    if (gps_radius_meters < 0 || gps_radius_meters > max_gps_radius_meters) {
        return std::format("The GPS radius {} m is outside 0 to {}", gps_radius_meters, max_gps_radius_meters);
    }
    if (shift_timestamp && shift_seconds == 0) {
        return "The shift per file must be other than 0 when the time is shifted";
    }
    if (shift_seconds < -max_shift_seconds || shift_seconds > max_shift_seconds) {
        return std::format("The shift per file {} s is outside -{} to {}", shift_seconds, max_shift_seconds,
                           max_shift_seconds);
    }
    if (jitter_seconds < 0 || jitter_seconds > max_jitter_seconds) {
        return std::format("The jitter {} s is outside 0 to {}", jitter_seconds, max_jitter_seconds);
    }
    if (seed < 0 || seed > max_seed) {
        return std::format("The seed {} is outside 0 to {}", seed, max_seed);
    }
    if (!base_datetime.empty() && !io::MetadataIO::parse_local_datetime(base_datetime)) {
        return std::format("Invalid base time \"{}\": expected a local date and time such as "
                           "2024-09-30T14:23:45, from 1970 on",
                           base_datetime);
    }
    return {};
}

std::string MetadataVariation::describe() const {
    std::vector<std::string> parts;
    if (varies_gps()) {
        parts.push_back(std::format("GPS within {} m of the preset's position", gps_radius_meters));
    }
    if (varies_time()) {
        const std::string base = batch_base ? io::MetadataIO::format_local_datetime(*batch_base)
                                            : (base_datetime.empty() ? std::string("now") : base_datetime);
        parts.push_back(std::format("base time {}", base));
        if (shift_timestamp) {
            parts.push_back(std::format("{:+d} s per file", shift_seconds));
        }
        if (jitter_seconds > 0) {
            parts.push_back(std::format("jitter of up to {} s either way", jitter_seconds));
        }
    }
    parts.push_back(std::format("seed {}", seed_of(*this)));
    std::string line;
    for (const std::string& part : parts) {
        if (!line.empty()) {
            line += ", ";
        }
        line += part;
    }
    return line;
}

bool MetadataVariation::start() {
    if (!validation_error().empty()) {
        return false;
    }
    if (batch_seed == 0) {
        batch_seed = seed != 0 ? static_cast<std::uint32_t>(seed) : seed_from_clock();
    }
    if (!batch_base) {
        batch_base = base_datetime.empty() ? std::time(nullptr) : io::MetadataIO::parse_local_datetime(base_datetime);
    }
    return true;
}

void MetadataVariation::apply(core::ExifData& exif, int index, int start_index) const {
    const std::uint32_t draws = seed_of(*this);
    /* A preset whose position is not a place gets no GPS tag at all (the writer leaves the
       IFD out): a random point around it would not make it one. */
    if (varies_gps() && is_position(exif.latitude, exif.longitude)) {
        const double latitude = static_cast<double>(exif.latitude);
        const double longitude = static_cast<double>(exif.longitude);
        const auto [north, east] = random_offset_meters(draws, index, gps_radius_meters);
        double varied_latitude = latitude + north / metres_per_degree;
        double varied_longitude = longitude + east / (metres_per_degree * std::cos(latitude * pi / 180.0));
        varied_latitude = std::clamp(varied_latitude, -90.0, 90.0); /* a preset at a pole */
        varied_longitude = std::remainder(varied_longitude, 360.0); /* across the antimeridian */
        exif.latitude = static_cast<float>(varied_latitude);
        exif.longitude = static_cast<float>(varied_longitude);
    }
    if (varies_time()) {
        std::int64_t seconds = 0;
        if (shift_timestamp) {
            seconds += static_cast<std::int64_t>(index - start_index) * shift_seconds;
        }
        if (jitter_seconds > 0) {
            seconds += random_jitter(draws, index, jitter_seconds);
        }
        const std::string text =
            io::MetadataIO::format_local_datetime(base_of(*this) + static_cast<std::time_t>(seconds));
        exif.datetime = text;
        exif.datetime_original = text;
        exif.datetime_digitized = text;
        exif.gps_datetime = text;
    }
}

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

core::ExifData BatchOrchestrator::metadata_for(const DevicePreset& device_preset, const Options& options, int index) {
    core::ExifData exif = base_exif(device_preset);
    MetadataVariation variation = options.variation;
    if (variation.start()) {
        variation.apply(exif, index, options.start_index);
    }
    return exif;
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

    /* One seed and one base time for the whole batch, so that the files differ only as the
       variation means them to; a file processed on its own takes them from the clock. */
    Options started = options;
    if (!started.variation.start()) {
        return std::unexpected(started.variation.validation_error());
    }

    BatchResult result;
    int next_index = options.start_index;
    Logger::info("Batch started: {} files, preset: {}, start index: {}", inputs.size(), device_preset.name,
                 options.start_index);
    if (started.variation.is_active()) {
        Logger::info("Metadata variation: {}", started.variation.describe());
    }

    for (const auto& input : inputs) {
        if (cancel_flag.load()) {
            result.cancelled = true;
            Logger::warn("Batch cancelled after {} files", result.processed_count);
            break;
        }
        const FileOutcome outcome = process_one(input, output_dir, device_preset, started, next_index);
        next_index = outcome.next_index;
        result.add(outcome);
        processed_count.store(result.processed_count);
    }

    Logger::info("Batch finished: {} success, {} errors", result.success_count, result.error_count);
    return result;
}

} // namespace aw::spoofiq::proc
