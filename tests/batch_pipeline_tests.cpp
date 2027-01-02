/* TEST-10: the GUI batch path without a window. AsyncBatchProcessor is driven
   the way BatchSpooferPanel drives it (locals for the inputs, subscriptions
   kept alive, events drained once per frame), plus TaskExecutor, the event
   inbox, the log sink and the shared settings the panels rely on. */
#include <catch2/catch_test_macros.hpp>

#include "batch_test_support.hpp"

#include <aw/spoofiq/config/config_manager.hpp>
#include <aw/spoofiq/core/events.hpp>
#include <aw/spoofiq/event_bus/batch_event_inbox.hpp>
#include <aw/spoofiq/event_bus/event_bus_manager.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/proc/async_batch_processor.hpp>
#include <aw/spoofiq/proc/batch_orchestrator.hpp>
#include <aw/spoofiq/proc/task_executor.hpp>
#include <aw/spoofiq/ui/app_context.hpp>
#include <aw/tpl/threading/tasks/task.hpp>
#include <aw/tobus/event_bus.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using aw::spoofiq::BatchEvent;
using aw::spoofiq::BatchEventInbox;
using aw::spoofiq::BatchEventSubscription;
using aw::spoofiq::core::BatchCancelledEvent;
using aw::spoofiq::core::BatchCompletedEvent;
using aw::spoofiq::core::FileFinishedEvent;
using aw::spoofiq::core::ProgressEvent;
using aw::spoofiq::proc::AsyncBatchProcessor;
using aw::spoofiq::proc::BatchOrchestrator;
using aw::spoofiq::proc::BatchRequest;
using aw::spoofiq::proc::TaskExecutor;
using aw::spoofiq::tests::support::Format;
using aw::spoofiq::tests::support::TempDir;
using Options = BatchOrchestrator::Options;
using CancelFlag = std::shared_ptr<std::atomic<bool>>;
using PlainTask = aw::tpl::threading::tasks::Task<>;
using EventBus = std::shared_ptr<aw::tobus::IEventBus>;

/* A progress event with the given numbers; what it leaves out keeps its default, as in
   the events the batch publishes. Assigned field by field: brace initialization that
   skips `current_filename` (a member without a default) warns under -Wextra. */
ProgressEvent progress_event(std::uint64_t batch_id, std::uint64_t sequence, int total_files) {
    ProgressEvent event;
    event.batch_id = batch_id;
    event.sequence = sequence;
    event.total_files = total_files;
    return event;
}

/* init() at the start of the test, shutdown() at its end, also when an assertion fails. */
struct ExecutorScope {
    ExecutorScope() { TaskExecutor::init(); }
    ~ExecutorScope() { static_cast<void>(TaskExecutor::shutdown(5s)); }
    ExecutorScope(const ExecutorScope&) = delete;
    ExecutorScope& operator=(const ExecutorScope&) = delete;
};

/* The panel's way of receiving events: an inbox the bus handlers push into
   from pool threads, subscriptions kept alive as members, drained once per
   frame on the UI thread. The accessors return the events of the active
   batch, like BatchSpooferPanel ignores everything that is not its own batch. */
class PanelLike {
public:
    explicit PanelLike(const EventBus& bus)
        : subscription_(bus, inbox_) {}

    std::uint64_t active_batch_id = 0;

    /* What BatchSpooferPanel::render() does at the start of a frame. Returns
       the number of events of the active batch that were applied. */
    int render_frame() {
        int applied = 0;
        for (auto& event : inbox_->drain()) {
            if (aw::spoofiq::batch_id_of(event) == active_batch_id) {
                ++applied;
                seen_.push_back(std::move(event));
            }
        }
        return applied;
    }

