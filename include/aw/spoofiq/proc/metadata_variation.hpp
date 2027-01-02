#ifndef AW_SPOOFIQ_PROC_METADATA_VARIATION_HPP
#define AW_SPOOFIQ_PROC_METADATA_VARIATION_HPP

#include <aw/spoofiq/core/metadata.hpp>

#include <cstdint>
#include <ctime>
#include <optional>
#include <string>

namespace aw::spoofiq::proc {

/// What makes the files of a batch differ in position and time instead of all
/// carrying the preset's coordinate and one moment (F-1, F-2). A plain object
/// of data: the CLI, the config file and the Batch Spoofer tab all hold one, and
/// BatchOrchestrator applies it to every file it writes. Implemented next to the
/// batch, in src/proc/batch_orchestrator.cpp.
///
/// Everything is off by default, and a batch without it behaves as in v1.1.0:
/// the preset's position, and the moment of processing that the EXIF writer
/// stamps into each file.
///
/// - GPS: with `randomize_gps`, the file written at IMG index k gets a random
///   point inside `gps_radius_meters` of the preset's position, uniformly over
///   the disc: r = R * sqrt(u) and an angle 2 * pi * v, with u and v uniform.
///   Metres become degrees as dLat = north / 111320 and
///   dLon = east / (111320 * cos(latitude)).
/// - Time: the file at index k carries `base_datetime` (local time; the moment
///   the batch started when it is empty), plus `shift_seconds` for every index
///   after the start index of the batch when `shift_timestamp` is set (negative
///   shifts go back in time), plus a random whole number of seconds in
///   -`jitter_seconds`..+`jitter_seconds` (0: none). The three EXIF times,
///   their UTC offsets and `gps_datetime` all follow.
///
/// Every random choice is a pure function of the seed, the output index and
/// which choice it is (position or jitter), so the same seed writes the same
/// files on either path (process_batch or the async batch), whatever files
/// failed before and in whatever order they come. `seed` 0 takes one from the
/// clock when the batch starts; the log says which.
struct MetadataVariation {
    static constexpr int max_gps_radius_meters = 5000;
    static constexpr int max_shift_seconds = 86400;
    static constexpr int max_jitter_seconds = 3600;
    static constexpr int max_seed = 2147483647;

    bool randomize_gps = false;
    /// 0..max_gps_radius_meters, and above 0 when positions are varied.
    int gps_radius_meters = 50;
    /// "2024-09-30T14:23:45" or "2024:09:30 14:23:45" (io::MetadataIO::parse_local_datetime
    /// says what is accepted); empty: the moment the batch started.
    std::string base_datetime{};
    bool shift_timestamp = false;
    /// -max_shift_seconds..max_shift_seconds, and not 0 when the time is shifted.
    int shift_seconds = 60;
    /// 0..max_jitter_seconds; 0: none.
    int jitter_seconds = 0;
    /// 0..max_seed; 0: one from the clock, per batch.
    int seed = 0;

    /// The position of the files varies.
    [[nodiscard]] bool varies_gps() const noexcept { return randomize_gps && gps_radius_meters > 0; }
    /// The files are given a time of their own instead of the moment of processing.
    [[nodiscard]] bool varies_time() const noexcept {
        return shift_timestamp || jitter_seconds > 0 || !base_datetime.empty();
    }
    [[nodiscard]] bool is_active() const noexcept { return varies_gps() || varies_time(); }

    /// Why a batch cannot use these settings, in English for the log and the
    /// error of a run; empty when it can.
    [[nodiscard]] std::string validation_error() const;

    /// One line for the log, in English: what the batch varies and with which seed.
    [[nodiscard]] std::string describe() const;

    /// Fixes what a batch shares before its first file: `batch_seed` (the given
    /// seed, or one from the clock) and `batch_base` (the given time, or now).
    /// A second call changes nothing, so the batch paths call it once and a
    /// file processed on its own may call it too. False when the settings
    /// cannot be used; validation_error() then says why.
    bool start();

    /// `exif`, the metadata of the preset, as the file at `index` gets it: the
    /// position and the four times varied as this object says, nothing else
    /// touched. The seed and the base moment are those start() fixed; without a
    /// start() they come from the clock, file by file.
    void apply(core::ExifData& exif, int index, int start_index) const;

    /* Set by start(): the seed the files of the batch are drawn with and the base
        moment of their times. 0 and nullopt until then. */
    std::uint32_t batch_seed = 0;
    std::optional<std::time_t> batch_base{};
};

} // namespace aw::spoofiq::proc

#endif // AW_SPOOFIQ_PROC_METADATA_VARIATION_HPP
