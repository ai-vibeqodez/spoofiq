#include <aw/spoofiq/cli/cli_runner.hpp>
#include <aw/spoofiq/io/image_io.hpp>
#include <aw/spoofiq/proc/batch_orchestrator.hpp>
#include <aw/spoofiq/logging/logger.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <vector>

namespace aw::spoofiq::cli {

namespace {

std::optional<DevicePreset> find_preset(const std::vector<DevicePreset>& presets, const std::string& preset_id) {
    const auto found = std::ranges::find(presets, preset_id, &DevicePreset::id);
    if (found == presets.end()) {
        return std::nullopt;
    }
    return *found;
}

std::string joined_ids(const std::vector<DevicePreset>& presets) {
    std::string joined;
    for (const auto& preset : presets) {
        if (!joined.empty()) {
            joined += ", ";
        }
        joined += preset.id;
    }
    return joined;
}

std::string joined_names(const std::vector<std::filesystem::path>& files) {
    std::string joined;
    for (const auto& file : files) {
        if (!joined.empty()) {
            joined += ", ";
        }
        joined += proc::BatchOrchestrator::file_name(file);
    }
    return joined;
}

/* The output folder of a run. `created` lists the folders that were missing and had to
   be made to have it: the output folder itself first, then its parents up to the nearest
   one that already existed. Empty when the output folder was there already. */
struct OutputFolder {
    std::vector<std::filesystem::path> created;
};

/* Takes back what was missing before ensure_output_dir() ran, as far as it was made in
   the meantime, from the output folder upwards. Called when the run wrote nothing into
   it, so that a failed run does not leave an empty folder behind (CODE-25), and when
   making the folders failed halfway. remove() only deletes an empty folder: whatever
   appeared in one of them since, a report for instance, keeps it and with it every
   folder above it. */
void remove_created(const OutputFolder& folder) {
    for (const auto& path : folder.created) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec) && !std::filesystem::remove(path, ec)) {
            break;
        }
    }
}

/* Makes sure `output_dir` is a folder. Called once the images to process are known, so
   that a run which stops before the first of them (unknown preset, unreadable input
   folder, nothing to process in it) creates nothing at all (CODE-25). */
std::expected<OutputFolder, std::string> ensure_output_dir(const std::filesystem::path& output_dir) {
    std::error_code ec;
    if (std::filesystem::is_directory(output_dir, ec)) {
        return OutputFolder{};
    }
    if (std::filesystem::exists(output_dir, ec)) {
        return std::unexpected(
            std::format("Output path is not a directory: {}", proc::BatchOrchestrator::display_path(output_dir)));
    }

    OutputFolder folder;
    for (std::filesystem::path missing = output_dir; !missing.empty() && missing.has_relative_path();
         missing = missing.parent_path()) {
        if (std::filesystem::exists(missing, ec)) {
            break;
        }
        folder.created.push_back(missing);
    }

    std::filesystem::create_directories(output_dir, ec);
    if (ec) {
        remove_created(folder); // a path that could only be made in part is not a result either
        return std::unexpected(std::format("Failed to create output directory {}: {}",
                                           proc::BatchOrchestrator::display_path(output_dir), ec.message()));
    }
    return folder;
}

std::expected<void, std::string> write_json_report(const std::filesystem::path& report_path,
                                                   const proc::BatchOrchestrator::BatchResult& result) {
    const nlohmann::json report{
        {"total_files", result.processed_count},
        {"success_count", result.success_count},
        {"error_count", result.error_count},
        {"errors", result.error_messages},
    };
    /* error_handler_t::replace: an error message may carry a file name that is
       not valid UTF-8; that must not turn writing the report into a crash. */
    const std::string text = report.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) + '\n';

    /* Like an image, a report is written completely or not at all (CODE-13): through a
       unique temporary file that replaces the old report only once it is complete. */
    std::error_code ec;
    const std::filesystem::file_type kind = std::filesystem::symlink_status(report_path, ec).type();
    if (ec || kind == std::filesystem::file_type::not_found || kind == std::filesystem::file_type::regular) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(text.data());
        return io::write_file_atomically(report_path, std::span<const std::uint8_t>{bytes, text.size()});
    }

    /* What is there and is not a regular file takes the bytes as they come: it has no
       complete version to rename into place (a device such as /dev/full, a pipe, a link). */
    std::ofstream file(report_path, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        return std::unexpected(
            std::format("cannot open {} for writing", proc::BatchOrchestrator::display_path(report_path)));
    }
    file << text;
    file.flush();
    file.close();
    if (!file) {
        return std::unexpected("the file could not be written (full disk?)");
    }
    return {};
}

/* One `--cli` run without the safety net of run_cli_main. */
int run_cli_command(const int argc, char* argv[]) {
    const char* program_name = argc > 0 && argv[0] != nullptr ? argv[0] : "spoofiq";

    /* Asking for the help or the version is not an error, whatever else is on the
       command line: main() answers both the same way before it looks at --cli. */
    if (is_help_requested(argc, argv)) {
        print_help(program_name);
        return 0;
    }
    if (is_version_requested(argc, argv)) {
        print_version();
        return 0;
    }

    /* The CLI has no window: the log is its progress bar. On before anything
       else, so that a warning about the config file is visible too. */
    Logger::enable_console_output();

    auto config = parse_cli_args(argc, argv);
    if (!config) {
        std::cerr << "Error: " << config.error() << "\n";
        print_usage(program_name, std::cerr);
        std::cerr.flush();
        return 1;
    }

    const ConfigLoadResult loaded = ConfigManager::load();
    if (!loaded.problems.empty()) {
        /* The presets come from this file: running on guesses is not what the caller asked for. */
        std::cerr << "Error: the config file could not be read properly:\n";
        for (const auto& problem : loaded.problems) {
            std::cerr << "  - " << problem << "\n";
        }
        std::cerr << "Fix or delete the file, then run again.\n";
        std::cerr.flush();
        return 1;
    }
    if (!loaded.note.empty()) {
        Logger::warn("{}", loaded.note);
    }

    return run_cli(*config, loaded.settings);
}

} // namespace