    /* Renders frames until `done` holds or the timeout runs out. */
    template <typename Pred>
    bool wait_until(Pred done, std::chrono::milliseconds timeout = 10s) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        for (;;) {
            render_frame();
            if (done()) {
                return true;
            }
            if (std::chrono::steady_clock::now() > deadline) {
                return false;
            }
            std::this_thread::sleep_for(1ms);
        }
    }

    /* The events of the active batch in publication order. The bus delivers
       them concurrently, so an event can be delivered after one that was
       published later (in a later frame, after the inbox sorted its own);
       sequence_of is the only order that means anything. */
    std::vector<const BatchEvent*> active() const {
        std::vector<const BatchEvent*> matched;
        for (const auto& event : seen_) {
            if (aw::spoofiq::batch_id_of(event) == active_batch_id) {
                matched.push_back(&event);
            }
        }
        std::ranges::sort(matched, [](const BatchEvent* a, const BatchEvent* b) {
            return aw::spoofiq::sequence_of(*a) < aw::spoofiq::sequence_of(*b);
        });
        return matched;
    }

    /* Every event of type Event that the active batch published. */
    template <typename Event>
    std::vector<const Event*> all() const {
        std::vector<const Event*> matched;
        for (const BatchEvent* event : active()) {
            if (const auto* found = std::get_if<Event>(event)) {
                matched.push_back(found);
            }
        }
        return matched;
    }

    /* The latest event of type Event that the active batch published. */
    template <typename Event>
    const Event* last() const {
        const std::vector<const Event*> matched = all<Event>();
        return matched.empty() ? nullptr : matched.back();
    }

private:
    std::shared_ptr<BatchEventInbox> inbox_ = std::make_shared<BatchEventInbox>();
    BatchEventSubscription subscription_;
    std::vector<BatchEvent> seen_;
};

/* The event with the highest sequence number: the batch published it last. */
const BatchEvent* last_published(const std::vector<const BatchEvent*>& events) {
    const BatchEvent* last = nullptr;
    for (const BatchEvent* event : events) {
        if (last == nullptr || aw::spoofiq::sequence_of(*last) < aw::spoofiq::sequence_of(*event)) {
            last = event;
        }
    }
    return last;
}

/* BatchSpooferPanel::start_batch_processing(): everything the batch needs
   lives on this stack and is gone when the function returns. */
std::uint64_t start_batch_like_panel(const fs::path& in, const fs::path& out, const CancelFlag& cancel,
                                     const EventBus& bus, std::stop_token stop = {}, Options options = {}) {
    auto found = BatchOrchestrator::collect_image_files(in);
    REQUIRE(found);
    std::vector<fs::path> input_files = std::move(*found);
    fs::path output_dir = out;
    const aw::spoofiq::DevicePreset device_preset = aw::spoofiq::tests::support::test_preset();
    const std::uint64_t batch_id = AsyncBatchProcessor::new_batch_id();

    BatchRequest request;
    request.input_files = std::move(input_files);
    request.output_dir = std::move(output_dir);
    request.device_preset = device_preset;
    request.options = options;
    request.cancel_flag = cancel;
    request.stop_token = stop;
    request.batch_id = batch_id;

    TaskExecutor::spawn(AsyncBatchProcessor::process_batch_async(std::move(request), bus));
    return batch_id;
}

struct Folders {
    fs::path in;
    fs::path out;
};

/* `count` inputs named photo_00 .. photo_(count-1). */
Folders make_batch(const fs::path& root, int count, int size = 24) {
    const fs::path in = root / "in";
    const fs::path out = root / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    for (int i = 0; i < count; ++i) {
        aw::spoofiq::tests::support::write_image(in / std::format("photo_{:02d}.jpg", i), i, Format::jpeg, size);
    }
    return {in, out};
}

/* A batch that is still running when the test gets to cancel it, however long
   the test thread is kept off the CPU: many copies of one large image, so
   the per-file work does not depend on how many files there are. */
Folders make_long_batch(const fs::path& root, int count) {
    const fs::path in = root / "in";
    const fs::path out = root / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    const fs::path first = in / "photo_000.jpg";
    constexpr int megapixel = 1000; // write_image(): width 20 + tag, here 1020 x 1024
    aw::spoofiq::tests::support::write_image(first, megapixel, Format::jpeg, 1024);
    for (int i = 1; i < count; ++i) {
        fs::copy_file(first, in / std::format("photo_{:03d}.jpg", i));
    }
    return {in, out};
}

CancelFlag fresh_cancel() {
    return std::make_shared<std::atomic<bool>>(false);
}

int output_count(const fs::path& out) {
    return static_cast<int>(aw::spoofiq::tests::support::list_files(out).size());
}

} // namespace

