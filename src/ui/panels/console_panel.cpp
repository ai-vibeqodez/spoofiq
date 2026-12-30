#include <aw/spoofiq/ui/panels/console_panel.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/ui/labels.hpp>
#include <aw/spoofiq/ui/widgets.hpp>
#include <aw/spoofiq/event_bus/event_bus_manager.hpp>

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <format>
#include <iomanip>
#include <sstream>
#include <string>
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

/* The log lines are translated when they are written (pump() runs on the UI thread, once
   per frame), so a line keeps the language of its moment; the English ones are ASCII: the
   default font, the fallback when no font is found, draws nothing else. */

void ConsolePanel::log(const core::ProgressEvent& event) {
    /* The final progress event has no file: the completed/cancelled line says it all. */
    if (event.current_filename.empty()) {
        return;
    }
    add_log(
        core::tr_format("console.log_progress", event.processed_count + 1, event.total_files, event.current_filename),
        0);
}

void ConsolePanel::log(const core::FileFinishedEvent& event) {
    if (event.success) {
        add_log(core::tr_format("console.log_processed", event.file_index, event.total_files, event.input_filename,
                                event.output_filename),
                0);
    } else {
        add_log(core::tr_format("console.log_failed", event.file_index, event.total_files, event.input_filename,
                                event.error_message),
                2);
    }
}

void ConsolePanel::log(const core::BatchCompletedEvent& event) {
    add_log(core::tr_format("console.log_batch_completed", event.total_images, event.total_videos, event.total_errors),
            event.total_errors > 0 ? 1 : 0);
}

void ConsolePanel::log(const core::BatchCancelledEvent& event) {
    add_log(core::tr_format("console.log_batch_cancelled", event.processed_count, event.total_files,
                            event.success_count, event.error_count),
            1);
}

void ConsolePanel::pump() {
    for (auto& event : inbox_->drain()) {
        std::visit([this](const auto& alternative) { log(alternative); }, event);
    }
}

void ConsolePanel::render() {
    using core::tr;

    /* The tab is being drawn, so everything that arrived since the last pump is seen now. */
    pump();
    unread_count_ = 0;

    /* Top toolbar: the filters, then search and the buttons. Each item goes on the row of
       the previous one only while it fits, so the long translations of a narrow window wrap
       instead of being cut off. The checkboxes are labeled_checkbox(): their ImGui IDs do not
       change with the language. */
    const std::string filters_label = tr("console.filters");
    const std::string info_label = tr("console.info");
    const std::string warn_label = tr("console.warn");
    const std::string error_label = tr("console.error");
    const std::string search_label = tr("console.search");
    const std::string clear_label = tr("console.clear");
    const std::string copy_label = tr("console.copy_all");
    const std::string auto_scroll_label = tr("console.auto_scroll");

    ImGui::TextUnformatted(filters_label.c_str());
    same_line_if_fits(checkbox_width(info_label));
    labeled_checkbox(info_label, "console_info", &show_info_);
    same_line_if_fits(checkbox_width(warn_label));
    labeled_checkbox(warn_label, "console_warn", &show_warn_);
    same_line_if_fits(checkbox_width(error_label));
    labeled_checkbox(error_label, "console_error", &show_error_);

    const float search_width = std::min(200.0f, std::max(80.0f, ImGui::GetContentRegionAvail().x));
    same_line_if_fits(text_width(search_label) + ImGui::GetStyle().ItemInnerSpacing.x + search_width);
    ImGui::TextUnformatted(search_label.c_str());
    ImGui::SameLine();
    search_filter_.Draw("##search", search_width);

    same_line_if_fits(button_width(clear_label));
    if (ImGui::Button(stable_label(clear_label, "console_clear").c_str())) {
        log_buffer_.clear();
        unread_count_ = 0;
    }

    same_line_if_fits(button_width(copy_label));
    if (ImGui::Button(stable_label(copy_label, "console_copy_all").c_str())) {
        std::string clipboard_text;
        for (const auto& entry : log_buffer_) {
            clipboard_text += std::format("[{}] {}\n", entry.timestamp, entry.message);
        }
        ImGui::SetClipboardText(clipboard_text.c_str());
    }

    same_line_if_fits(checkbox_width(auto_scroll_label));
    labeled_checkbox(auto_scroll_label, "console_auto_scroll", &auto_scroll_);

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
