#include <aw/spoofiq/logging/logger.hpp>

#include <iostream>
#include <ostream>

namespace aw::spoofiq {

ImGuiConsoleSink::ImGuiConsoleSink() = default;

void ImGuiConsoleSink::sink_it_(const spdlog::details::log_msg& msg) {
    std::string formatted = fmt::format("[{}] {}", spdlog::level::to_string_view(msg.level), msg.payload);
    logs_.push_back(std::move(formatted));
    if (logs_.size() > MAX_LOGS) {
        logs_.pop_front();
    }
}

void ImGuiConsoleSink::flush_() {}

void ConsoleLogSink::sink_it_(const spdlog::details::log_msg& msg) {
    if (!enabled_.load(std::memory_order_relaxed)) {
        return;
    }
    std::ostream& out = msg.level >= spdlog::level::warn ? std::cerr : std::cout;
    /* Line by line and flushed: a CLI run may end abruptly, nothing may be lost in a buffer. */
    out << fmt::format("[{}] {}", spdlog::level::to_string_view(msg.level), msg.payload) << '\n' << std::flush;
}

void ConsoleLogSink::flush_() {
    std::cout.flush();
    std::cerr.flush();
}

std::vector<std::string> ImGuiConsoleSink::get_logs() {
    /* The base class holds this mutex during sink_it_; a reader needs the same one. */
    const std::lock_guard lock(mutex_);
    return {logs_.begin(), logs_.end()};
}

void ImGuiConsoleSink::clear_logs() {
    const std::lock_guard lock(mutex_);
    logs_.clear();
}

namespace {

struct LoggerState {
    std::shared_ptr<ImGuiConsoleSink> console_sink = std::make_shared<ImGuiConsoleSink>();
    std::shared_ptr<ConsoleLogSink> console_log = std::make_shared<ConsoleLogSink>();
    std::shared_ptr<spdlog::logger> logger = [this] {
        const std::vector<spdlog::sink_ptr> sinks{console_sink, console_log};
        auto created = std::make_shared<spdlog::logger>("spoofiq", sinks.begin(), sinks.end());
        created->set_level(spdlog::level::info);
        created->set_pattern("%Y-%m-%d %H:%M:%S");
        spdlog::register_logger(created);
        return created;
    }();
};

/* Built on first use, by whatever thread logs first; C++ guarantees that this initialization is thread-safe. */
LoggerState& logger_state() {
    static LoggerState state;
    return state;
}

} // namespace

void Logger::init() {
    static_cast<void>(logger_state());
}

std::shared_ptr<spdlog::logger> Logger::get() {
    return logger_state().logger;
}

std::shared_ptr<ImGuiConsoleSink> Logger::console_sink() {
    return logger_state().console_sink;
}

void Logger::enable_console_output(const bool on) noexcept {
    logger_state().console_log->enable(on);
}

} // namespace aw::spoofiq