TEST_CASE("A batch started the way the panel does completes and reports every file", "[batch][async]") {
    ExecutorScope executor;
    aw::spoofiq::Logger::init();
    TempDir dir("async_complete");
    const fs::path in = dir.path() / "in";
    const fs::path out = dir.path() / "out";
    fs::create_directories(in);
    fs::create_directories(out);
    aw::spoofiq::tests::support::write_image(in / "a.jpg", 0);
    aw::spoofiq::tests::support::write_image(in / "b.png", 1, Format::png);
    aw::spoofiq::tests::support::write_image(in / "c.bmp", 2, Format::bmp);
    aw::spoofiq::tests::support::write_image(in / "d.jpg", 3);
    aw::spoofiq::tests::support::write_image(in / "e.jpg", 4);
    constexpr int total = 5;

    const EventBus bus = aw::spoofiq::EventBusManager::get();
    PanelLike panel(bus);

    panel.active_batch_id = start_batch_like_panel(in, out, fresh_cancel(), bus);

    /* The bus delivers every event on its own pool task, so the completed event can arrive
       before the last per-file events: wait for the whole stream, not only for its end. */
    constexpr std::size_t expected_events = 2 * static_cast<std::size_t>(total) + 3;
    const bool completed = panel.wait_until(
        [&] { return panel.last<BatchCompletedEvent>() != nullptr && panel.active().size() == expected_events; });
    REQUIRE(completed);

    /* Every file written */
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(out, total));
    for (int index = 1; index <= total; ++index) {
        CHECK(aw::spoofiq::tests::support::width_of(out / aw::spoofiq::tests::support::output_name(index)) ==
              20 + (index - 1));
    }

    /* Counts correct */
    const BatchCompletedEvent* done = panel.last<BatchCompletedEvent>();
    REQUIRE(done != nullptr);
    CHECK(done->batch_id == panel.active_batch_id);
    CHECK(done->total_images == total);
    CHECK(done->total_videos == 0);
    CHECK(done->total_errors == 0);
    CHECK(done->error_code == 0);
    CHECK(done->error_message.empty());
    CHECK(panel.last<BatchCancelledEvent>() == nullptr);

    /* One file-finished event per file, in order */
    const auto finished = panel.all<FileFinishedEvent>();
    REQUIRE(finished.size() == total);
    for (int index = 0; index < total; ++index) {
        const auto* event = finished[static_cast<std::size_t>(index)];
        CHECK(event->file_index == index + 1);
        CHECK(event->total_files == total);
        CHECK(event->success);
        CHECK(event->output_filename == aw::spoofiq::tests::support::output_name(index + 1));
    }

    /* Progress before every file, once at the start and once at the end */
    const auto progress = panel.all<ProgressEvent>();
    REQUIRE(progress.size() == total + 2);
    CHECK(progress.front()->processed_count == 0);
    CHECK(progress.front()->progress_percent == 0.0f);
    const char* const sorted[]{"a.jpg", "b.png", "c.bmp", "d.jpg", "e.jpg"};
    for (int index = 0; index < total; ++index) {
        const auto* event = progress[static_cast<std::size_t>(index) + 1];
        CHECK(event->processed_count == index);
        CHECK(event->current_filename == sorted[index]);
    }
    CHECK(progress.back()->processed_count == total);
    CHECK(progress.back()->progress_percent == 100.0f);
    CHECK(progress.back()->current_filename.empty());

    /* The whole stream arrived: initial progress, per file a progress and a
       file-finished, final progress, completed. That is 2 * total + 3 events
       with the sequence numbers 1 .. 2 * total + 3, and the completed event is
       the one published last. */
    std::vector<std::uint64_t> sequences;
    for (const BatchEvent* event : panel.active()) {
        sequences.push_back(aw::spoofiq::sequence_of(*event));
    }
    std::ranges::sort(sequences);
    std::vector<std::uint64_t> expected;
    for (std::uint64_t n = 1; n <= 2 * static_cast<std::uint64_t>(total) + 3; ++n) {
        expected.push_back(n);
    }
    CHECK(sequences == expected);
    const BatchEvent* terminal = last_published(panel.active());
    REQUIRE(terminal != nullptr);
    CHECK(std::holds_alternative<BatchCompletedEvent>(*terminal));

    /* Nothing else arrives afterwards. */
    std::this_thread::sleep_for(50ms);
    CHECK(panel.render_frame() == 0);
}

