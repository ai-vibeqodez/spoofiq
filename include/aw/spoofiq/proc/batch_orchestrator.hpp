#ifndef AW_SPOOFIQ_PROC_BATCH_ORCHESTRATOR_HPP
#define AW_SPOOFIQ_PROC_BATCH_ORCHESTRATOR_HPP

#include <aw/spoofiq/core/metadata.hpp>
#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/proc/metadata_variation.hpp>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <expected>
#include <string>
#include <vector>

namespace aw::spoofiq::proc {

/// Batch processing: the IMG_XXXX numbering policy and the per-file pipeline.
///
/// Overwrite policy: an existing IMG_XXXX.jpg is never overwritten.
/// - Options::skip_existing = true: the existing file is left alone and the
///   image is written to the next free index.
/// - Options::skip_existing = false: that input fails with an error that names
///   the file, nothing is written, and the batch goes on with the next input at
///   the next index.
/// A failed input never consumes an index: the following input is written where
/// the failed one would have gone, so the output has no numbering gaps.
class BatchOrchestrator {
public:
    /// Highest index the IMG_{:04d} scheme can express.
    static constexpr int max_index = 9999;

    /// What happened to one input file.
    enum class FileStatus { written, failed };

    struct FileOutcome {
        FileStatus status = FileStatus::failed;
        std::string input_filename;  // name of the input, for reports and events
        std::string output_filename; // e.g. IMG_0012.jpg; empty unless written
        int index = 0;               // index of the written file; 0 unless written
        std::string error;           // empty unless failed
        int next_index = 1;          // index the following file should try
    };

    /// Result of batch processing.
    struct BatchResult {
        int success_count = 0;
        int error_count = 0;
        int processed_count = 0; // files attempted, written or failed
        bool cancelled = false;
        std::vector<std::string> error_messages;

        /// Records one file's outcome.
        void add(const FileOutcome& outcome);
    };

    /// Numbering policy of one batch.
    struct Options {
        int start_index = 1;        // first IMG_XXXX index to try (1..max_index)
        bool skip_existing = false; // see the overwrite policy above
        /// What makes the files differ in position and time; off by default.
        MetadataVariation variation{};
    };

    /// The file extensions the pipeline accepts as input, lowercase with the
    /// dot: .jpg, .jpeg, .png and .bmp. TIFF is not among them: the decoder
    /// has no TIFF support.
    [[nodiscard]] static const std::vector<std::string>& supported_extensions();

    /// The same extensions as one line for messages: ".jpg, .jpeg, .png, .bmp".
    [[nodiscard]] static std::string supported_extensions_text();

    /// True for the extensions the pipeline accepts as input (case-insensitive).
    [[nodiscard]] static bool is_supported_image(const std::filesystem::path& file);

    /// Name of the file for reports and events. Never throws, whatever the file is called.
    [[nodiscard]] static std::string file_name(const std::filesystem::path& file) noexcept;

    /// The path as text for reports and messages. Never throws, whatever it is called.
    [[nodiscard]] static std::string display_path(const std::filesystem::path& path) noexcept;

    /// Supported images directly inside `folder`, in sorted path order. Every
    /// other file is ignored: hidden (dot-prefixed) files, so a leftover temp
    /// file is never an input, and TIFFs, which cannot be decoded (they are
    /// put in `*unsupported` when it is given, so that a caller can tell the
    /// user). Never throws.
    [[nodiscard]] static std::expected<std::vector<std::filesystem::path>, std::string>
    collect_image_files(const std::filesystem::path& folder, std::vector<std::filesystem::path>* unsupported = nullptr);

    /// Smallest index above the highest IMG_XXXX file in `output_dir` (1 when
    /// there is none or the folder cannot be read). Never throws: names such as
    /// IMG_test.jpg or IMG_12.jpg are ignored.
    [[nodiscard]] static int find_next_index(const std::filesystem::path& output_dir);

    /// The EXIF metadata of the file the batch writes at `index` with `options`:
    /// the preset's data, varied as `options.variation` says (nothing varies
    /// when it is off or cannot be used; validation_error() tells the two
    /// apart). What process_one() hands to the image pipeline.
    [[nodiscard]] static core::ExifData metadata_for(const DevicePreset& device_preset, const Options& options,
                                                     int index);

    /// Processes `input` at the first free index at or after `next_index`,
    /// following the overwrite policy. Never throws. A file whose variation
    /// cannot be used fails with the reason and is not written.
    [[nodiscard]] static FileOutcome process_one(const std::filesystem::path& input,
                                                 const std::filesystem::path& output_dir,
                                                 const DevicePreset& device_preset, const Options& options,
                                                 int next_index) noexcept;

    /// Process a batch of files synchronously, in sorted path order whatever
    /// order the caller passes. Stops before the next file once `cancel_flag`
    /// is set. `processed_count` receives the number of files attempted so far.
    /// Returns BatchResult with counts and error messages. The variation of
    /// `options.variation` is started once, here, so that every file of the
    /// batch draws from one seed and one base time; one that cannot be used
    /// fails the batch before any file is written.
    [[nodiscard]] static std::expected<BatchResult, std::string>
    process_batch(const std::vector<std::filesystem::path>& input_files, const std::filesystem::path& output_dir,
                  const DevicePreset& device_preset, const Options& options, std::atomic<bool>& cancel_flag,
                  std::atomic<int>& processed_count);
};

} // namespace aw::spoofiq::proc

#endif // AW_SPOOFIQ_PROC_BATCH_ORCHESTRATOR_HPP
