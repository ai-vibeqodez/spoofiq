#ifndef AW_SPOOFIQ_UI_PANELS_BATCH_SPOOFER_PANEL_HPP
#define AW_SPOOFIQ_UI_PANELS_BATCH_SPOOFER_PANEL_HPP

#include <aw/spoofiq/core/types.hpp>
#include <aw/spoofiq/core/events.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/core/metadata.hpp>
#include <aw/spoofiq/event_bus/batch_event_inbox.hpp>
#include <aw/spoofiq/ui/app_context.hpp>
#include <aw/tpl/threading/tasks/task.hpp>
#include <aw/tobus/tobus.hpp>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace aw::spoofiq::ui {

class BatchSpooferPanel : public IPanel {
public:
    explicit BatchSpooferPanel(AppContext& context);
    ~BatchSpooferPanel() override;

    PanelId id() const override { return PanelId::BatchSpoofer; }
    std::string name() const override { return core::tr("tab.batch_spoofer"); }
    void render() override;

private:
    AppContext& context_;

    std::string input_folder_;
    std::vector<std::string> available_presets_; // cached preset names for combo
    int selected_preset_idx_ = 0;

    /* File count for the START button. Rescanned only when the folder text changes. */
    std::string scanned_folder_;
    int cached_file_count_ = 0;
    int cached_unsupported_count_ = 0; // TIFF files in the folder: not inputs, but worth a note

    /* UI-thread state. The batch runs on a pool; its events arrive through
       inbox_ and are applied in drain_events(), once per frame. */
    bool processing_ = false;
    bool cancel_requested_ = false;
    bool settings_dirty_ = false;
    int total_files_ = 0;
    int processed_count_ = 0;
    float progress_percent_ = 0.0f;
    std::string status_message_;
    std::uint64_t active_batch_id_ = 0;

    /* Shared with the running batch, which may outlive this panel. */
    std::shared_ptr<std::atomic<bool>> cancel_flag_;

    std::shared_ptr<aw::tobus::IEventBus> event_bus_;
    std::shared_ptr<BatchEventInbox> inbox_;
    BatchEventSubscription subscription_;

    void sync_preset_list();
    int cached_input_count();
    void mark_settings_changed();
    void save_settings_if_changed();
    void draw_metadata_variation();
    void start_batch_processing();
    void drain_events();
    void apply(const core::ProgressEvent& event);
    void apply(const core::FileFinishedEvent& event);
    void apply(const core::BatchCompletedEvent& event);
    void apply(const core::BatchCancelledEvent& event);
};

} // namespace aw::spoofiq::ui

#endif // AW_SPOOFIQ_UI_PANELS_BATCH_SPOOFER_PANEL_HPP