TEST_CASE("A new batch can be started right after one ended", "[batch][async]") {
    ExecutorScope executor;
    aw::spoofiq::Logger::init();
    TempDir dir("async_restart");
    const Folders first = make_batch(dir.path() / "first", 4);
    const Folders second = make_batch(dir.path() / "second", 3);

    const EventBus bus = aw::spoofiq::EventBusManager::get();
    PanelLike panel(bus);

    panel.active_batch_id = start_batch_like_panel(first.in, first.out, fresh_cancel(), bus);
    REQUIRE(panel.wait_until([&] { return panel.last<BatchCompletedEvent>() != nullptr; }));
    CHECK(panel.last<BatchCompletedEvent>()->total_images == 4);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(first.out, 4));

    /* The START button is back: start again. A late event of the first batch
       must not be taken for one of the second. */
    panel.active_batch_id = start_batch_like_panel(second.in, second.out, fresh_cancel(), bus);
    REQUIRE(panel.wait_until(
        [&] { return panel.last<BatchCompletedEvent>() != nullptr && panel.active().size() == 2 * 3 + 3; }));
    const BatchCompletedEvent* done = panel.last<BatchCompletedEvent>();
    REQUIRE(done != nullptr);
    CHECK(done->batch_id == panel.active_batch_id);
    CHECK(done->total_images == 3);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(second.out, 3));
    CHECK(panel.all<FileFinishedEvent>().size() == 3);
    CHECK(panel.active().size() == 2 * 3 + 3);
}

TEST_CASE("Cancel stops the batch after the current file with a valid partial output", "[batch][async]") {
    ExecutorScope executor;
    aw::spoofiq::Logger::init();
    TempDir dir("async_cancel");
    /* Long enough that the cancel always lands in the middle of it. */
    constexpr int total = 100;
    const Folders folders = make_long_batch(dir.path(), total);

    const EventBus bus = aw::spoofiq::EventBusManager::get();
    PanelLike panel(bus);
    const CancelFlag cancel = fresh_cancel();

    panel.active_batch_id = start_batch_like_panel(folders.in, folders.out, cancel, bus);

    bool cancel_pressed = false;
    const bool stopped = panel.wait_until([&] {
        /* The CANCEL button, pressed as soon as the first file is done. */
        if (!cancel_pressed && panel.last<FileFinishedEvent>() != nullptr) {
            cancel_pressed = true;
            cancel->store(true);
        }
        /* Initial progress, two events per processed file, final progress, cancelled. */
        const auto* cancelled = panel.last<BatchCancelledEvent>();
        return cancelled != nullptr &&
               panel.active().size() == 2 * static_cast<std::size_t>(cancelled->processed_count) + 3;
    });
    REQUIRE(stopped);

    const BatchCancelledEvent* cancelled = panel.last<BatchCancelledEvent>();
    REQUIRE(cancelled != nullptr);
    CHECK(cancelled->total_files == total);
    CHECK(cancelled->processed_count >= 1);
    CHECK(cancelled->processed_count < total);
    CHECK(cancelled->success_count == cancelled->processed_count);
    CHECK(cancelled->error_count == 0);
    CHECK(panel.last<BatchCompletedEvent>() == nullptr);

    /* IMG_0001 .. IMG_<processed>, every one a complete file, and nothing else */
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(folders.out, cancelled->processed_count));
    CHECK(output_count(folders.out) == cancelled->processed_count);
    CHECK(panel.all<FileFinishedEvent>().size() == static_cast<std::size_t>(cancelled->processed_count));
    const BatchEvent* terminal = last_published(panel.active());
    REQUIRE(terminal != nullptr);
    CHECK(std::holds_alternative<BatchCancelledEvent>(*terminal));

    /* The executor has nothing left to wait for. */
    CHECK(TaskExecutor::shutdown(5s));
}

