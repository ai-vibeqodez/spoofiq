#include <aw/spoofiq/ui/panels/batch_spoofer_panel.hpp>
#include <aw/spoofiq/ui/error_dialog.hpp>
#include <aw/spoofiq/core/i18n.hpp>
#include <aw/spoofiq/ui/widgets.hpp>
#include <aw/spoofiq/proc/async_batch_processor.hpp>
#include <aw/spoofiq/proc/batch_orchestrator.hpp>
#include <aw/spoofiq/proc/task_executor.hpp>
#include <aw/spoofiq/event_bus/event_bus_manager.hpp>
#include <aw/spoofiq/logging/logger.hpp>

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace aw::spoofiq::ui {

/* Cross-platform safe string copy */
static inline void safe_strncpy(char* dest, size_t dest_size, const char* src) {
#ifdef _WIN32
    strncpy_s(dest, dest_size, src, _TRUNCATE);
#else
    std::strncpy(dest, src, dest_size - 1);
    dest[dest_size - 1] = '\0';
#endif
}

BatchSpooferPanel::BatchSpooferPanel(AppContext& context)
    : context_(context),
      input_folder_(context.settings().last_input_directory) {
    sync_preset_list();
    Logger::info("Loaded config: {} presets available", context.settings().presets.size());

    /* The subscriptions are members: tobus unsubscribes as soon as a Subscription is destroyed. */
    event_bus_ = EventBusManager::get();
    inbox_ = std::make_shared<BatchEventInbox>();
    subscription_ = BatchEventSubscription(event_bus_, inbox_);
}

BatchSpooferPanel::~BatchSpooferPanel() {
    /* Nobody is left to show the result of a running batch. */
    if (cancel_flag_) {
        cancel_flag_->store(true);
    }
}

void BatchSpooferPanel::sync_preset_list() {
    const auto& presets = context_.settings().presets;
    available_presets_.clear();
    for (const auto& preset : presets) {
        available_presets_.push_back(preset.name);
    }

    /* The selected id is the source of truth: the Presets tab may have added or removed presets. */
    selected_preset_idx_ = -1;
    for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
        if (presets[static_cast<size_t>(i)].id == context_.settings().selected_preset_id) {
            selected_preset_idx_ = i;
            break;
        }
    }
    if (selected_preset_idx_ < 0 && !presets.empty()) {
        selected_preset_idx_ = 0;
        context_.settings().selected_preset_id = presets.front().id;
    }
}

int BatchSpooferPanel::cached_input_count() {
    if (scanned_folder_ == input_folder_) {
        return cached_file_count_;
    }
    scanned_folder_ = input_folder_;
    std::vector<std::filesystem::path> unsupported;
    const auto files = proc::BatchOrchestrator::collect_image_files(std::filesystem::path(input_folder_), &unsupported);
    cached_file_count_ = files ? static_cast<int>(files->size()) : 0;
    cached_unsupported_count_ = static_cast<int>(unsupported.size());
    return cached_file_count_;
}

void BatchSpooferPanel::mark_settings_changed() {
    settings_dirty_ = true;
}

void BatchSpooferPanel::save_settings_if_changed() {
    if (!settings_dirty_) {
        return;
    }
    settings_dirty_ = false;
    context_.save();
}

void BatchSpooferPanel::apply(const core::ProgressEvent& event) {
    /* Events can overtake each other on the bus; the display only moves forward. */
    total_files_ = std::max(total_files_, event.total_files);
    processed_count_ = std::max(processed_count_, event.processed_count);
    progress_percent_ = std::max(progress_percent_, event.progress_percent);
}

void BatchSpooferPanel::apply(const core::FileFinishedEvent& /*event*/) {
    /* Per-file results are in the Console tab; the progress bar is driven by ProgressEvent. */
}

/* The status line is translated when the event is applied (drain_events() runs on the UI
   thread, once per frame), so it is in the language of that moment. */

void BatchSpooferPanel::apply(const core::BatchCompletedEvent& event) {
    processing_ = false;
    processed_count_ = total_files_;
    progress_percent_ = 100.0f;
    scanned_folder_.clear(); // the folder now holds the new outputs: count again

    if (event.total_errors > 0) {
        status_message_ = core::tr_format("batch.status_complete_errors", event.total_images, event.total_errors,
                                          event.error_message);
        Logger::info("Batch finished: {} success, {} errors", event.total_images, event.total_errors);
    } else {
        status_message_ = core::tr_format("batch.status_complete", event.total_images);
        Logger::info("Batch finished successfully: {} files", event.total_images);
    }
}

