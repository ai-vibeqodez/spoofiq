#ifndef AW_SPOOFIQ_EVENT_BUS_BATCH_EVENT_INBOX_HPP
#define AW_SPOOFIQ_EVENT_BUS_BATCH_EVENT_INBOX_HPP

#include <aw/spoofiq/core/events.hpp>
#include <aw/tobus/event_bus.hpp>
#include <aw/tpl/threading/tasks/task.hpp>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <variant>
#include <vector>

namespace aw::spoofiq {

/// Any event a batch publishes.
using BatchEvent =
    std::variant<core::ProgressEvent, core::FileFinishedEvent, core::BatchCompletedEvent, core::BatchCancelledEvent>;

/// The batch an event belongs to.
[[nodiscard]] inline std::uint64_t batch_id_of(const BatchEvent& event) {
    return std::visit([](const auto& alternative) { return alternative.batch_id; }, event);
}

/// Where the event came in the publication order of its batch.
[[nodiscard]] inline std::uint64_t sequence_of(const BatchEvent& event) {
    return std::visit([](const auto& alternative) { return alternative.sequence; }, event);
}

/// Mailbox between the event bus and one consumer thread.
///
/// The bus runs its handlers on pool threads, in no particular order; they only
/// push. The consumer calls drain() on its own thread, once per frame, and
/// gets the pending events back in publication order.
class BatchEventInbox {
public:
    /// Any thread.
    void push(BatchEvent event) {
        const std::lock_guard lock(mutex_);
        pending_.push_back(std::move(event));
    }

    /// Consumer thread: takes everything that is pending, in publication order.
    [[nodiscard]] std::vector<BatchEvent> drain() {
        const std::lock_guard lock(mutex_);
        std::vector<BatchEvent> taken;
        taken.swap(pending_);
        std::stable_sort(taken.begin(), taken.end(),
                         [](const BatchEvent& a, const BatchEvent& b) { return sequence_of(a) < sequence_of(b); });
        return taken;
    }

private:
    std::mutex mutex_;
    std::vector<BatchEvent> pending_; // guarded by mutex_
};

/// Subscribes an inbox to every batch event and keeps those subscriptions
/// alive: tobus unsubscribes the moment a Subscription is destroyed, so the
/// returned object has to live as long as the inbox should receive events.
/// The handlers hold the inbox weakly: an event delivered after the inbox died
/// is dropped instead of touching freed memory.
class BatchEventSubscription {
public:
    BatchEventSubscription() = default;

    BatchEventSubscription(const std::shared_ptr<aw::tobus::IEventBus>& bus,
                           const std::shared_ptr<BatchEventInbox>& inbox)
        : progress_(subscribe_inbox<core::ProgressEvent>(bus, inbox)),
          file_finished_(subscribe_inbox<core::FileFinishedEvent>(bus, inbox)),
          completed_(subscribe_inbox<core::BatchCompletedEvent>(bus, inbox)),
          cancelled_(subscribe_inbox<core::BatchCancelledEvent>(bus, inbox)) {}

    BatchEventSubscription(const BatchEventSubscription&) = delete;
    BatchEventSubscription& operator=(const BatchEventSubscription&) = delete;
    BatchEventSubscription(BatchEventSubscription&&) noexcept = default;
    BatchEventSubscription& operator=(BatchEventSubscription&&) noexcept = default;

private:
    /* The coroutine the bus runs for one event. The event is taken by value: the bus lends its
       reference only until the returned task completes. */
    template <typename Event>
    static aw::tpl::threading::tasks::Task<void> deliver(std::weak_ptr<BatchEventInbox> inbox, Event event) {
        if (const auto alive = inbox.lock()) {
            alive->push(std::move(event));
        }
        co_return;
    }

    template <typename Event>
    [[nodiscard]] static aw::tobus::Subscription subscribe_inbox(const std::shared_ptr<aw::tobus::IEventBus>& bus,
                                                                 const std::weak_ptr<BatchEventInbox>& inbox) {
        if (!bus) {
            return {};
        }
        return bus->subscribe<Event>([inbox](const Event& event) { return deliver(inbox, event); });
    }

    aw::tobus::Subscription progress_;
    aw::tobus::Subscription file_finished_;
    aw::tobus::Subscription completed_;
    aw::tobus::Subscription cancelled_;
};

} // namespace aw::spoofiq

#endif // AW_SPOOFIQ_EVENT_BUS_BATCH_EVENT_INBOX_HPP
