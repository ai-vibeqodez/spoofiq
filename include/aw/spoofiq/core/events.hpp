#ifndef AW_SPOOFIQ_CORE_EVENTS_HPP
#define AW_SPOOFIQ_CORE_EVENTS_HPP

#include <string>
#include <cstdint>

namespace aw::spoofiq::core {

/// Progress update during batch processing
struct ProgressEvent {
    int total_files = 0;
    int processed_count = 0;
    std::string current_filename;
    float progress_percent = 0.0f;
};

/// Single file processing completed
struct FileFinishedEvent {
    std::string input_filename;
    std::string output_filename;
    bool success = false;
    std::string error_message;
};

/// Entire batch completed
struct BatchCompletedEvent {
    int total_images = 0;
    int total_videos = 0;
    int total_errors = 0;
    int error_code = 0;  // 0 = success, non-zero = failure
    std::string error_message;  // Detailed error or empty if successful
};

/// Batch processing cancelled
struct BatchCancelledEvent {};

/// Theme changed by user
struct ThemeChangeEvent {
    std::string theme_name;  // "Dark", "Light", or "Midnight"
};

/// Language changed by user
struct LanguageChangeEvent {
    std::string language_code;  // "en", "ru", "de", "zh-CN", "ja", "ko"
};

} // namespace aw::spoofiq::core

#endif // AW_SPOOFIQ_CORE_EVENTS_HPP
