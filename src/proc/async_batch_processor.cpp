#include <aw/spoofiq/proc/async_batch_processor.hpp>
#include <aw/spoofiq/logging/logger.hpp>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <exception>
#include <format>
#include <memory>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

namespace aw::spoofiq::proc {

namespace {

std::atomic<std::uint64_t> next_batch_id{1};

/* Whatever the transport does, a failing publish must not end the batch: the
   subscribers would never learn that it stopped. */
template <typename Event>
void publish(const std::shared_ptr<aw::tobus::IEventBus>& bus, const Event& event) {
    if (!bus) {
        return;
    }
    try {
        bus->publish(event);
    } catch (const std::exception& e) {
        Logger::error("Cannot publish a batch event: {}", e.what());
    }
}

float percent(int processed, int total) {
    if (total <= 0) {
        return 100.0f;
    }
    return 100.0f * static_cast<float>(processed) / static_cast<float>(total);
}

} // namespace

std::uint64_t AsyncBatchProcessor::new_batch_id() noexcept {
    return next_batch_id.fetch_add(1);
}

aw::tpl::threading::tasks::Task<BatchOrchestrator::BatchResult>
AsyncBatchProcessor::process_batch_async(BatchRequest request, std::shared_ptr<aw::tobus::IEventBus> event_bus) {
    using Task = aw::tpl::threading::tasks::Task<>;
    using BatchResult = BatchOrchestrator::BatchResult;
    using FileOutcome = BatchOrchestrator::FileOutcome;
    using FileStatus = BatchOrchestrator::FileStatus;

    /* Directory order depends on the file system; the output must not. */
    std::ranges::sort(request.input_files);
    const int total = static_cast<int>(request.input_files.size());
    const std::uint64_t batch_id = request.batch_id != 0 ? request.batch_id : new_batch_id();
    std::uint64_t sequence = 0;

    const std::shared_ptr<std::atomic<bool>> cancel_flag =
        request.cancel_flag ? request.cancel_flag : std::make_shared<std::atomic<bool>>(false);
    const std::stop_token stop_token = request.stop_token;
    const auto stop_requested = [cancel_flag, stop_token] {
        return cancel_flag->load() || stop_token.stop_requested();
    };

    BatchResult result;
    int next_index = request.options.start_index;
    Logger::info("Batch started: {} files, preset: {}, start index: {}", total, request.device_preset.name, next_index);

    /* One seed and one base time for the whole batch, as in process_batch(). A variation that
       cannot be used is left to process_one(), which fails every file with the reason. */
    if (request.options.variation.start()) {
        if (request.options.variation.is_active()) {
            Logger::info("Metadata variation: {}", request.options.variation.describe());
        }
    } else {
        Logger::error("Metadata variation: {}", request.options.variation.validation_error());
    }

    const std::string first_file = total > 0 ? BatchOrchestrator::file_name(request.input_files.front()) : "";
    publish(event_bus, core::ProgressEvent{
                           .batch_id = batch_id,
                           .sequence = ++sequence,
                           .total_files = total,
                           .processed_count = 0,
                           .current_filename = first_file,
                           .progress_percent = 0.0f,
                       });

    for (int i = 0; i < total; ++i) {
        if (stop_requested()) {
            result.cancelled = true;
            break;
        }
        const std::filesystem::path& input = request.input_files[static_cast<std::size_t>(i)];
        publish(event_bus, core::ProgressEvent{
                               .batch_id = batch_id,
                               .sequence = ++sequence,
                               .total_files = total,
                               .processed_count = i,
                               .current_filename = BatchOrchestrator::file_name(input),
                               .progress_percent = percent(i, total),
                           });

        /* One file per pool task: event handlers get their turn between files even on a one-worker pool. */
        FileOutcome outcome;
        outcome.input_filename = BatchOrchestrator::file_name(input);
        outcome.next_index = next_index;
        try {
            outcome = co_await Task::run([input, output_dir = request.output_dir, device_preset = request.device_preset,
                                          options = request.options, next_index] {
                return BatchOrchestrator::process_one(input, output_dir, device_preset, options, next_index);
            });
        } catch (const std::exception& e) {
            outcome = FileOutcome{};
            outcome.input_filename = BatchOrchestrator::file_name(input);
            outcome.error = std::format("Unexpected error: {}", e.what());
            outcome.next_index = next_index;
        }
        next_index = outcome.next_index;
        result.add(outcome);

        publish(event_bus, core::FileFinishedEvent{
                               .batch_id = batch_id,
                               .sequence = ++sequence,
                               .file_index = i + 1,
                               .total_files = total,
                               .input_filename = outcome.input_filename,
                               .output_filename = outcome.output_filename,
                               .success = outcome.status == FileStatus::written,
                               .error_message = outcome.error,
                           });
    }

    Logger::info("Batch finished: {} success, {} errors{}", result.success_count, result.error_count,
                 result.cancelled ? " (cancelled)" : "");
    publish(event_bus, core::ProgressEvent{
                           .batch_id = batch_id,
                           .sequence = ++sequence,
                           .total_files = total,
                           .processed_count = result.processed_count,
                           .current_filename = "",
                           .progress_percent = percent(result.processed_count, total),
                       });

    if (result.cancelled) {
        publish(event_bus, core::BatchCancelledEvent{
                               .batch_id = batch_id,
                               .sequence = ++sequence,
                               .total_files = total,
                               .processed_count = result.processed_count,
                               .success_count = result.success_count,
                               .error_count = result.error_count,
                           });
    } else {
        std::string summary;
        if (!result.error_messages.empty()) {
            summary = result.error_messages.front();
            if (result.error_messages.size() > 1) {
                summary += std::format(" (+{} more)", result.error_messages.size() - 1);
            }
        }
        publish(event_bus, core::BatchCompletedEvent{
                               .batch_id = batch_id,
                               .sequence = ++sequence,
                               .total_images = result.success_count,
                               .total_videos = 0,
                               .total_errors = result.error_count,
                               .error_code = result.error_count > 0 ? 1 : 0,
                               .error_message = summary,
                           });
    }

    co_return result;
}

} // namespace aw::spoofiq::proc
