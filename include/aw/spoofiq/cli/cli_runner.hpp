#ifndef AW_SPOOFIQ_CLI_CLI_RUNNER_HPP
#define AW_SPOOFIQ_CLI_CLI_RUNNER_HPP

#include <aw/spoofiq/cli/cli_parser.hpp>
#include <aw/spoofiq/config/config_manager.hpp>

namespace aw::spoofiq::cli {

/// The `--cli` mode from start to finish: turns on the console log, parses
/// the arguments, loads the settings and runs the batch. Returns the exit code
/// of the process. `--help`/`-h` and `--version`/`-v`, wherever they are on
/// the command line, print to stdout and return 0 before anything else
/// happens, as in main().
int run_cli_main(int argc, char* argv[]);

/// Execute batch processing in CLI mode.
/// Returns exit code: 0 on success, 1 on any error (unknown preset, unreadable
/// folder, a file that failed, a report that could not be written).
/// The output directory is created once there are images to process, and one the
/// run created itself is removed again when nothing was written into it: a run
/// that processes nothing leaves no empty folder behind.
int run_cli(const CliConfig& config, const AppSettings& app_settings);

} // namespace aw::spoofiq::cli

#endif // AW_SPOOFIQ_CLI_CLI_RUNNER_HPP