TEST_CASE("shutdown() ends a running batch after its current file and returns once it is done",
          "[batch][async][executor]") {
    ExecutorScope executor;
    aw::spoofiq::Logger::init();
    TempDir dir("async_shutdown");
    /* Long enough that the shutdown always lands in the middle of it. */
    constexpr int total = 100;
    const Folders folders = make_long_batch(dir.path(), total);

    const EventBus bus = aw::spoofiq::EventBusManager::get();
    PanelLike panel(bus);

    /* The panel hands the executor's stop token to the batch, so that quitting the application ends it. */
    panel.active_batch_id =
        start_batch_like_panel(folders.in, folders.out, fresh_cancel(), bus, TaskExecutor::stop_token());
    REQUIRE(panel.wait_until([&] { return panel.last<FileFinishedEvent>() != nullptr; })); // it is running

    const auto started = std::chrono::steady_clock::now();
    const bool drained = TaskExecutor::shutdown(5s);
    const auto elapsed = std::chrono::steady_clock::now() - started;
    CHECK(drained);
    CHECK(elapsed < 5s);
    CHECK(TaskExecutor::stop_requested());

    /* The batch published its cancellation just before it ended; the deliveries may still be in flight. */
    REQUIRE(panel.wait_until([&] {
        const auto* cancelled = panel.last<BatchCancelledEvent>();
        return cancelled != nullptr &&
               panel.active().size() == 2 * static_cast<std::size_t>(cancelled->processed_count) + 3;
    }));
    const BatchCancelledEvent* cancelled = panel.last<BatchCancelledEvent>();
    REQUIRE(cancelled != nullptr);
    CHECK(cancelled->processed_count < total);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(folders.out, cancelled->processed_count));
    CHECK(output_count(folders.out) == cancelled->processed_count);

    /* init() re-enables the executor with a fresh stop token: a new batch runs to the end. */
    TaskExecutor::init();
    CHECK_FALSE(TaskExecutor::stop_requested());
    const Folders again = make_batch(dir.path() / "again", 3);
    panel.active_batch_id =
        start_batch_like_panel(again.in, again.out, fresh_cancel(), bus, TaskExecutor::stop_token());
    REQUIRE(panel.wait_until(
        [&] { return panel.last<BatchCompletedEvent>() != nullptr && panel.active().size() == 2 * 3 + 3; }));
    const BatchCompletedEvent* done = panel.last<BatchCompletedEvent>();
    REQUIRE(done != nullptr);
    CHECK(done->batch_id == panel.active_batch_id);
    CHECK(done->total_images == 3);
    CHECK(aw::spoofiq::tests::support::is_contiguous_output(again.out, 3));
}

TEST_CASE("shutdown() returns false while a task outlives the timeout and true once it ended", "[batch][executor]") {
    ExecutorScope executor;
    std::atomic<bool> finished{false};
    TaskExecutor::spawn(PlainTask::run([&finished] {
        std::this_thread::sleep_for(1s);
        finished.store(true);
    }));

    const auto started = std::chrono::steady_clock::now();
    CHECK_FALSE(TaskExecutor::shutdown(20ms));
    CHECK(std::chrono::steady_clock::now() - started >= 20ms);
    CHECK_FALSE(finished.load());

    CHECK(TaskExecutor::shutdown(5s));
    CHECK(finished.load());
    CHECK(TaskExecutor::shutdown(0ms)); // nothing in flight: returns at once
}

TEST_CASE("An exception escaping a spawned task is logged instead of terminating", "[batch][executor]") {
    ExecutorScope executor;
    aw::spoofiq::Logger::init();
    TaskExecutor::spawn(PlainTask::run([] { throw std::runtime_error("boom from a background task"); }));
    CHECK(TaskExecutor::shutdown(5s));
}

TEST_CASE("The inbox hands events back in publication order and drops those of another batch", "[batch][inbox]") {
    BatchEventInbox inbox;
    for (std::uint64_t n = 300; n >= 1; --n) {
        inbox.push(progress_event(7, n, 300));
    }
    const auto taken = inbox.drain();
    REQUIRE(taken.size() == 300);
    for (std::size_t i = 1; i < taken.size(); ++i) {
        CHECK(aw::spoofiq::sequence_of(taken[i - 1]) < aw::spoofiq::sequence_of(taken[i]));
    }
    CHECK(inbox.drain().empty());

    const EventBus bus = aw::spoofiq::EventBusManager::get();
    PanelLike panel(bus);
    panel.active_batch_id = 7;
    bus->publish(progress_event(7, 1, 3));
    bus->publish(progress_event(8, 1, 99)); // another batch, or a late one
    REQUIRE(panel.wait_until([&] { return !panel.active().empty(); }));
    std::this_thread::sleep_for(20ms);
    panel.render_frame();
    REQUIRE(panel.active().size() == 1);
    CHECK(std::get<ProgressEvent>(*panel.active().front()).total_files == 3);
}

