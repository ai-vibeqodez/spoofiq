#include <aw/spoofiq/cli/cli_parser.hpp>
#include <aw/spoofiq/proc/batch_orchestrator.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace aw::spoofiq::cli {

namespace {

struct Option {
    std::string_view name;
    bool takes_value;
    std::string_view shown_as;  // in the usage line and in the "missing" error
    bool required;
};

/* The options behind --cli, in the order print_help lists them. */
constexpr std::array options{
    Option{"--path-to-folder", true, "--path-to-folder <path>", true},
    Option{"--out-dir", true, "--out-dir <path>", true},
    Option{"--preset", true, "--preset=<preset_id>", true},
    Option{"--start-index", true, "--start-index <N>", false},
    Option{"--skip-existing", false, "--skip-existing", false},
    Option{"--report", true, "--report <path>", false},
};

/* Options that were parsed but did nothing. They were removed until the
   features exist (v1.1.0); a script that still passes one gets a clear error. */
constexpr std::array removed_options{"--randomize-gps", "--gps-radius", "--custom-datetime",
                                     "--shift-timestamp", "--shift-seconds"};

/* Not options of a run: main() and run_cli_main() answer them before the options
   are parsed, and neither is an error (exit 0), whatever else is on the line. */
constexpr std::array information_options{"--help", "-h", "--version", "-v"};

constexpr std::size_t npos = std::string_view::npos;

std::optional<size_t> find_option(const std::string_view name) {
    const auto found = std::ranges::find(options, name, &Option::name);
    if (found == options.end()) {
        return std::nullopt;
    }
    return static_cast<size_t>(std::distance(options.begin(), found));
}

bool was_removed(const std::string_view name) {
    return std::ranges::find(removed_options, name) != removed_options.end();
}

bool is_information_option(const std::string_view name) {
    return std::ranges::find(information_options, name) != information_options.end();
}

std::string describe_information_option(const std::string_view name, const bool has_inline_value) {
    if (has_inline_value) {
        return std::format("Option {} does not take a value", name);
    }
    return std::format("Option {} is not an option of a run: run_cli_main() answers it (exit 0) before parsing", name);
}

std::string describe_unknown(const std::string_view argument) {
    const std::string_view name = argument.substr(0, argument.find('='));
    if (was_removed(name)) {
        return std::format("Unknown option {}: it did nothing and was removed; it returns with the feature in v1.1.0",
                           name);
    }
    if (name.starts_with("--")) {
        return std::format("Unknown option {}", name);
    }
    return std::format("Unexpected argument '{}': every option starts with --", argument);
}

std::expected<void, std::string> apply(const Option& option, const std::string& value, CliConfig& config) {
    std::error_code ec;
    if (option.name == "--path-to-folder") {
        config.input_folder = std::filesystem::path(value);
        if (!std::filesystem::exists(config.input_folder, ec) || ec) {
            return std::unexpected(std::format("Input folder does not exist: {}", value));
        }
        if (!std::filesystem::is_directory(config.input_folder, ec)) {
            return std::unexpected(std::format("Input path is not a directory: {}", value));
        }
    } else if (option.name == "--out-dir") {
        config.output_dir = std::filesystem::path(value);
        if (std::filesystem::exists(config.output_dir, ec) && !std::filesystem::is_directory(config.output_dir, ec)) {
            return std::unexpected(std::format("Output path is not a directory: {}", value));
        }
    } else if (option.name == "--preset") {
        config.preset_id = value;
    } else if (option.name == "--start-index") {
        int index = 0;
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), index);
        if (error != std::errc{} || end != value.data() + value.size() || index < 1 ||
            index > proc::BatchOrchestrator::max_index) {
            return std::unexpected(std::format("Invalid start index {}: expected a number from 1 to {}", value,
                                               proc::BatchOrchestrator::max_index));
        }
        config.start_index = index;
    } else if (option.name == "--skip-existing") {
        config.skip_existing_files = true;
    } else if (option.name == "--report") {
        config.report_path = std::filesystem::path(value);
    }
    return {};
}

} // namespace

bool is_known_option(const std::string_view name) {
    return name == "--cli" || is_information_option(name) || find_option(name).has_value();
}

bool is_cli_mode(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--cli") {
            return true;
        }
    }
    return false;
}

bool is_help_requested(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--help" || argument == "-h") {
            return true;
        }
    }
    return false;
}

bool is_version_requested(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--version" || argument == "-v") {
            return true;
        }
    }
    return false;
}