void BatchSpooferPanel::apply(const core::BatchCancelledEvent& event) {
    processing_ = false;
    processed_count_ = std::max(processed_count_, event.processed_count);
    progress_percent_ = event.total_files > 0
                            ? 100.0f * static_cast<float>(processed_count_) / static_cast<float>(event.total_files)
                            : 0.0f;
    scanned_folder_.clear();

    status_message_ = core::tr_format("batch.status_cancelled", event.processed_count, event.total_files,
                                      event.success_count, event.error_count);
    Logger::warn("Batch cancelled after {} of {} files", event.processed_count, event.total_files);
}

void BatchSpooferPanel::drain_events() {
    for (auto& event : inbox_->drain()) {
        /* Only the batch this panel started: another one's event, or a late
        event of a batch that ended, must not reset the display. */
        if (batch_id_of(event) != active_batch_id_) {
            continue;
        }
        std::visit([this](const auto& alternative) { apply(alternative); }, event);
    }
}

void BatchSpooferPanel::render() {
    using core::tr;
    using core::tr_format;

    drain_events();
    sync_preset_list();

    auto& settings = context_.settings();

    /* Sliders and text fields change the value on every frame while they are
    dragged or typed in: save once, when the item is released. */
    const auto save_on_release = [this] {
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            mark_settings_changed();
        }
    };
    /* Labeled widgets take the visible text and the ImGui ID apart, so neither a longer
       translation nor a language switch changes which widget is which. */
    const auto checkbox = [this](const std::string& label, std::string_view id, bool& value) {
        if (labeled_checkbox(label, id, &value)) {
            mark_settings_changed();
        }
    };

    ImGui::TextWrapped("%s", tr("batch.section.source").c_str());
    ImGui::Separator();

    /* Input folder */
    ImGui::TextWrapped("%s", tr("batch.folder").c_str());
    char folder_buf[512];
    safe_strncpy(folder_buf, sizeof(folder_buf), input_folder_.c_str());
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##input_folder", folder_buf, sizeof(folder_buf))) {
        input_folder_ = folder_buf;
        settings.last_input_directory = input_folder_;
    }
    save_on_release();
    ImGui::TextDisabled("%s", tr("batch.folder_hint").c_str());

    checkbox(tr("batch.export_subfolder"), "batch_export_subfolder", settings.export_to_subfolder);
    if (settings.export_to_subfolder) {
        char subfolder_buf[256];
        safe_strncpy(subfolder_buf, sizeof(subfolder_buf), settings.subfolder_name.c_str());
        if (ImGui::InputText("##subfolder_name", subfolder_buf, sizeof(subfolder_buf))) {
            settings.subfolder_name = subfolder_buf;
        }
        save_on_release();
    }

    checkbox(tr("batch.skip_existing"), "batch_skip_existing", settings.skip_existing_files);
    checkbox(tr("batch.auto_index"), "batch_auto_index", settings.auto_detect_index);
    if (!settings.auto_detect_index) {
        labeled_slider_int(tr("batch.manual_start_index"), "batch_manual_start_index", &settings.manual_start_index, 1,
                           proc::BatchOrchestrator::max_index);
        save_on_release();
    }

    ImGui::NewLine();
    ImGui::TextWrapped("%s", tr("batch.section.quick").c_str());
    ImGui::Separator();

    /* Device preset selector */
    wrapped_label(tr("batch.device_preset"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo(
            "##batch_device_preset", &selected_preset_idx_,
            [](void* data, int idx, const char** out_text) {
                auto* presets = static_cast<std::vector<std::string>*>(data);
                if (idx < 0 || idx >= static_cast<int>(presets->size())) return false;
                *out_text = (*presets)[static_cast<size_t>(idx)].c_str();
                return true;
            },
            &available_presets_, static_cast<int>(available_presets_.size()))) {
        if (selected_preset_idx_ >= 0 && selected_preset_idx_ < static_cast<int>(settings.presets.size())) {
            settings.selected_preset_id = settings.presets[static_cast<size_t>(selected_preset_idx_)].id;
            mark_settings_changed();
        }
    }

    draw_metadata_variation();

    ImGui::NewLine();
    ImGui::TextWrapped("%s", tr("batch.section.execution").c_str());
    ImGui::Separator();

    /* Process batch button */
    if (!processing_) {
        const std::string btn_label =
            stable_label(tr_format("batch.start_button", cached_input_count()), "batch_start_button");
        if (ImGui::Button(btn_label.c_str(), ImVec2(-1.0f, 0.0f))) {
            start_batch_processing();
        }
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
        ImGui::BeginDisabled(cancel_requested_);
        const bool cancel_clicked =
            ImGui::Button(stable_label(tr("batch.cancel"), "batch_cancel").c_str(), ImVec2(-1.0f, 0.0f));
        ImGui::EndDisabled();
        ImGui::PopStyleColor();
        if (cancel_clicked) {
            /* Honoured between two files: the file being written is finished first. */
            cancel_requested_ = true;
            if (cancel_flag_) {
                cancel_flag_->store(true);
            }
            status_message_ = tr_format("batch.cancelling", processed_count_ + 1, total_files_);
            Logger::warn("Batch cancelled by user");
        }
    }

    if (!processing_ && cached_unsupported_count_ > 0) {
        /* TIFF looks like an image to a user, but the decoder cannot read it: say so instead of
        processing it into an error. */
        const std::string note = tr_format("batch.unsupported_note", cached_unsupported_count_,
                                           proc::BatchOrchestrator::supported_extensions_text());
        ImGui::TextWrapped("%s", note.c_str());
    }

    if (processing_ || progress_percent_ > 0.0f) {
        const std::string overlay = std::format("{} / {}", processed_count_, total_files_);
        ImGui::ProgressBar(progress_percent_ / 100.0f, ImVec2(-1.0f, 0.0f), overlay.c_str());
    }

    if (!status_message_.empty()) {
        ImGui::TextWrapped("%s", status_message_.c_str());
    }

    save_settings_if_changed();
}

