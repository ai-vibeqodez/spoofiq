#include <aw/spoofiq/ui/panels/console_panel.hpp>
#include <aw/spoofiq/event_bus/event_bus_manager.hpp>
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <format>
#include <iomanip>
#include <sstream>
#include <utility>
#include <variant>

namespace aw::spoofiq::ui {

ConsolePanel::ConsolePanel() {
    auto bus = EventBusManager::get();
    inbox_ = std::make_shared<BatchEventInbox>();
    subscription_ = BatchEventSubscription(bus, inbox_);
}

ConsolePanel::~ConsolePanel() = default;

PanelId ConsolePanel::id() const {
    return PanelId::Console;
}

std::string ConsolePanel::format_timestamp() const {
    auto now = std::chrono::system_clock::now();
    auto time_t_now = std::chrono::system_clock::to_time_t(now);
    std::tm tm_now = {};
#ifdef _WIN32
    localtime_s(&tm_now, &time_t_now);
#else
    localtime_r(&time_t_now, &tm_now);
#endif

    std::ostringstream oss;
    oss << std::put_time(&tm_now, "%H:%M:%S");
    return oss.str();
}

void ConsolePanel::add_log(std::string message, int level) {
    log_buffer_.push_back(LogEntry{.message = std::move(message), .timestamp = format_timestamp(), .level = level});
    if (log_buffer_.size() > max_log_entries) {
        log_buffer_.erase(log_buffer_.begin(), log_buffer_.end() - static_cast<std::ptrdiff_t>(max_log_entries));
    }
    unread_count_++;
}

void ConsolePanel::log(const core::ProgressEvent& event) {
    /* The final progress event has no file: the completed/cancelled line says it all. */
    if (event.current_filename.empty()) {
        return;
    }
    add_log(std::format("[Progress] {}/{}: {}", event.processed_count + 1, event.total_files, event.current_filename),
            0);
}

void ConsolePanel::log(const core::FileFinishedEvent& event) {
    if (event.success) {
        add_log(std::format("[ok] {}/{}: {} -> {}", event.file_index, event.total_files, event.input_filename,
                            event.output_filename),
                0);
    } else {
        add_log(std::format("[FAIL] {}/{}: {} - {}", event.file_index, event.total_files, event.input_filename,
                            event.error_message),
                2);
    }
}

void ConsolePanel::log(const core::BatchCompletedEvent& event) {
    add_log(std::format("Batch completed: {} images, {} videos, {} errors", event.total_images, event.total_videos,
                        event.total_errors),
            event.total_errors > 0 ? 1 : 0);
}

void ConsolePanel::log(const core::BatchCancelledEvent& event) {
    add_log(std::format("Batch cancelled after {} of {} files: {} written, {} failed", event.processed_count,
                        event.total_files, event.success_count, event.error_count),
            1);
}

void ConsolePanel::pump() {
    for (auto& event : inbox_->drain()) {
        std::visit([this](const auto& alternative) { log(alternative); }, event);
    }
}

void ConsolePanel::render() {
    /* The tab is being drawn, so everything that arrived since the last pump is seen now. */
    pump();
    unread_count_ = 0;

    /* Top toolbar: filters + search + buttons */
    ImGui::Text("Filters:");
    ImGui::SameLine();
    ImGui::Checkbox("Info", &show_info_);
    ImGui::SameLine();
    ImGui::Checkbox("Warn", &show_warn_);
    ImGui::SameLine();
    ImGui::Checkbox("Error", &show_error_);

    ImGui::SameLine(0, 20);
    ImGui::Text("Search:");
    ImGui::SameLine();
    search_filter_.Draw("##search", 200.0f);

    ImGui::SameLine(0, 20);
    if (ImGui::Button("Clear", ImVec2(60, 0))) {
        log_buffer_.clear();
        unread_count_ = 0;
    }

    ImGui::SameLine();
    if (ImGui::Button("Copy All", ImVec2(80, 0))) {
        std::string clipboard_text;
        for (const auto& entry : log_buffer_) {
            clipboard_text += std::format("[{}] {}\n", entry.timestamp, entry.message);
        }
        ImGui::SetClipboardText(clipboard_text.c_str());
    }

    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &auto_scroll_);

    ImGui::Separator();

    /* Log display region */
    ImGui::BeginChild("LogRegion", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);

    /* Filter first, then draw only the rows that are on screen. */
    visible_.clear();
    for (int i = 0; i < static_cast<int>(log_buffer_.size()); ++i) {
        const LogEntry& entry = log_buffer_[static_cast<size_t>(i)];
        if ((entry.level == 0 && !show_info_) || (entry.level == 1 && !show_warn_) ||
            (entry.level == 2 && !show_error_)) {
            continue;
        }
        if (!search_filter_.PassFilter(entry.message.c_str())) {
            continue;
        }
        visible_.push_back(i);
    }

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible_.size()));
    while (clipper.Step()) {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            const LogEntry& entry = log_buffer_[static_cast<size_t>(visible_[static_cast<size_t>(row)])];

            /* Color based on level */
            ImVec4 color;
            switch (entry.level) {
            case 1:                                      // warn
                color = ImVec4(1.0f, 0.84f, 0.0f, 1.0f); // yellow
                break;
            case 2:                                     // error
                color = ImVec4(1.0f, 0.4f, 0.4f, 1.0f); // red
                break;
            default:                                    // info
                color = ImVec4(0.8f, 0.8f, 0.8f, 1.0f); // light gray
            }
            ImGui::TextColored(color, "[%s] %s", entry.timestamp.c_str(), entry.message.c_str());
        }
    }

    if (auto_scroll_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
        ImGui::SetScrollHereY(1.0f);
    }

    ImGui::EndChild();
}

} // namespace aw::spoofiq::ui