std::expected<CliConfig, std::string> parse_cli_args(int argc, char* argv[]) {
    CliConfig config;
    std::array<bool, options.size()> seen{};

    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--cli") {
            continue;
        }

        const auto equals = argument.find('=');
        const std::string_view name = argument.substr(0, equals);
        const bool has_inline_value = equals != npos;
        const std::string_view inline_value = has_inline_value ? argument.substr(equals + 1) : std::string_view{};

        const auto index = find_option(name);
        if (!index) {
            if (is_information_option(name)) {
                return std::unexpected(describe_information_option(name, has_inline_value));
            }
            return std::unexpected(describe_unknown(argument));
        }
        const Option& option = options[*index];
        if (seen[*index]) {
            return std::unexpected(std::format("Option {} is given twice", option.name));
        }
        seen[*index] = true;

        std::string value;
        if (option.takes_value) {
            /* A value is either written as --option=value or as the next argument. The
               inline form is the only one for a value that starts with "--". */
            if (has_inline_value) {
                value = std::string(inline_value);
            } else if (i + 1 < argc && !std::string_view(argv[i + 1]).starts_with("--")) {
                value = argv[++i];
            }
            if (value.empty()) {
                return std::unexpected(std::format(
                    "Missing value for {} (write {}=... for a value that starts with --)", option.name, option.name));
            }
        } else if (has_inline_value) {
            return std::unexpected(std::format("Option {} does not take a value", option.name));
        }

        if (auto error = apply(option, value, config); !error) {
            return std::unexpected(std::move(error).error());
        }
    }

    for (size_t i = 0; i < options.size(); ++i) {
        if (options[i].required && !seen[i]) {
            return std::unexpected(std::format("Missing required argument: {}", options[i].shown_as));
        }
    }
    return config;
}

void print_usage(const char* program_name, std::ostream& out) {
    out << "Usage: " << program_name
        << " --cli --path-to-folder <path> --out-dir <path> --preset=<preset_id> [options]\n"
        << "       " << program_name << " --help   lists all options\n";
}

void print_help(const char* program_name, std::ostream& out) {
    out << "Spoofiq - Professional image batch processor for iOS metadata spoofing\n\n";
    out << "USAGE:\n";
    out << "  " << program_name << " [--help | --version]\n";
    out << "  " << program_name << " [GUI mode - no arguments]\n";
    out << "  " << program_name
        << " --cli --path-to-folder <PATH> --out-dir <PATH> --preset=<ID> [OPTIONS]\n\n";
    out << "REQUIRED ARGUMENTS (CLI mode only):\n";
    out << "  --cli                           Enable CLI mode (headless, no GUI)\n";
    out << "  --path-to-folder <PATH>         Input folder containing images ("
        << proc::BatchOrchestrator::supported_extensions_text() << ")\n";
    out << "  --out-dir <PATH>                Output directory (created if missing)\n";
    out << "  --preset=<PRESET_ID>            Device preset ID (e.g., iphone_16_pro_max)\n\n";
    out << "OPTIONAL ARGUMENTS:\n";
    out << "  --start-index <N>               First index for the IMG_XXXX sequence, 1 to "
        << proc::BatchOrchestrator::max_index << " (default: 1)\n";
    out << "  --skip-existing                 Never overwrite an existing IMG_XXXX.jpg: with this flag the image\n"
           "                                  goes to the next free index, without it such a file is an error\n";
    out << "  --report <PATH>                 Write a JSON report to this file\n\n";
    out << "EXIT CODES:\n";
    out << "  0                               Success: every file processed, report written; also when the\n"
           "                                  help or the version was printed\n";
    out << "  1                               Error (unknown option, invalid arguments, preset not found,\n"
           "                                  a file failed, report not written)\n\n";
    out << "EXAMPLES:\n";
    out << "  " << program_name << " --help\n";
    out << "  " << program_name << " --version\n";
    out << "  " << program_name
        << " --cli --path-to-folder ./images --out-dir ./output --preset=iphone_16_pro_max\n";
    out << "  " << program_name
        << " --cli --path-to-folder ./images --out-dir ./output --preset=iphone_16_pro_max \\\n"
        << "    --start-index=100 --skip-existing --report=report.json\n";
}

void print_version(std::ostream& out) {
#ifdef APP_VERSION
    out << "Spoofiq " << APP_VERSION << "\n";
#else
    out << "Spoofiq (version unknown)\n";
#endif
}

} // namespace aw::spoofiq::cli