/* The "Metadata variation" block: what makes the files of a batch differ in position and
   time (F-1, F-2). The settings are the model's own object. A value the batch cannot use
   (a mistyped base time) is said when the batch is started, not while it is typed. */
void BatchSpooferPanel::draw_metadata_variation() {
    using core::tr;
    using proc::MetadataVariation;
    MetadataVariation& variation = context_.settings().metadata_variation;

    /* As in render(): sliders and text fields change the value on every frame while they
       are dragged or typed in; save once, when the item is released. */
    const auto released = [this] {
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            mark_settings_changed();
        }
    };

    ImGui::NewLine();
    ImGui::TextWrapped("%s", tr("batch.section.variation").c_str());
    ImGui::Separator();
    ImGui::TextWrapped("%s", tr("batch.variation.hint").c_str());

    if (labeled_checkbox(tr("batch.gps.vary"), "batch_gps_vary", &variation.randomize_gps)) {
        mark_settings_changed();
    }
    if (variation.randomize_gps) {
        static_cast<void>(labeled_slider_int(tr("batch.gps.radius"), "batch_gps_radius", &variation.gps_radius_meters,
                                             1, MetadataVariation::max_gps_radius_meters));
        released();
    }

    /* The base time is typed, so it lives in a buffer for the frame, like the folder. */
    char base_buffer[32];
    safe_strncpy(base_buffer, sizeof(base_buffer), variation.base_datetime.c_str());
    if (labeled_input_text(tr("batch.time.base"), "batch_time_base", base_buffer, sizeof(base_buffer))) {
        variation.base_datetime = base_buffer;
    }
    released();
    ImGui::TextDisabled("%s", tr("batch.time.base_hint").c_str());

    if (labeled_checkbox(tr("batch.time.shift"), "batch_time_shift", &variation.shift_timestamp)) {
        mark_settings_changed();
    }
    if (variation.shift_timestamp) {
        const int before = variation.shift_seconds;
        static_cast<void>(labeled_slider_int(tr("batch.time.shift_seconds"), "batch_time_shift_seconds",
                                             &variation.shift_seconds, -MetadataVariation::max_shift_seconds,
                                             MetadataVariation::max_shift_seconds));
        /* A shift of 0 is no shift: while the shift is on, the slider cannot rest on it. */
        if (variation.shift_seconds == 0 && (ImGui::IsItemEdited() || before == 0)) {
            variation.shift_seconds = before < 0 ? -1 : (before > 0 ? 1 : MetadataVariation{}.shift_seconds);
        }
        released();
    }

    static_cast<void>(labeled_slider_int(tr("batch.time.jitter"), "batch_time_jitter", &variation.jitter_seconds, 0,
                                         MetadataVariation::max_jitter_seconds));
    released();

    if (labeled_input_int(tr("batch.variation.seed"), "batch_variation_seed", &variation.seed, 1, 100)) {
        variation.seed = std::clamp(variation.seed, 0, MetadataVariation::max_seed);
    }
    released();
}

