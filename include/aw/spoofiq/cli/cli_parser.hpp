#ifndef AW_SPOOFIQ_CLI_CLI_PARSER_HPP
#define AW_SPOOFIQ_CLI_CLI_PARSER_HPP

#include <aw/spoofiq/proc/metadata_variation.hpp>

#include <string>
#include <filesystem>
#include <expected>
#include <optional>
#include <iostream>
#include <ostream>
#include <string_view>

namespace aw::spoofiq::cli {

/// The options of one `--cli` run.
struct CliConfig {
    std::filesystem::path input_folder;
    std::filesystem::path output_dir;
    std::string preset_id;
    int start_index = 1;
    /// Never overwrite an existing IMG_XXXX.jpg: the image goes to the next
    /// free index. Without it such a file is an error for that image.
    bool skip_existing_files = false;
    std::optional<std::filesystem::path> report_path; // JSON report output
    /// What makes the files differ in position and time (--randomize-gps,
    /// --gps-radius, --gps-seed, --custom-datetime, --shift-timestamp,
    /// --shift-seconds, --timestamp-jitter); all off by default.
    proc::MetadataVariation variation{};
};

/// Parses the options of a `--cli` run. Every argument has to be one of the
/// documented options (see print_help): an unknown option, one given twice, a
/// missing value or a missing required option is an error. The `--cli`
/// selector itself is ignored. `--help` and `--version` are not options of a
/// run: they are an error here that says so, because run_cli_main() and
/// main() answer them (exit 0) before they call this. The input folder has to
/// exist; nothing is created here.
std::expected<CliConfig, std::string> parse_cli_args(int argc, char* argv[]);

/// True for every option the program understands: `--cli`, the options of a
/// run, and `--help`/`-h` and `--version`/`-v`.
bool is_known_option(std::string_view name);

/// Check if CLI mode is enabled (--cli flag present).
bool is_cli_mode(int argc, char* argv[]);

/// Check if help is requested (--help or -h).
bool is_help_requested(int argc, char* argv[]);

/// Check if version is requested (--version or -v).
bool is_version_requested(int argc, char* argv[]);

/// Prints the one-line usage, after an error.
void print_usage(const char* program_name, std::ostream& out);

/// Print help text (all options) to `out`.
void print_help(const char* program_name, std::ostream& out = std::cout);

/// Print version to `out`.
void print_version(std::ostream& out = std::cout);

} // namespace aw::spoofiq::cli

#endif // AW_SPOOFIQ_CLI_CLI_PARSER_HPP
