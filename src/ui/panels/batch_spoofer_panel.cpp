#include <aw/spoofiq/ui/panels/batch_spoofer_panel.hpp>
#include <aw/spoofiq/ui/error_dialog.hpp>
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
    : context_(context), input_folder_(context.settings().last_input_directory) {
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
    const auto files = proc::BatchOrchestrator::collect_image_files(std::filesystem::path(input_folder_));
    cached_file_count_ = files ? static_cast<int>(files->size()) : 0;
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

void BatchSpooferPanel::apply(const core::BatchCompletedEvent& event) {
    processing_ = false;
    processed_count_ = total_files_;
    progress_percent_ = 100.0f;
    scanned_folder_.clear();  // the folder now holds the new outputs: count again

    if (event.total_errors > 0) {
        status_message_ = std::format("Batch complete | Success: {} | Errors: {} | {}",
                                     event.total_images, event.total_errors, event.error_message);
        Logger::info("Batch finished: {} success, {} errors", event.total_images, event.total_errors);
    } else {
        status_message_ = std::format("Batch complete | Success: {} files", event.total_images);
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

    status_message_ = std::format("Batch cancelled | {} of {} files processed | Success: {} | Errors: {}",
                                  event.processed_count, event.total_files, event.success_count,
                                  event.error_count);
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
    const auto checkbox = [this](const char* label, bool& value) {
        if (ImGui::Checkbox(label, &value)) {
            mark_settings_changed();
        }
    };

    ImGui::Text("1. Source & Export:");
    ImGui::Separator();

    /* Input folder */
    ImGui::Text("Folder:");
    ImGui::SameLine();
    char folder_buf[512];
    safe_strncpy(folder_buf, sizeof(folder_buf), input_folder_.c_str());
    if (ImGui::InputText("##input_folder", folder_buf, sizeof(folder_buf))) {
        input_folder_ = folder_buf;
        settings.last_input_directory = input_folder_;
    }
    save_on_release();
    ImGui::SameLine();
    ImGui::TextDisabled("(v1.1: file browser)");

    checkbox("Export to subfolder:", settings.export_to_subfolder);
    if (settings.export_to_subfolder) {
        char subfolder_buf[256];
        safe_strncpy(subfolder_buf, sizeof(subfolder_buf), settings.subfolder_name.c_str());
        if (ImGui::InputText("##subfolder_name", subfolder_buf, sizeof(subfolder_buf))) {
            settings.subfolder_name = subfolder_buf;
        }
        save_on_release();
    }

    checkbox("Skip existing IMG_XXXX files:", settings.skip_existing_files);
    checkbox("Auto-detect next index:", settings.auto_detect_index);
    if (!settings.auto_detect_index) {
        ImGui::SliderInt("Manual start index:", &settings.manual_start_index, 1,
                         proc::BatchOrchestrator::max_index);
        save_on_release();
    }

    ImGui::NewLine();
    ImGui::Text("2. Quick Spoofing Settings:");
    ImGui::Separator();

    /* Device preset selector */
    if (ImGui::Combo("Device Preset:", &selected_preset_idx_,
                     [](void* data, int idx, const char** out_text) {
                         auto* presets = static_cast<std::vector<std::string>*>(data);
                         if (idx < 0 || idx >= static_cast<int>(presets->size())) return false;
                         *out_text = (*presets)[static_cast<size_t>(idx)].c_str();
                         return true;
                     },
                     &available_presets_, static_cast<int>(available_presets_.size()))) {
        if (selected_preset_idx_ >= 0 &&
            selected_preset_idx_ < static_cast<int>(settings.presets.size())) {
            settings.selected_preset_id = settings.presets[static_cast<size_t>(selected_preset_idx_)].id;
            mark_settings_changed();
        }
    }

    /* Timestamp mode */
    checkbox("Use current time:", settings.use_current_time);
    if (!settings.use_current_time) {
        char datetime_buf[32];
        safe_strncpy(datetime_buf, sizeof(datetime_buf), settings.custom_datetime.c_str());
        if (ImGui::InputText("Custom datetime (ISO8601):", datetime_buf, sizeof(datetime_buf))) {
            settings.custom_datetime = datetime_buf;
        }
        save_on_release();
    }

    checkbox("Shift timestamp per file:", settings.shift_timestamp_per_file);
    if (settings.shift_timestamp_per_file) {
        ImGui::SliderInt("Shift seconds:", &settings.shift_seconds, -86400, 86400);
        save_on_release();
    }

    /* GPS settings */
    checkbox("Embed GPS coordinates:", settings.embed_gps);
    if (settings.embed_gps) {
        checkbox("Randomize within radius:", settings.randomize_gps);
        if (settings.randomize_gps) {
            ImGui::SliderFloat("Radius (meters):", &settings.gps_radius_meters, 0.0f, 10000.0f);
            save_on_release();
        }
    }

    ImGui::NewLine();
    ImGui::Text("3. Execution & Progress:");
    ImGui::Separator();

    /* Process batch button */
    if (!processing_) {
        const std::string btn_label = std::format("START BATCH PROCESSING ({} files)", cached_input_count());
        if (ImGui::Button(btn_label.c_str(), ImVec2(-1.0f, 0.0f))) {
            start_batch_processing();
        }
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
        ImGui::BeginDisabled(cancel_requested_);
        const bool cancel_clicked = ImGui::Button("CANCEL", ImVec2(-1.0f, 0.0f));
        ImGui::EndDisabled();
        ImGui::PopStyleColor();
        if (cancel_clicked) {
            /* Honoured between two files: the file being written is finished first. */
            cancel_requested_ = true;
            if (cancel_flag_) {
                cancel_flag_->store(true);
            }
            status_message_ = std::format("Cancelling: finishing file {} of {}", processed_count_ + 1,
                                          total_files_);
            Logger::warn("Batch cancelled by user");
        }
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

void BatchSpooferPanel::start_batch_processing() {
    if (processing_) {
        return;
    }

    /* Validation: check input folder */
    if (input_folder_.empty()) {
        ErrorDialog::show("Input Error", "Please select an input folder");
        return;
    }

    const std::filesystem::path input_folder(input_folder_);
    std::error_code ec;
    if (!std::filesystem::exists(input_folder, ec)) {
        ErrorDialog::show("Input Error", std::format("Input folder does not exist:\n{}", input_folder_));
        return;
    }
    if (!std::filesystem::is_directory(input_folder, ec)) {
        ErrorDialog::show("Input Error", std::format("Input path is not a folder:\n{}", input_folder_));
        return;
    }

    /* Gather input files: sorted, and reported instead of thrown when the folder cannot be read */
    auto input_files = proc::BatchOrchestrator::collect_image_files(input_folder);
    if (!input_files) {
        ErrorDialog::show("Input Error", input_files.error());
        return;
    }
    if (input_files->empty()) {
        ErrorDialog::show("Input Error",
                          "No supported image files found in folder.\nSupported: .jpg, .jpeg, .png, .bmp, .tif, .tiff");
        return;
    }

    /* Validation: check preset selected */
    const auto& presets = context_.settings().presets;
    const auto preset = std::ranges::find(presets, context_.settings().selected_preset_id, &DevicePreset::id);
    if (preset == presets.end()) {
        ErrorDialog::show("Preset Error", "Please select a device preset");
        return;
    }

    /* Determine output directory */
    std::filesystem::path output_dir = input_folder;
    if (context_.settings().export_to_subfolder) {
        output_dir = output_dir / context_.settings().subfolder_name;
        std::error_code create_ec;
        std::filesystem::create_directories(output_dir, create_ec);
        if (create_ec) {
            ErrorDialog::show("Output Error", std::format("Cannot create the output folder:\n{}\n{}",
                                                          output_dir.string(), create_ec.message()));
            return;
        }
    }

    const proc::BatchOrchestrator::Options options{
        .start_index = context_.settings().auto_detect_index
                           ? proc::BatchOrchestrator::find_next_index(output_dir)
                           : std::clamp(context_.settings().manual_start_index, 1,
                                        proc::BatchOrchestrator::max_index),
        .skip_existing = context_.settings().skip_existing_files,
    };

    /* Reset the UI state */
    processing_ = true;
    cancel_requested_ = false;
    total_files_ = static_cast<int>(input_files->size());
    processed_count_ = 0;
    progress_percent_ = 0.0f;
    status_message_ = std::format("Processing {} files...", input_files->size());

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

    proc::TaskExecutor::spawn(
        proc::AsyncBatchProcessor::process_batch_async(std::move(request), event_bus_));
    Logger::info("Batch task spawned on executor (async processing started)");
}

} // namespace aw::spoofiq::ui
