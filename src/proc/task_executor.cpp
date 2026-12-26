#include <aw/spoofiq/proc/task_executor.hpp>
#include <aw/spoofiq/logging/logger.hpp>

#include <condition_variable>
#include <cstddef>
#include <exception>
#include <mutex>
#include <stop_token>

namespace aw::spoofiq::proc {

namespace {

struct ExecutorState {
    std::mutex mutex;
    std::condition_variable finished; // signalled whenever in_flight drops
    std::size_t in_flight = 0;        // tasks spawned and not finished yet; guarded by mutex
    std::stop_source stop_source;     // raised by shutdown(); guarded by mutex
};

/* Constructed on first use. init() touches it before the thread pool exists,
   so it outlives the pool and with it the last task that reports to it. */
ExecutorState& state() {
    static ExecutorState instance;
    return instance;
}

} // namespace

void TaskExecutor::init() {
    ExecutorState& s = state();
    {
        const std::lock_guard lock(s.mutex);
        /* A fresh token: the ones handed out before the previous shutdown stay stopped. */
        if (s.stop_source.stop_requested()) {
            s.stop_source = std::stop_source{};
        }
    }
    static_cast<void>(get()); // create the pool here, on the calling thread, not inside the first task
}

bool TaskExecutor::shutdown(std::chrono::milliseconds timeout) {
    ExecutorState& s = state();
    {
        const std::lock_guard lock(s.mutex);
        s.stop_source.request_stop();
    }

    std::unique_lock lock(s.mutex);
    const bool drained = s.finished.wait_for(lock, timeout, [&] { return s.in_flight == 0; });
    if (!drained) {
        Logger::error("{} background task(s) still running {} ms after shutdown was requested", s.in_flight,
                      timeout.count());
    }
    return drained;
}

std::stop_token TaskExecutor::stop_token() {
    const std::lock_guard lock(state().mutex);
    return state().stop_source.get_token();
}

bool TaskExecutor::stop_requested() {
    const std::lock_guard lock(state().mutex);
    return state().stop_source.stop_requested();
}

aw::tpl::threading::ThreadPool& TaskExecutor::get() {
    return aw::tpl::threading::ThreadPool::global();
}

void TaskExecutor::task_started() {
    ExecutorState& s = state();
    const std::lock_guard lock(s.mutex);
    ++s.in_flight;
}

void TaskExecutor::task_finished(const std::exception_ptr& error) noexcept {
    if (error) {
        try {
            std::rethrow_exception(error);
        } catch (const std::exception& e) {
            Logger::error("Background task failed: {}", e.what());
        } catch (...) {
            Logger::error("Background task failed: unknown exception");
        }
    }

    ExecutorState& s = state();
    {
        const std::lock_guard lock(s.mutex);
        --s.in_flight;
    }
    s.finished.notify_all();
}

} // namespace aw::spoofiq::proc
