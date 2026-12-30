#ifndef AW_SPOOFIQ_CORE_EVENTS_HPP
#define AW_SPOOFIQ_CORE_EVENTS_HPP

#include <cstdint>
#include <string>

namespace aw::spoofiq::core {

/* The event bus delivers each event on its own pool task and gives no ordering
   guarantee. Every batch event therefore carries the id of the batch that
   published it and a sequence number: `batch_id` tells concurrent or late
   batches apart, `sequence` restores the publication order within one batch. */

/// Published before a file is processed
struct ProgressEvent {
    std::uint64_t batch_id = 0;
    std::uint64_t sequence = 0;
    int total_files = 0;
    int processed_count = 0;      // files finished before this one
    std::string current_filename; // file about to be processed; empty once the batch ended
    float progress_percent = 0.0f;
};

/// Single file processing completed
struct FileFinishedEvent {
    std::uint64_t batch_id = 0;
    std::uint64_t sequence = 0;
    int file_index = 0; // 1-based position of the file in the batch
    int total_files = 0;
    std::string input_filename;
    std::string output_filename; // e.g. IMG_0012.jpg; empty on failure
    bool success = false;
    std::string error_message;
};

/// Entire batch completed (all files were attempted, whether or not each succeeded)
struct BatchCompletedEvent {
    std::uint64_t batch_id = 0;
    std::uint64_t sequence = 0;
    int total_images = 0; // files written
    int total_videos = 0; // always 0: there is no video pipeline yet
    int total_errors = 0;
    int error_code = 0;        // 0 = success, non-zero = failure
    std::string error_message; // Detailed error or empty if successful
};

/// Batch processing cancelled; the file being processed was finished first
struct BatchCancelledEvent {
    std::uint64_t batch_id = 0;
    std::uint64_t sequence = 0;
    int total_files = 0;
    int processed_count = 0; // files attempted before the cancel was honoured
    int success_count = 0;
    int error_count = 0;
};

/// Theme changed by user
struct ThemeChangeEvent {
    std::string theme_name; // "Dark", "Light", or "Midnight"
};

/// Language changed by user
struct LanguageChangeEvent {
    std::string language_code; // "en", "ru", "de", "zh-CN", "ja", "ko"
};

} // namespace aw::spoofiq::core

#endif // AW_SPOOFIQ_CORE_EVENTS_HPP
