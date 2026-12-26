#ifndef AW_SPOOFIQ_PROC_TASK_EXECUTOR_HPP
#define AW_SPOOFIQ_PROC_TASK_EXECUTOR_HPP

#include <aw/tpl/threading/thread_pool.hpp>
#include <aw/tpl/threading/tasks/task.hpp>
#include <chrono>
#include <exception>
#include <stop_token>
#include <type_traits>
#include <utility>

namespace aw::spoofiq::proc {

/// Runs fire-and-forget tasks on aw::tpl's global thread pool and keeps track
/// of them, so that the application can wait for them before it exits.
///
/// Call init() once at startup, before the first task, and shutdown() before
/// leaving main(): a task that is still running when the process is torn down
/// would use destroyed globals.
class TaskExecutor {
public:
    /// Makes the executor ready to accept tasks. Calling it again after
    /// shutdown() re-enables it with a fresh stop token.
    static void init();

    /// Asks every task to stop and waits up to `timeout` for the tasks spawned
    /// so far to finish. Returns true if they all did; false if some are still
    /// running. Those keep running: do not destroy what they use.
    static bool shutdown(std::chrono::milliseconds timeout = std::chrono::milliseconds(5000));

    /// Spawn a task on the thread pool. The task is already running when this
    /// returns (aw::tpl tasks are eager); it finishes in the background and its
    /// result is discarded. An exception escaping the task is logged, never rethrown.
    template <typename T>
    static void spawn(aw::tpl::threading::tasks::Task<T> task) {
        task_started();
        static_cast<void>(supervise(std::move(task)));
    }

    /// Stop signal raised by shutdown(); hand it to long-running work so that
    /// it finishes early (see BatchRequest::stop_token).
    [[nodiscard]] static std::stop_token stop_token();

    /// True once shutdown() was called, until init() is called again.
    [[nodiscard]] static bool stop_requested();

    /// Get the global thread pool instance (for advanced usage).
    [[nodiscard]] static aw::tpl::threading::ThreadPool& get();

private:
    /* Runs on the pool: waits for `task`, then reports the completion to
       shutdown(). A coroutine of our own rather than aw::tpl's co_spawn with a
       TaskGroup, because shutdown() needs a timed wait. */
    template <typename T>
    static aw::tpl::threading::tasks::Task<void> supervise(aw::tpl::threading::tasks::Task<T> task) {
        std::exception_ptr error;
        try {
            /* co_await takes the result out of the task, and that is what releases it: spawn()
               discards it, but it cannot simply be dropped, since Task<T> marks it nodiscard. */
            if constexpr (std::is_void_v<T>) {
                co_await task;
            } else {
                [[maybe_unused]] T result = co_await task;
            }
        } catch (...) {
            error = std::current_exception();
        }
        task = {};  // the result is nobody's to read: release the handle before reporting
        task_finished(error);
    }

    static void task_started();
    static void task_finished(const std::exception_ptr& error) noexcept;
};

} // namespace aw::spoofiq::proc

#endif // AW_SPOOFIQ_PROC_TASK_EXECUTOR_HPP
