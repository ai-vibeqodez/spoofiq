#include <aw/spoofiq/ui/panels/console_panel.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/ui/widgets.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <aw/spoofiq/event_bus/event_bus_manager.hpp>
#include <aw/spoofiq/core/events.hpp>
#include <aw/tpl/threading/tasks/task.hpp>
#include <imgui.h>
#include <format>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace aw::spoofiq::ui {

ConsolePanel::ConsolePanel() {
    /* Subscribe to events from event bus */
    auto bus = EventBusManager::get();
    
    progress_sub_ = bus->subscribe<core::ProgressEvent>(
        [this](const core::ProgressEvent& event) -> aw::tpl::threading::tasks::Task<void> {
            on_progress_event(event);
            co_return;
        });
    
    file_finished_sub_ = bus->subscribe<core::FileFinishedEvent>(
        [this](const core::FileFinishedEvent& event) -> aw::tpl::threading::tasks::Task<void> {
            on_file_finished_event(event);
            co_return;
        });
    
    batch_completed_sub_ = bus->subscribe<core::BatchCompletedEvent>(
        [this](const core::BatchCompletedEvent& event) -> aw::tpl::threading::tasks::Task<void> {
            on_batch_completed_event(event);
            co_return;
        });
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

void ConsolePanel::add_log(const std::string& message, int level) {
    log_buffer_.emplace_back(LogEntry{
        .message = message,
        .timestamp = format_timestamp(),
        .level = level
    });
    unread_count_++;
}

void ConsolePanel::on_progress_event(const core::ProgressEvent& event) {
    add_log(core::tr_format("console.log_progress",
                            event.processed_count + 1,
                            event.total_files,
                            event.progress_percent), 0);
}

void ConsolePanel::on_file_finished_event(const core::FileFinishedEvent& event) {
    if (event.success) {
        add_log(core::tr_format("console.log_processed",
                                event.input_filename,
                                event.output_filename), 0);
    } else {
        add_log(core::tr_format("console.log_failed",
                                event.input_filename,
                                event.error_message), 2);
    }
}

void ConsolePanel::on_batch_completed_event(const core::BatchCompletedEvent& event) {
    add_log(core::tr_format("console.log_batch_completed",
                            event.total_images,
                            event.total_videos,
                            event.total_errors),
            event.total_errors > 0 ? 1 : 0);
}

void ConsolePanel::render() {
    using core::tr;

    /* Mark as read when user views this tab */
    unread_count_ = 0;
    
    const float content_width = ImGui::GetContentRegionAvail().x;

    /* Top toolbar: filters row */
    const std::string filters_label = tr("console.filters");
    const std::string info_label = tr("console.info");
    const std::string warn_label = tr("console.warn");
    const std::string error_label = tr("console.error");
    ImGui::TextUnformatted(filters_label.c_str());
    same_line_if_fits(checkbox_width(info_label));
    labeled_checkbox(info_label, "console_info", &show_info_);
    same_line_if_fits(checkbox_width(warn_label));
    labeled_checkbox(warn_label, "console_warn", &show_warn_);
    same_line_if_fits(checkbox_width(error_label));
    labeled_checkbox(error_label, "console_error", &show_error_);

    /* Actions row */
    const std::string search_label = tr("console.search");
    const std::string clear_label = tr("console.clear");
    const std::string copy_label = tr("console.copy_all");
    const std::string auto_scroll_label = tr("console.auto_scroll");
    const float search_width = std::min(200.0f, std::max(80.0f, content_width));

    ImGui::TextUnformatted(search_label.c_str());
    same_line_if_fits(search_width);
    ImGui::SetNextItemWidth(search_width);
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
    
    for (const auto& entry : log_buffer_) {
        /* Apply level filter */
        if ((entry.level == 0 && !show_info_) ||
            (entry.level == 1 && !show_warn_) ||
            (entry.level == 2 && !show_error_)) {
            continue;
        }
        
        /* Apply search filter */
        std::string full_line = std::format("[{}] {}", entry.timestamp, entry.message);
        if (!search_filter_.PassFilter(full_line.c_str())) {
            continue;
        }
        
        /* Color based on level */
        ImVec4 color;
        switch (entry.level) {
            case 1: // warn
                color = ImVec4(1.0f, 0.84f, 0.0f, 1.0f);  // yellow
                break;
            case 2: // error
                color = ImVec4(1.0f, 0.4f, 0.4f, 1.0f);   // red
                break;
            default: // info
                color = ImVec4(0.8f, 0.8f, 0.8f, 1.0f);   // light gray
        }
        
        ImGui::TextColored(color, "[%s] %s", entry.timestamp.c_str(), entry.message.c_str());
    }
    
    if (auto_scroll_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
        ImGui::SetScrollHereY(1.0f);
    }
    
    ImGui::EndChild();
}

} // namespace aw::spoofiq::ui
