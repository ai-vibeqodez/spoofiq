#ifndef AW_SPOOFIQ_PROC_ASYNC_BATCH_PROCESSOR_HPP
#define AW_SPOOFIQ_PROC_ASYNC_BATCH_PROCESSOR_HPP

#include <aw/spoofiq/proc/batch_orchestrator.hpp>
#include <aw/spoofiq/core/events.hpp>
#include <aw/tpl/threading/tasks/task.hpp>
#include <aw/tobus/event_bus.hpp>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <vector>

namespace aw::spoofiq::proc {

/// Everything one batch needs, owned by value so that the batch never refers to the caller's stack.
struct BatchRequest {
    std::vector<std::filesystem::path> input_files;  // processed in sorted path order
    std::filesystem::path output_dir;
    DevicePreset device_preset;
    BatchOrchestrator::Options options;

    /// Shared with the caller: set it to true to stop after the file being processed.
    std::shared_ptr<std::atomic<bool>> cancel_flag = std::make_shared<std::atomic<bool>>(false);

    /// A second stop signal with the same effect as `cancel_flag`, e.g.
    /// TaskExecutor::stop_token() so that quitting the application ends a
    /// running batch after its current file.
    std::stop_token stop_token;

    /// Id every event of this batch carries. 0 (the default) picks a fresh one
    /// from new_batch_id(); a subscriber that wants to tell its batch apart
    /// from a previous one passes its own.
    std::uint64_t batch_id = 0;
};

/// Runs a batch on aw::tpl's thread pool and reports it through the event bus.
class AsyncBatchProcessor {
public:
    /// Id that no batch has used before.
    [[nodiscard]] static std::uint64_t new_batch_id() noexcept;
    /// Starts the batch and returns without waiting for it.
    ///
    /// `request` is moved into the coroutine frame, so the caller's copies may
    /// die as soon as this function returns; only `request.cancel_flag` stays
    /// shared with the caller. The coroutine is eager: it is scheduled on the
    /// pool when this function is called, whether or not the returned task is
    /// kept. Hand that task to TaskExecutor::spawn() so that shutdown() waits for it.
    ///
    /// Events published to `event_bus` (a null bus is fine, nothing is published then):
    /// - ProgressEvent before every file and once more at the end
    /// - FileFinishedEvent per file
    /// - BatchCompletedEvent at the end, with the error summary
    /// - BatchCancelledEvent instead when a stop signal was set; the file
    ///   being processed is finished first
    [[nodiscard]] static aw::tpl::threading::tasks::Task<BatchOrchestrator::BatchResult> process_batch_async(
        BatchRequest request,
        std::shared_ptr<aw::tobus::IEventBus> event_bus);
};

} // namespace aw::spoofiq::proc

#endif // AW_SPOOFIQ_PROC_ASYNC_BATCH_PROCESSOR_HPP