TEST_CASE("Events delivered after their inbox died are dropped and other subscribers still get theirs",
          "[batch][inbox]") {
    const EventBus bus = aw::spoofiq::EventBusManager::get();

    /* A subscription outliving its inbox: the panel is gone, a delivery is still on its way. */
    std::optional<BatchEventSubscription> orphan;
    {
        auto inbox = std::make_shared<BatchEventInbox>();
        orphan.emplace(bus, inbox);
        inbox.reset();
    }

    const auto alive = std::make_shared<BatchEventInbox>();
    BatchEventSubscription alive_subscription(bus, alive);
    bus->publish(progress_event(1, 1, 42));

    bool received = false;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!received && std::chrono::steady_clock::now() < deadline) {
        for (const auto& event : alive->drain()) {
            if (const auto* progress = std::get_if<ProgressEvent>(&event)) {
                received = progress->total_files == 42;
            }
        }
        if (!received) {
            std::this_thread::sleep_for(1ms);
        }
    }
    CHECK(received);
}

TEST_CASE("Events of several concurrent batches reach one inbox whole and once each while the consumer keeps draining",
          "[batch][inbox]") {
    /* The hand-over itself, under load. Several batches publish at once, each from its own thread, as
       concurrent batches would from the pool; every event becomes one delivery task on the pool, which
       copies it and moves it into the inbox under the lock. The consumer drains in a tight loop, one
       frame each, like BatchSpooferPanel::render() once per frame. Every event has to arrive exactly
       once with its payload whole; the order is restored by the sequence number, as the panel does. */
    const EventBus bus = aw::spoofiq::EventBusManager::get();
    const auto inbox = std::make_shared<BatchEventInbox>();
    BatchEventSubscription subscription(bus, inbox);

    constexpr int batches = 6;
    constexpr int files = 300;
    constexpr std::uint64_t per_batch = 2 * static_cast<std::uint64_t>(files) + 3;
    constexpr std::size_t expected = static_cast<std::size_t>(batches) * per_batch;

    /* One batch the way AsyncBatchProcessor publishes it: progress before every file and once more at
       the end, a file-finished event per file, then completed (even numbers) or cancelled (odd). The
       payload carries the batch and the file, so that a torn or duplicated hand-over shows. */
    const auto play_batch = [&bus](std::uint64_t batch, bool cancelled) {
        std::uint64_t sequence = 0;
        bus->publish(progress_event(batch, ++sequence, files));
        for (std::uint64_t file = 1; file <= files; ++file) {
            const std::string name = std::format("photo_{}_{}.jpg", batch, file);
            ProgressEvent progress;
            progress.batch_id = batch;
            progress.sequence = ++sequence;
            progress.total_files = files;
            progress.processed_count = static_cast<int>(file - 1);
            progress.current_filename = name;
            bus->publish(progress);

            FileFinishedEvent finished;
            finished.batch_id = batch;
            finished.sequence = ++sequence;
            finished.file_index = static_cast<int>(file);
            finished.total_files = files;
            finished.input_filename = name;
            finished.output_filename = aw::spoofiq::tests::support::output_name(static_cast<int>(file));
            finished.success = true;
            bus->publish(finished);
        }
        ProgressEvent last;
        last.batch_id = batch;
        last.sequence = ++sequence;
        last.total_files = files;
        last.processed_count = files;
        last.progress_percent = 100.0f;
        bus->publish(last);
        if (cancelled) {
            BatchCancelledEvent event;
            event.batch_id = batch;
            event.sequence = ++sequence;
            event.total_files = files;
            event.processed_count = files / 2;
            bus->publish(event);
        } else {
            BatchCompletedEvent event;
            event.batch_id = batch;
            event.sequence = ++sequence;
            event.total_images = files;
            bus->publish(event);
        }
    };

    std::vector<std::thread> publishers;
    for (std::uint64_t batch = 1; batch <= batches; ++batch) {
        publishers.emplace_back([&play_batch, batch] { play_batch(batch, batch % 2 == 1); });
    }

    std::vector<BatchEvent> seen;
    seen.reserve(expected);
    const auto deadline = std::chrono::steady_clock::now() + 30s;
    while (seen.size() < expected && std::chrono::steady_clock::now() < deadline) {
        for (auto& event : inbox->drain()) {
            seen.push_back(std::move(event));
        }
    }
    for (auto& publisher : publishers) {
        publisher.join();
    }
    REQUIRE(seen.size() == expected);

    /* Once each: the sequence numbers of a batch are exactly 1 .. per_batch. */
    std::vector<std::vector<std::uint64_t>> sequences(static_cast<std::size_t>(batches) + 1);
    std::vector<int> finished_files(static_cast<std::size_t>(batches) + 1, 0);
    std::vector<int> terminal_events(static_cast<std::size_t>(batches) + 1, 0);
    for (const BatchEvent& event : seen) {
        const std::uint64_t batch = aw::spoofiq::batch_id_of(event);
        REQUIRE(batch >= 1);
        REQUIRE(batch <= batches);
        const std::size_t index = static_cast<std::size_t>(batch);
        sequences[index].push_back(aw::spoofiq::sequence_of(event));

        /* Whole: what a handler reads is what was published. */
        if (const auto* progress = std::get_if<ProgressEvent>(&event)) {
            CHECK(progress->total_files == files);
            if (progress->current_filename.empty()) {
                /* Before the first file and after the last: the first and the last event but one. */
                const bool first = progress->sequence == 1;
                const bool last = progress->sequence == per_batch - 1;
                CHECK((first || last));
            } else {
                CHECK(progress->current_filename ==
                      std::format("photo_{}_{}.jpg", batch, progress->processed_count + 1));
            }
        }
        if (const auto* finished = std::get_if<FileFinishedEvent>(&event)) {
            ++finished_files[index];
            CHECK(finished->total_files == files);
            CHECK(finished->success);
            CHECK(finished->input_filename == std::format("photo_{}_{}.jpg", batch, finished->file_index));
            CHECK(finished->output_filename == aw::spoofiq::tests::support::output_name(finished->file_index));
        }
        if (const auto* completed = std::get_if<BatchCompletedEvent>(&event)) {
            ++terminal_events[index];
            CHECK(batch % 2 == 0); // the even batches completed
            CHECK(completed->total_images == files);
            CHECK(completed->sequence == per_batch); // published last
        }
        if (const auto* cancelled = std::get_if<BatchCancelledEvent>(&event)) {
            ++terminal_events[index];
            CHECK(batch % 2 == 1); // the odd ones were cancelled
            CHECK(cancelled->processed_count == files / 2);
            CHECK(cancelled->sequence == per_batch);
        }
    }
    std::vector<std::uint64_t> wanted;
    for (std::uint64_t n = 1; n <= per_batch; ++n) {
        wanted.push_back(n);
    }
    for (std::uint64_t batch = 1; batch <= batches; ++batch) {
        const std::size_t index = static_cast<std::size_t>(batch);
        std::ranges::sort(sequences[index]);
        CHECK(sequences[index] == wanted);
        CHECK(finished_files[index] == files);
        CHECK(terminal_events[index] == 1);
    }

    /* The deliveries are over before the subscription goes: nothing else arrives. */
    bus->drain().wait();
    CHECK(inbox->drain().empty());
}