int run_cli(const CliConfig& config, const AppSettings& app_settings) {
    Logger::info("CLI mode: starting batch processing");
    Logger::info("  Input folder: {}", proc::BatchOrchestrator::display_path(config.input_folder));
    Logger::info("  Output dir: {}", proc::BatchOrchestrator::display_path(config.output_dir));
    Logger::info("  Preset ID: {}", config.preset_id);
    Logger::info("  Start index: {}", config.start_index);
    if (config.skip_existing_files) {
        Logger::info("  Existing IMG_XXXX files are left alone (--skip-existing)");
    }

    /* The variation is started here, once for the run, so that the log can name the seed
       a run without --gps-seed drew: passing it writes the same files again. */
    proc::MetadataVariation variation = config.variation;
    if (!variation.start()) {
        Logger::error("{}", variation.validation_error());
        return 1;
    }
    if (variation.is_active()) {
        Logger::info("  Metadata variation: {}", variation.describe());
        if (config.variation.seed == 0 && (variation.varies_gps() || variation.jitter_seconds > 0)) {
            Logger::info("  (the same files again: --gps-seed {})", variation.batch_seed);
        }
    }

    const auto preset = find_preset(app_settings.presets, config.preset_id);
    if (!preset) {
        Logger::error("Unknown preset: {}. Known presets: {}", config.preset_id, joined_ids(app_settings.presets));
        return 1;
    }
    Logger::info("Using preset: {} ({})", preset->name, preset->model);

    std::vector<std::filesystem::path> unsupported;
    auto input_files = proc::BatchOrchestrator::collect_image_files(config.input_folder, &unsupported);
    if (!input_files) {
        Logger::error("{}", input_files.error());
        return 1;
    }
    if (!unsupported.empty()) {
        Logger::warn("Ignoring {} TIFF file(s), which cannot be decoded: {}", unsupported.size(),
                     joined_names(unsupported));
    }
    if (input_files->empty()) {
        Logger::error("No supported image files found in {} (supported: {})",
                      proc::BatchOrchestrator::display_path(config.input_folder),
                      proc::BatchOrchestrator::supported_extensions_text());
        return 1;
    }
    Logger::info("Found {} image file(s)", input_files->size());

    /* The output folder is made only now, with the images known: a run that stopped above
       leaves no empty folder behind (CODE-25). */
    const auto output_folder = ensure_output_dir(config.output_dir);
    if (!output_folder) {
        Logger::error("{}", output_folder.error());
        return 1;
    }

    const proc::BatchOrchestrator::Options options{
        .start_index = config.start_index,
        .skip_existing = config.skip_existing_files,
        .variation = variation,
    };
    std::atomic<bool> cancel_flag{false};
    std::atomic<int> processed_count{0};

    auto result = proc::BatchOrchestrator::process_batch(*input_files, config.output_dir, *preset, options, cancel_flag,
                                                         processed_count);
    if (!result) {
        Logger::error("Batch processing failed: {}", result.error());
        remove_created(*output_folder);
        return 1;
    }

    /* How the run ends. An output folder it made itself is taken away again when nothing
       was written into it (CODE-25); that waits for the report, which may lie in that
       folder and would keep it. */
    const auto finish = [&](const int exit_code) {
        if (result->success_count == 0) {
            remove_created(*output_folder);
        }
        return exit_code;
    };

    const int total = static_cast<int>(input_files->size());
    std::cout << "Batch processing completed:\n";
    std::cout << "  Total files: " << total << "\n";
    std::cout << "  Successful: " << result->success_count << "\n";
    std::cout << "  Failed: " << result->error_count << "\n";
    std::cout.flush();

    if (config.report_path) {
        if (auto written = write_json_report(*config.report_path, *result)) {
            Logger::info("Report written to {}", proc::BatchOrchestrator::display_path(*config.report_path));
        } else {
            Logger::error("Could not write the report to {}: {}",
                          proc::BatchOrchestrator::display_path(*config.report_path), written.error());
            return finish(1);
        }
    }

    if (!result->error_messages.empty()) {
        std::cerr << "\nErrors encountered:\n";
        for (const auto& message : result->error_messages) {
            std::cerr << "  - " << message << "\n";
        }
        std::cerr.flush();
    }

    return finish(result->error_count > 0 ? 1 : 0);
}

int run_cli_main(int argc, char* argv[]) {
    try {
        return run_cli_command(argc, argv);
    } catch (const std::exception& e) {
        /* Whatever was not foreseen below: a message and exit code 1, never terminate (TEST-9). */
        std::cerr << "Error: unexpected failure: " << e.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "Error: unexpected failure\n";
        return 1;
    }
}

} // namespace aw::spoofiq::cli
