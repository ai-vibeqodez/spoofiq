#ifndef AW_SPOOFIQ_LOGGING_LOGGER_HPP
#define AW_SPOOFIQ_LOGGING_LOGGER_HPP

#include <spdlog/spdlog.h>
#include <spdlog/sinks/base_sink.h>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace aw::spoofiq {

/// Keeps the last log lines for the UI. Every method may be called from any thread.
class ImGuiConsoleSink : public spdlog::sinks::base_sink<std::mutex> {
public:
    ImGuiConsoleSink();
    /// Copy of the buffered lines, oldest first. Returns a copy on purpose: the buffer is written from pool threads.
    std::vector<std::string> get_logs();
    void clear_logs();

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override;
    void flush_() override;

private:
    static constexpr size_t MAX_LOGS = 1000;
    std::deque<std::string> logs_;  // guarded by the base sink's mutex, like every sink_it_ call
};

/// Mirrors the log lines onto stdout (info) or stderr (warnings and errors)
/// while it is enabled. It is off by default; `--cli` enables it, because
/// without a window this is the only output. Every method may be called from any thread.
class ConsoleLogSink : public spdlog::sinks::base_sink<std::mutex> {
public:
    void enable(bool on) noexcept { enabled_.store(on, std::memory_order_relaxed); }

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override;
    void flush_() override;

private:
    std::atomic<bool> enabled_{false};
};

class Logger {
public:
    /// Creates the logger if it does not exist yet. Optional: any other call creates it too, from any thread.
    static void init();
    static std::shared_ptr<spdlog::logger> get();
    static std::shared_ptr<ImGuiConsoleSink> console_sink();

    /// Also prints every log line on stdout (info) or stderr (warnings and
    /// errors). Off by default; the CLI mode turns it on. Safe at any time.
    static void enable_console_output(bool on = true) noexcept;
    
    // Convenience functions
    template <typename... Args>
    static void info(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        if (auto logger = get()) {
            logger->info(fmt, std::forward<Args>(args)...);
        }
    }
    
    template <typename... Args>
    static void warn(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        if (auto logger = get()) {
            logger->warn(fmt, std::forward<Args>(args)...);
        }
    }
    
    template <typename... Args>
    static void error(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        if (auto logger = get()) {
            logger->error(fmt, std::forward<Args>(args)...);
        }
    }
    
    template <typename... Args>
    static void debug(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        if (auto logger = get()) {
            logger->debug(fmt, std::forward<Args>(args)...);
        }
    }
};

} // namespace aw::spoofiq

#endif // AW_SPOOFIQ_LOGGING_LOGGER_HPP