TEST_CASE("The console sink can be read and cleared while other threads log", "[batch][logging]") {
    aw::spoofiq::Logger::init();
    const auto sink = aw::spoofiq::Logger::console_sink();
    sink->clear_logs();

    constexpr int threads = 4;
    constexpr int lines = 500;
    std::vector<std::thread> loggers;
    for (int thread = 0; thread < threads; ++thread) {
        loggers.emplace_back([thread] {
            for (int line = 0; line < lines; ++line) {
                aw::spoofiq::Logger::info("thread {} line {}", thread, line);
            }
        });
    }
    for (int round = 0; round < 200; ++round) {
        static_cast<void>(sink->get_logs());
        sink->clear_logs();
    }
    for (auto& logger : loggers) {
        logger.join();
    }
    CHECK(sink->get_logs().size() <= 1000);
}

TEST_CASE("All panels share one settings object: a theme change does not roll back a preset edit",
          "[batch][settings]") {
    TempDir dir("settings");
    const auto env = aw::spoofiq::tests::support::ScopedEnv::config_home(dir.path());

    {
        aw::spoofiq::ui::AppContext context;
        aw::spoofiq::AppSettings& settings = context.settings();
        REQUIRE_FALSE(settings.presets.empty());

        /* What PresetsPanel::apply_edited_preset() does, followed by its save. */
        const std::string edited = "Edited on the Presets tab";
        settings.presets[0].name = edited;
        CHECK(context.save());

        /* What AppearancePanel does next used to write its own, older copy of the settings back. */
        settings.theme = "Light";
        CHECK(context.save());

        /* What the next start reads: both changes, because there was only ever one object. */
        const auto reloaded = aw::spoofiq::ConfigManager::load();
        CHECK(reloaded.problems.empty());
        CHECK(reloaded.settings.presets[0].name == edited);
        CHECK(reloaded.settings.theme == "Light");
    }
}