void BatchSpooferPanel::start_batch_processing() {
    using core::tr;
    using core::tr_format;

    if (processing_) {
        return;
    }

    /* Validation: check input folder */
    if (input_folder_.empty()) {
        ErrorDialog::show(tr("error.input_title"), tr("error.input_select_folder"));
        return;
    }

    const std::filesystem::path input_folder(input_folder_);
    std::error_code ec;
    if (!std::filesystem::exists(input_folder, ec)) {
        ErrorDialog::show(tr("error.input_title"), tr_format("error.input_folder_missing", input_folder_));
        return;
    }
    if (!std::filesystem::is_directory(input_folder, ec)) {
        ErrorDialog::show(tr("error.input_title"), tr_format("error.input_not_folder", input_folder_));
        return;
    }

    /* Gather input files: sorted, and reported instead of thrown when the folder cannot be read */
    auto input_files = proc::BatchOrchestrator::collect_image_files(input_folder);
    if (!input_files) {
        /* The message comes from the orchestrator and is English, like the CLI's. */
        ErrorDialog::show(tr("error.input_title"), input_files.error());
        return;
    }
    if (input_files->empty()) {
        ErrorDialog::show(tr("error.input_title"),
                          tr_format("error.input_no_files", proc::BatchOrchestrator::supported_extensions_text()));
        return;
    }

    /* Validation: check preset selected */
    const auto& presets = context_.settings().presets;
    const auto preset = std::ranges::find(presets, context_.settings().selected_preset_id, &DevicePreset::id);
    if (preset == presets.end()) {
        ErrorDialog::show(tr("error.preset_title"), tr("error.preset_select"));
        return;
    }

    /* The variation comes from the controls of the tab: one that cannot be used (a mistyped
       base time) is not started. The message is the model's, English, like the CLI's. */
    if (const std::string reason = context_.settings().metadata_variation.validation_error(); !reason.empty()) {
        ErrorDialog::show(tr("error.input_title"), reason);
        return;
    }

    /* Determine output directory */
    std::filesystem::path output_dir = input_folder;
    if (context_.settings().export_to_subfolder) {
        output_dir = output_dir / context_.settings().subfolder_name;
        std::error_code create_ec;
        std::filesystem::create_directories(output_dir, create_ec);
        if (create_ec) {
            ErrorDialog::show(tr("error.output_title"),
                              tr_format("error.output_create_failed", output_dir.string(), create_ec.message()));
            return;
        }
    }

    const proc::BatchOrchestrator::Options options{
        .start_index = context_.settings().auto_detect_index
                           ? proc::BatchOrchestrator::find_next_index(output_dir)
                           : std::clamp(context_.settings().manual_start_index, 1, proc::BatchOrchestrator::max_index),
        .skip_existing = context_.settings().skip_existing_files,
        .variation = context_.settings().metadata_variation,
    };

    /* Reset the UI state */
    processing_ = true;
    cancel_requested_ = false;
    total_files_ = static_cast<int>(input_files->size());
    processed_count_ = 0;
    progress_percent_ = 0.0f;
    status_message_ = tr_format("batch.processing_status", input_files->size());

    /* A fresh token per batch. The request owns its own copy of everything,
    so the batch never touches this panel or this stack. */
    cancel_flag_ = std::make_shared<std::atomic<bool>>(false);
    active_batch_id_ = proc::AsyncBatchProcessor::new_batch_id();

    proc::BatchRequest request;
    request.input_files = std::move(*input_files);
    request.output_dir = std::move(output_dir);
    request.device_preset = *preset;
    request.options = options;
    request.cancel_flag = cancel_flag_;
    request.stop_token = proc::TaskExecutor::stop_token();
    request.batch_id = active_batch_id_;

    context_.settings().last_input_directory = input_folder_;
    context_.save();

    proc::TaskExecutor::spawn(proc::AsyncBatchProcessor::process_batch_async(std::move(request), event_bus_));
    Logger::info("Batch task spawned on executor (async processing started)");
}

} // namespace aw::spoofiq::ui
