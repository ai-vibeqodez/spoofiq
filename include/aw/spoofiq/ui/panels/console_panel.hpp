#ifndef AW_SPOOFIQ_UI_PANELS_CONSOLE_PANEL_HPP
#define AW_SPOOFIQ_UI_PANELS_CONSOLE_PANEL_HPP

#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/core/events.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/event_bus/batch_event_inbox.hpp>
#include <aw/tobus/tobus.hpp>
#include <imgui.h>
#include <memory>
#include <string>
#include <vector>

namespace aw::spoofiq::ui {

struct LogEntry {
    std::string message;
    std::string timestamp;
    int level = 0; // 0=info, 1=warn, 2=error
};

class ConsolePanel : public IPanel {
public:
    ConsolePanel();
    ~ConsolePanel() override;
    void render() override;
    PanelId id() const override;
    std::string name() const override { return core::tr("tab.console"); }

    /// Moves the batch events that arrived since the last call into the log
    /// buffer. Call it once per frame on the UI thread, whether or not the tab
    /// is visible, so that get_unread_count() is right.
    void pump();

    int get_unread_count() const { return unread_count_; }
    void mark_read() { unread_count_ = 0; }

private:
    /* Oldest lines are dropped beyond this: a long batch must not slow the frame down. */
    static constexpr size_t max_log_entries = 5000;

    bool auto_scroll_ = true;
    bool show_info_ = true;
    bool show_warn_ = true;
    bool show_error_ = true;
    ImGuiTextFilter search_filter_;
    std::vector<LogEntry> log_buffer_;
    std::vector<int> visible_; // entries passing the filters; rebuilt every frame
    int unread_count_ = 0;

    /* Batch events arrive on pool threads: the handlers only push them into
       inbox_, pump() turns them into log lines on the UI thread. */
    std::shared_ptr<BatchEventInbox> inbox_;
    BatchEventSubscription subscription_;

    void log(const core::ProgressEvent& event);
    void log(const core::FileFinishedEvent& event);
    void log(const core::BatchCompletedEvent& event);
    void log(const core::BatchCancelledEvent& event);
    void add_log(std::string message, int level);
    std::string format_timestamp() const;
};

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_PANELS_CONSOLE_PANEL_HPP