/* ---------- the metadata variation on the panel's path (F-1, F-2) ---------- */

namespace {

std::string file_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

/* The panel's path goes through process_one() file by file, with the options copied into
   every pool task: it has to write the same files as process_batch(), from one seed and one
   base time for the whole batch, not one per file. */
TEST_CASE("A batch on the panel's path varies its files exactly like process_batch()", "[batch][async][variation]") {
    ExecutorScope executor;
    aw::spoofiq::Logger::init();
    TempDir dir("async_variation");
    const Folders folders = make_batch(dir.path(), 4);
    const fs::path sync_out = dir.path() / "sync";
    fs::create_directories(sync_out);
    Options options{.variation = {.randomize_gps = true,
                                  .gps_radius_meters = 150,
                                  .base_datetime = "2024-09-30T14:23:45",
                                  .shift_timestamp = true,
                                  .shift_seconds = 45,
                                  .jitter_seconds = 10,
                                  .seed = 5}};
    std::atomic<bool> cancel_flag{false};
    std::atomic<int> processed{0};
    auto inputs = BatchOrchestrator::collect_image_files(folders.in);
    REQUIRE(inputs);
    REQUIRE(BatchOrchestrator::process_batch(*inputs, sync_out, aw::spoofiq::tests::support::test_preset(), options,
                                             cancel_flag, processed));

    const EventBus bus = aw::spoofiq::EventBusManager::get();
    PanelLike panel(bus);
    panel.active_batch_id = start_batch_like_panel(folders.in, folders.out, fresh_cancel(), bus, {}, options);
    const bool completed = panel.wait_until([&] { return panel.last<BatchCompletedEvent>() != nullptr; });
    REQUIRE(completed);
    CHECK(panel.last<BatchCompletedEvent>()->total_images == 4);
    CHECK(panel.last<BatchCompletedEvent>()->total_errors == 0);

    /* The same files to the byte, whichever path wrote them. */
    for (int index = 1; index <= 4; ++index) {
        const std::string name = aw::spoofiq::tests::support::output_name(index);
        INFO(name);
        CHECK(file_bytes(folders.out / name) == file_bytes(sync_out / name));
    }
}

/* Nothing validates the settings before a batch starts when the panel is not the caller:
   a variation that cannot be used fails every file with the reason, and writes nothing. */
TEST_CASE("A batch on the panel's path fails every file with the reason when the variation cannot be used",
          "[batch][async][variation]") {
    ExecutorScope executor;
    aw::spoofiq::Logger::init();
    TempDir dir("async_bad_variation");
    const Folders folders = make_batch(dir.path(), 3);
    Options options{.variation = {.base_datetime = "not a time", .shift_timestamp = true}};

    const EventBus bus = aw::spoofiq::EventBusManager::get();
    PanelLike panel(bus);
    panel.active_batch_id = start_batch_like_panel(folders.in, folders.out, fresh_cancel(), bus, {}, options);
    const bool completed = panel.wait_until([&] { return panel.last<BatchCompletedEvent>() != nullptr; });
    REQUIRE(completed);
    const BatchCompletedEvent* done = panel.last<BatchCompletedEvent>();
    REQUIRE(done != nullptr);
    CHECK(done->total_images == 0);
    CHECK(done->total_errors == 3);
    CHECK(done->error_message.contains("Invalid base time"));
    CHECK(aw::spoofiq::tests::support::list_files(folders.out).empty());
}
